#include "bridge.hpp"
#include "engine.hpp"
#include "frame_json.hpp"
#include "tlv_reply.hpp"
#include <algorithm>
#include <array>
#include <condition_variable>
#include <map>
#include <mutex>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

using namespace ocha;
using namespace std;
namespace fs = std::filesystem;

namespace {
void queries(const string &plugin, const string &root) {
    auto call = [&](const char *op, const char *selected) {
        size_t len = 0;
        auto *data = ocha_call(op, root.c_str(), nullptr, selected, &len);
        auto reply = readReply(data, len);
        ocha_release(data);
        return reply;
    };
    assert(call("catalog_selected", nullptr) == (pair{TlvText, string{}}));
    auto [fmtTag, fmtBody] = call("formats", "");
    assert(fmtTag == TlvFormats && fmtBody == string(sizeof(uint32_t), '\0'));
    auto [catTag, catBody] = call("catalog_selected", plugin.c_str());
    assert(catTag == TlvText && catBody.find("pipeline") != string::npos);
    assert(call("catalog", nullptr).first == TlvError);
}

template <class Run>
void measure(const char *scenario, const char *mode, Run run) {
    constexpr int iterations = 20000;
    array<double, 5> samples;
    size_t bytes = 0;
    for (auto &ns : samples) {
        auto start = chrono::steady_clock::now();
        for (int i = 0; i < iterations; ++i)
            bytes += run((i & 1) ? .016f : .020f);
        ns = chrono::duration<double, nano>(chrono::steady_clock::now() - start).count() / iterations;
    }
    sort(samples.begin(), samples.end());
    cout << scenario << ' ' << mode << ": " << samples[2] << " ns/frame, "
         << bytes / (samples.size() * iterations) << " bytes/frame\n";
}

void frames(const string &plugin, const string &root) {
    Engine game("", &plugin);
    test::FrameSession session(game);
    session.open(root);
    assert(game.viewWidth() == 1280 && game.viewHeight() == 720);
    FrameBuffer out{};
    session.frame();
    int firstWindow, secondWindow;
    game.setSurface(&firstWindow, 960, 540);
    assert(game.viewWidth() == 960 && game.viewHeight() == 540);
    assert(game.framePacket(out) == Animating);
    game.setSurface(&firstWindow, 1920, 1080);
    game.setSurface(&secondWindow, 0, 900);
    assert(game.viewWidth() == 1920 && game.viewHeight() == 900);
    assert(game.framePacket(out) == Animating);
    game.setSurface(nullptr, 0, 0);
    assert(game.viewWidth() == 1920 && game.viewHeight() == 900);
    auto compare = [&](const char *name) {
        measure(name, "decoded-json", [&](float dt) { return session.frame(dt).size(); });
        measure(name, "packet", [&](float dt) { game.framePacket(out, dt); return out.length; });
    };
    assert(game.framePacket(out) == Animating && !out.data && !out.length);
    compare("GPU");
    assert(game.dispatchControl(103, 0, 4, 1, OCHA_DEV_POINTER));
    assert(game.framePacket(out) == (Animating | TextChanged | PanelValues));
    assert(string_view(reinterpret_cast<char *>(out.data), out.length).find("Pipeline / 测试") != string_view::npos);
    const auto *first = out.data;
    assert(game.framePacket(out) == Animating && !out.length && out.data == first);
    compare("static-text");
    assert(game.dispatchControl(103, 0, 8, 2, OCHA_DEV_POINTER));
    assert(game.framePacket(out, .016f) == (Animating | TextChanged | PanelValues));
    assert(game.framePacket(out, .020f) == (Animating | TextChanged) && out.data == first);
    assert(out.length == 9 && out.data[4] == 2); // count, x mask and x only
    compare("moving-text");
    assert(game.dispatchControl(103, 0, 0, 3, OCHA_DEV_POINTER));
    assert(game.framePacket(out) == (Animating | TextChanged | PanelValues));
    uint32_t rows;
    memcpy(&rows, out.data, sizeof(rows));
    assert(rows == 0 && out.length == 4 + 4 + 4 * 4); // clear, revision, four values
    assert(game.dispatchControl(104, 0, 1, 4, OCHA_DEV_POINTER));
    assert(game.framePacket(out) == (Animating | FontChanged | PanelValues));
    uint64_t offset;
    memcpy(&offset, out.data, sizeof(offset));
    assert(offset == 0x100000001ULL);
    assert(game.framePacket(out) == Animating && !out.length);
    assert(game.dispatchControl(104, 0, 0, 5, OCHA_DEV_POINTER));
    assert(game.framePacket(out) == (Animating | FontChanged | PanelValues));
    const array<uint8_t, 16> cleared{};
    assert(!memcmp(out.data, cleared.data(), cleared.size()));
    assert(game.framePacket(out) == Animating && !out.length);

    // A new stream can start without text or font deltas.
    assert(game.dispatchControl(103, 0, 4, 6, OCHA_DEV_POINTER));
    assert(game.dispatchControl(104, 0, 1, 6, OCHA_DEV_POINTER));
    const auto previous = session.frame();
    assert(previous.find("Pipeline / 测试") != string::npos && previous.find("fixture.font") != string::npos);
    session.open(root);
    const auto fresh = session.frame();
    assert(fresh.find(R"("texts":[])") != string::npos && fresh.find(R"("font":null)") != string::npos);
    assert(fresh.find(R"("label":"Volume","value":0)") != string::npos);
}

struct Trace {
    bool opened = false, closed = false;
    int updates = 0, responses = 0, last = 0;
    thread::id owner;
};

mutex traceLock;
condition_variable changed;
map<int64_t, Trace> traces;

void receive(int64_t id, int kind, int flags, unsigned events, uint8_t *data, size_t length) {
    lock_guard lock(traceLock);
    auto &t = traces[id];
    assert(!t.closed && flags >= 0);
    if (kind == Opened) {
        assert(!t.opened && (events & (1u << OCHA_FRAME)));
        t.opened = true;
        t.owner = this_thread::get_id();
    } else {
        assert(t.opened && t.owner == this_thread::get_id());
        if (kind == Response) ++t.responses;
        if (kind == Update) ++t.updates;
        if (kind == Closed) t.closed = true;
    }
    if (length) assert(data);
    t.last = flags;
    ocha_release(data);
    changed.notify_all();
}

Trace waitFor(int64_t id, auto condition) {
    unique_lock lock(traceLock);
    const auto ready = changed.wait_for(lock, chrono::seconds(10), [&] { return condition(traces[id]); });
    assert(ready);
    return traces[id];
}

void sessions(const string &plugin, const string &root) {
    auto open = [&]() {
        const auto id = ocha_start("", root.c_str(), plugin.c_str(), receive);
        assert(id > 0);
        waitFor(id, [](const Trace &t) { return t.opened; });
        return id;
    };
    const auto a = open(), b = open();
    assert(a != b);
    auto window = make_shared<int>(1);
    weak_ptr<void> held = window;
    setSessionSurface(a, window, 1280, 720);
    setSessionSurface(a, window, 1280, 720);
    window.reset();
    setSessionSurface(a, {}, 0, 0);
    assert(held.expired());
    auto submit = [](int64_t id, int type, int mode, float dt = 0.f) {
        return ocha_submit(id, type, 0, 0, 0, 0, 0, nullptr, dt, 0, mode);
    };
    assert(ocha_submit(a, OCHA_CONFIG, 0, OCHA_DEV_POINTER, 103, 8, 1, nullptr, 0, 0, Request) == 0);
    assert(waitFor(a, [](const Trace &t) { return t.responses == 1; }).last ==
           (Animating | TextChanged | PanelValues));
    // Explicit replies for moving text, concurrent with 20,000 one-way inputs
    // that change nothing. A final request is a FIFO barrier on each session.
    constexpr int count = 20000;
    thread first([&] {
        for (int i = 0; i < count; ++i)
            assert(submit(a, OCHA_FRAME, Request, (i & 1) ? .016f : .020f) == 0);
        auto result = waitFor(a, [](const Trace &t) { return t.responses == count + 1; });
        assert(result.last == (Animating | TextChanged) && result.updates == 0);
        assert(submit(a, OCHA_STOP, Request) == 0);
        waitFor(a, [](const Trace &t) { return t.closed; });
        assert(submit(a, OCHA_FRAME, Request) < 0);
    });
    for (int i = 0; i < count; ++i)
        assert(ocha_submit(b, OCHA_INPUT, OCHA_PHASE_DOWN, OCHA_DEV_KEY, 0, 0, 0,
                           "KeyZ", 0, 0, Post) == 0);
    first.join();
    assert(submit(b, OCHA_FRAME, Request) == 0);
    const auto other = waitFor(b, [](const Trace &t) { return t.responses == 1; });
    assert(other.last == Animating && other.updates == 0);
    assert(submit(b, OCHA_STOP, Request) == 0);
    waitFor(b, [](const Trace &t) { return t.closed; });
    assert(submit(b, OCHA_FRAME, Request) < 0);
    cout << "PASS concurrent native sessions, 20000 silent inputs, ordered shutdown and no late callbacks\n";
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 3);
    const auto plugin = fs::absolute(argv[1]).string();
    const auto root = fs::absolute(argv[2]);
    fs::create_directories(root / "data");
    ofstream(root / "data/a.arc") << "data";
    ofstream(root / "index.tsv") << "4\ta.arc\n";
    ofstream(root / "title.txt") << "Example";
    queries(plugin, root.string());
    frames(plugin, root.string());
    sessions(plugin, root.string());
}
