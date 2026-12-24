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
    put("roll.AVI", string(istreambuf_iterator<char>(stream), {}));
    put("back.bmp", bitmap(640, 480, 0x00173b68));
    put("box.bmp", bitmap(160, 180, 0x00e25225));
    put("START.DSF", "WCLOSE 0\nWOPEN 0 TITLE 0 0 640 480\n");
    put("Global.DEF", "NUM $switch 0\n");
    put("adstart.dsf",
        "WOPEN 0 NOVEL 0 0 640 480\nGL 0 back\nGS 0 1\nFirst\nTP\n"
        "WOPEN 0 MOVIE 0 0 640 480\nMVP roll\nMVS\nWCLOSE 0\nWOPEN 0 NOVEL 0 0 640 480\n"
        "GS 0 1\nGL 1 box\nGP 1 0 100\nGS 1 1\nCIN 1 0 100 480 100\nCR 3\n"
        "Travel\nTP\nGO 1 1\nCSQ 1 1 1\nA choice\n- Left\n- Right\n"
        "IF $B == 1 West\nIF $B == 2 East\nTP\nRET\n");
    store(root / "title.txt", "DSF video and motion");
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
    assert(info.find("engine_id\tflyingshine\n") != info.npos &&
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
    event(OCHA_PAUSE);
    for (int i = 0; i < 35; ++i)
        poll(.1f);
    event(OCHA_RESUME);
    assert(key("Enter").find("Travel") == string::npos);
    for (int i = 0; i < 28; ++i)
        assert(poll(.04f).find("Travel") == string::npos);
    for (int i = 0; i < 29; ++i)
        assert(poll(.04f).find("Travel") == string::npos);
    for (int i = 0; i < 5; ++i)
        poll(.04f);
    assert(poll().find("Travel") != string::npos);
    key("Enter");
    for (int i = 0; i < 2; ++i)
        assert(poll(.1f).find("A choice") == string::npos);
    assert(poll(.06f).find("A choice") != string::npos);
    key("F5");
    key("ArrowDown");
    assert(key("Enter").find("East") != string::npos);
    assert(key("F9").find("A choice") != string::npos);
    assert(key("Enter").find("West") != string::npos);
    assert(key("Enter").find("剧本已结束") != string::npos);
#ifdef __ANDROID__
    assert(display.seen.size() >= 54);
#endif
    display.detach();
    event(OCHA_STOP);
    cout << "PASS Flying Shine title, paused video, moving sprite, timed transition and reload "
            "frames="
         << frames << endl;
}
