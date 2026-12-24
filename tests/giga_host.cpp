#include "frame_json.hpp"
// The test installation contains original synthetic MOA data and silent PCM.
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
static string word(unsigned n) {
    return string{char(n), char(n >> 8), char(n >> 16), char(n >> 24)};
}
#include "fixture_bytes.hpp"
#include "gxp_fixture.hpp"
namespace mwb_fixture {
#include "giga_fixture.hpp"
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
    using namespace mwb_fixture;
    using gxp_fixture::bundle;
    auto script = Moa{}.flow(0, true);
    put("bincode.gxp", bundle({{u"bincode\\moacode.mwb", script}}));
    put("data.gxp", bundle({{u"bg/朝.bmp", bitmap(640, 360, 0x10537b)},
                            {u"body/coat.bmp", bitmap(196, 294, 0xfc602b)},
                            {u"body/eyes.bmp", bitmap(160, 80, 0x74b620)},
                            {u"music/intro.wav", wave()},
                            {u"se/bell.wav", wave()},
                            {u"voice/hello.wav", wave()}}));
    store(root / "index.tsv", index);
    store(root / "title.txt", "Moa action test");
}
int main(int argc, char **argv) {
    assert(argc == 3);
    string path = argv[1], folder = argv[2];
    arrange(folder);
    ocha::Engine host("", &path);
    auto info = host.analyze(folder, false);
    if (info.find("playable\tyes\n") == info.npos)
        cerr << info << endl;
    assert(info.find("engine_id\tgiga\n") != info.npos &&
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
    assert(key("Enter").find("Harbour") != string::npos);
    key("F5");
    assert(key("Enter").find("Lights") != string::npos);
    assert(key("F9").find("Harbour") != string::npos);
    assert(key("Enter").find("Lights") != string::npos);
    key("Enter");
    for (int i = 0; i < 11; ++i)
        assert(poll(.016f).find("Left") == string::npos);
#ifdef __ANDROID__
    auto beforePause = display.seen.size();
    assert(beforePause >= 8);
#endif
    event(OCHA_PAUSE);
    for (int i = 0; i < 20; ++i)
        poll(.1f);
#ifdef __ANDROID__
    assert(beforePause == display.seen.size());
#endif
    event(OCHA_RESUME);
    assert(key("Enter").find("Left") == string::npos);
    for (int i = 0; i < 19; ++i)
        assert(poll(.016f).find("Left") == string::npos);
    assert(poll(.030f).find("Left") != string::npos);
    key("F5");
    key("ArrowDown");
    assert(key("Enter").find("Sea") != string::npos);
    assert(key("F9").find("Right") != string::npos);
    assert(key("Enter").find("Hill") != string::npos);
    assert(key("Enter").find("剧本已结束") != string::npos);
#ifdef __ANDROID__
    assert(display.seen.size() >= 24);
#endif
    display.detach();
    event(OCHA_STOP);
    cout << "PASS GXP subroutine, portrait, layers, motion, paused timer and reload frames="
         << frames << endl;
}
