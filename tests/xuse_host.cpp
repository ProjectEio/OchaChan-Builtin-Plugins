#include "frame_json.hpp"
// Synthetic Xuse modules with background, sprite and a timed crossfade.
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
#include "xuse_fixture.hpp"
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
    put("Tide.cd3", xfixture::caller());
    put("weather.cd3", xfixture::callee());
    put("bg0007.bmp", xfixture::tile(800, 600, 0x26405b));
    put("bu0003.bmp", xfixture::tile(138, 256, 0xba5422));
    store(root / "index.tsv", index);
    store(root / "title.txt", "Xuse playback");
}
int main(int argc, char **argv) {
    assert(argc == 3);
    string path = argv[1], folder = argv[2];
    arrange(folder);
    ocha::Engine host("", &path);
    auto info = host.analyze(folder, false);
    if (info.find("playable\tyes\n") == info.npos)
        cerr << info << endl;
    assert(info.find("engine_id\txuse\n") != info.npos &&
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
    assert(key("Enter").find("Anchor") != string::npos);
    assert(key("Enter").find("Clouds") != string::npos);
    key("F5");
    key("Enter");
    for (int i = 0; i < 20; ++i)
        assert(poll(.01f).find("Horizon") == string::npos);
#ifdef __ANDROID__
    auto prior = display.seen.size();
    assert(prior >= 12);
#endif
    event(OCHA_PAUSE);
    for (int i = 0; i < 20; ++i)
        assert(poll(.1f).find("Horizon") == string::npos);
#ifdef __ANDROID__
    assert(prior == display.seen.size());
#endif
    event(OCHA_RESUME);
    assert(key("Enter").find("Horizon") == string::npos);
    for (int i = 0; i < 53; ++i)
        assert(poll(.01f).find("Horizon") == string::npos);
    assert(poll(.03f).find("Horizon") != string::npos);
    for (int i = 0; i < 12; ++i)
        poll(.02f);
    assert(key("Enter").find("Clear sky") != string::npos);
    assert(key("F9").find("Clouds") != string::npos);
    key("Enter");
    for (int i = 0; i < 8; ++i)
        poll(.1f);
    assert(poll().find("Horizon") != string::npos);
    assert(key("Enter").find("Clear sky") != string::npos);
    assert(key("Enter").find("剧本已结束") != string::npos);
#ifdef __ANDROID__
    assert(display.seen.size() >= 26);
#endif
    display.detach();
    event(OCHA_STOP);
    cout << "PASS Xuse nested call, return, flag, moving sprite, opacity, timed fade, pause and "
            "reload. frames="
         << frames << endl;
}
