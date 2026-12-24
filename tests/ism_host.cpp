#include "frame_json.hpp"
// Native ISM invocation with original synthetic units, images and silent PCM.
#include <algorithm>
#include <cstdint>
#include "trial_display.hpp"
#include "runtime/inputs.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
using namespace std;
namespace fs = std::filesystem;
#include "fixture_bytes.hpp"
#include "ism_fixture.hpp"
static void arrange(const fs::path &root) {
    fs::create_directories(root / "data/Game");
    string index;
    auto store = [](const fs::path &path, const string &data) {
        ofstream out(path, ios::binary | ios::trunc);
        out.write(data.data(), data.size());
        out.close();
        assert(out);
    };
    auto put = [&](string name, string bytes) {
        store(root / "data/Game" / name, bytes);
        index += to_string(bytes.size()) + "\tGame/" + name + "\n";
    };
    put("Entry.ism", ism_fixture::start());
    put("Art.isa", ism_fixture::data());
    store(root / "index.tsv", index);
    store(root / "title.txt", "ISM runtime test");
}
int main(int argc, char **argv) {
    assert(argc == 3);
    string path = argv[1], folder = argv[2];
    arrange(folder);
    ocha::Engine host("", &path);
    auto info = host.analyze(folder, false);
    if (info.find("playable\tyes\n") == info.npos)
        cerr << info << endl;
    assert(info.find("engine_id\tism\n") != info.npos && info.find("playable\tyes\n") != info.npos);
    TrialDisplay display(host);
    display.open(folder);
    display.muteReader();
    display.attach(true);
    unsigned frames = 0;
    auto poll = [&](float dt = 0.f) {
        ++frames;
        auto out = display.frame(dt);
        display.consume();
        for (auto msg : {"失败", "无法", "无效", "暂不支持", "中断"})
            if (out.find(msg) != out.npos) {
                cerr << "frame=" << frames << " " << out << endl;
                abort();
            }
        return out;
    };
    auto key = [&](const char *code) {
        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return poll();
    };
    auto event = [&](int type) {
        OchaEvent e{};
        e.type = type;
        host.dispatch(e);
    };
    assert(key("Enter").find("Landing") != string::npos);
    for (int i = 0; i < 21; ++i)
        assert(poll(.01f).find("Landing") != string::npos);
    key("F5");
#ifdef __ANDROID__
    auto prior = display.seen.size();
    assert(prior >= 14);
#endif
    event(OCHA_PAUSE);
    for (int i = 0; i < 10; ++i)
        assert(poll(.13f).find("Landing") != string::npos);
#ifdef __ANDROID__
    assert(display.seen.size() == prior);
#endif
    event(OCHA_RESUME);
    for (int i = 0; i < 3; ++i)
        poll(.08f);
    assert(poll(.07f).find("Choose a side") != string::npos);
    assert(key("F9").find("Landing") != string::npos);
    for (int i = 0; i < 3; ++i)
        poll(.08f);
    assert(poll(.04f).find("Landing") != string::npos);
    assert(poll(.05f).find("Choose a side") != string::npos);
    auto click = [&](float x, float y) {
        OchaEvent e{};
        e.type = OCHA_DOWN;
        e.device = OCHA_DEV_POINTER;
        e.phase = OCHA_PHASE_DOWN;
        e.x = x;
        e.y = y;
        host.dispatch(e);
        e.type = OCHA_TOUCH;
        e.phase = OCHA_PHASE_UP;
        host.dispatch(e);
        return poll();
    };
    click(56, 200); // Left letterbox margin
    assert(poll(.05f).find("Choose a side") != string::npos);
    key("F5");
    click(850, 230);
    assert(poll(.04f).find("East") != string::npos);
    assert(key("F9").find("Choose a side") != string::npos);
    click(350, 260);
    assert(poll(.04f).find("West") != string::npos);
    key("F5");
    for (int i = 0; i < 3; ++i)
        poll(.09f);
    assert(poll(.09f).find("剧本已结束") != string::npos);
    assert(key("F9").find("West") != string::npos);
    for (int i = 0; i < 3; ++i)
        poll(.09f);
    assert(poll(.09f).find("剧本已结束") != string::npos);
    display.detach();
    event(OCHA_STOP);
    cout << "PASS ISM modules, thread, movement, fade, pause, click, replay. frames=" << frames
         << endl;
}
