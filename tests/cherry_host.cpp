#include "frame_json.hpp"
// Run with a two-second 25fps MPEG test pattern as the third argument.
// The generated installation contains no publisher content.
#include "trial_display.hpp"
#include "runtime/inputs.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
using namespace std;
namespace fs = std::filesystem;
static string word(unsigned n) {
    return string{char(n), char(n >> 8), char(n >> 16), char(n >> 24)};
}
static string little(unsigned n) { return word(n); }
namespace cherry_fixture {
#include "cherry_fixture.hpp"
}
static string bitmap(unsigned w, unsigned h, unsigned color) {
    auto len = w * h * 4;
    string body = "BM" + word(54 + len) + word(0) + word(54) + word(40) + word(w) + word(h) +
                  word(0x200001) + word(0) + word(len);
    body.resize(54);
    for (unsigned i = 0; i < w * h; ++i)
        body += word(color);
    return body;
}
static void arrange(const fs::path &root, const char *film) {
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
    ifstream stream(film, ios::binary);
    assert(stream);
    put("roll.m1v", string(istreambuf_iterator<char>(stream), {}));
    auto sheet = bitmap(160, 40, 0xffd23457);
    for (int y = 0; y < 40; ++y)
        for (int x = 80; x < 160; ++x)
            sheet.replace(54 + (y * 160 + x) * 4, 4, word(0xff92eb17));
    put("button.bmp", sheet);
    using namespace cherry_fixture;
    Gs3 p;
    p.say("First");
    p.op(0x30, p.str("roll.m1v") + Gs3::words({~0u, ~0u, ~0u, ~0u}));
    p.say("Arrival");
    p.op(0x70, Gs3::integer(0));
    p.op(0x73, p.str("button.bmp"));
    for (unsigned n = 0; n < 2; ++n) {
        string args;
        for (unsigned v : {2u, 100 + n * 200, 100u, 80u, 40u, 0u, 0u, 80u, 0u})
            args += Gs3::integer(v);
        p.op(0x75, args + p.label(n ? "r" : "l") + little(~0u));
    }
    p.op(0x71);
    p.op(0x72, Gs3::integer(14));
    p.mark("l");
    p.say("Red");
    p.op(0x42);
    p.mark("r");
    p.say("Blue");
    p.end();
    put("START.SCW", p.build());
    store(root / "title.txt", "GsWin video and graphical menu");
    store(root / "index.tsv", index);
}
int main(int argc, char **argv) {
    assert(argc == 4);
    string path = argv[1], folder = argv[2];
    arrange(folder, argv[3]);
    ocha::Engine host("", &path);
    auto info = host.analyze(folder, false);
    if (info.find("playable\tyes\n") == info.npos)
        cerr << info << endl;
    assert(info.find("engine_id\tcherry\n") != info.npos &&
           info.find("playable\tyes\n") != info.npos);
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
            assert(out.find(msg) == out.npos);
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
    assert(key("Enter").find("First") != string::npos);
    key("Enter");
    for (int i = 0; i < 20; ++i)
        poll(.04f);
#ifdef __ANDROID__
    assert(display.seen.size() >= 18);
    auto beforePause = display.seen.size();
#endif
    event(OCHA_PAUSE);
    for (int i = 0; i < 35; ++i)
        poll(.1f);
#ifdef __ANDROID__
    assert(display.seen.size() == beforePause);
#endif
    event(OCHA_RESUME);
    assert(key("Enter").find("Arrival") == string::npos);
    for (int i = 0; i < 26; ++i)
        assert(poll(.04f).find("Arrival") == string::npos);
    for (int i = 0; i < 6; ++i)
        poll(.04f);
    assert(poll().find("Arrival") != string::npos);
    key("Enter");
    key("F5");
    key("ArrowRight");
    assert(key("Enter").find("Blue") != string::npos);
    key("F9");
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
    auto gap = click(450, 142);
    assert(gap.find("Red") == string::npos && gap.find("Blue") == string::npos);
    assert(click(560, 142).find("Blue") != string::npos);
    key("F9");
    assert(click(320, 142).find("Red") != string::npos);
    assert(key("Enter").find("剧本已结束") != string::npos);
#ifdef __ANDROID__
    assert(display.seen.size() >= 33);
#endif
    display.detach();
    event(OCHA_STOP);
    cout << "PASS Cherry SCW, paused video, graphical selection and reload frames=" << frames
         << endl;
}
