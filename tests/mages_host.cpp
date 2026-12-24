// Run only against a separate, writable test installation with imported data.
// Exercises the real module loader, input routing, movie companion and save files.
#include "engine.hpp"
#include "frame_json.hpp"
#include <cassert>
#include <chrono>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#ifdef __ANDROID__
#include <media/NdkImageReader.h>
#include <unistd.h>
#endif
using namespace std;
namespace fs = std::filesystem;

struct Target {
#ifdef __ANDROID__
    AImageReader *reader = nullptr;
    ANativeWindow *window = nullptr;
    Target() {
        assert(AImageReader_new(1280, 720, AIMAGE_FORMAT_RGBA_8888, 4, &reader) == AMEDIA_OK);
        assert(AImageReader_getWindow(reader, &window) == AMEDIA_OK);
    }
    ~Target() { AImageReader_delete(reader); }
    void drain() {
        AImage *image = nullptr;
        if (AImageReader_acquireLatestImage(reader, &image) == AMEDIA_OK && image)
            AImage_delete(image);
    }
#else
    void *window = this;
    void drain() {}
#endif
};

int main(int argc, char **argv) {
    assert(argc == 3);
    const string library = argv[1], root = argv[2];
    assert(fs::is_regular_file(root + "/mages-test-root"));
    Target target;
    ocha::Engine host("", &library);
    ocha::test::FrameSession session(host);
    auto check = [](const string &reply, const string &expected) {
        if (reply.find(expected) == string::npos) {
            cerr << "Missing " << expected << " in " << reply.substr(0, 2600) << endl;
            abort();
        }
    };
    auto report = host.analyze(root, true);
    cout << report << endl;
    check(report, "engine_id\tmages\n");
    check(report, "playable\tyes\n");
    string panel, reply;
    auto tick = [&](int count = 1,float dt=.1f) {
        for (int i = 0; i < count; ++i) {
            reply = session.frame(dt);
            target.drain();
            auto split = reply.find("\"items\":[");
            if (split != string::npos)
                panel = reply.substr(split);
            assert(reply.find("无法打开视频") == string::npos);
        }
    };
    auto wants = [&](const string &label) {
        if (!label.empty()) check(panel, "\"label\":\"" + label);
    };
    auto key = [&](const string &code, const string &expected = "") {
        cout << "Input " << code << " -> " << expected << endl;
        assert(host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY));
        tick();
        wants(expected);
    };
    auto touch = [&](float x, float y, const string &expected) {
        OchaEvent ev{};
        ev.type = OCHA_TOUCH;
        ev.device = OCHA_DEV_POINTER;
        ev.phase = OCHA_PHASE_UP;
        ev.x = x;
        ev.y = y;
        host.dispatch(ev);
        tick();
        wants(expected);
    };
    auto end = [&] {
        cout<<"Detach surface"<<endl;
        host.setSurface(nullptr, 0, 0);
        OchaEvent ev{};
        cout<<"Stop game"<<endl;
        ev.type = OCHA_STOP;
        host.dispatch(ev);
        cout<<"Stopped"<<endl;
        panel.clear();
    };
    auto start = [&] {
        cout<<"Open game"<<endl;
        session.open(root);
        cout<<"Attach surface"<<endl;
        host.setSurface(target.window, 1280, 720);
        tick();
        if (panel.find("确认") != string::npos)
            key("Enter", "跳过");
        key("KeyE", "按回车");
        touch(550, 300, "开始游戏");
    };
    auto capture = [&](const string &tag) {
#ifdef __ANDROID__
        auto shots = [&] {
            size_t count = 0;
            for (auto &file : fs::directory_iterator(root))
                if (file.path().extension() == ".bmp" && file.file_size() == 1280*720*4+54)
                    ++count;
            return count;
        };
        auto n = shots();
        vector<fs::path> before;
        for (auto &file : fs::directory_iterator(root))
            if (file.path().extension() == ".bmp") before.push_back(file.path());
        key("F12");
        cout << "F12 " << tag << endl;
        assert(shots() == n+1);
        for (auto &file : fs::directory_iterator(root)) {
            auto path = file.path();
            if (path.extension() != ".bmp" || find(before.begin(), before.end(), path) != before.end()) continue;
            ifstream image(path, ios::binary);
            image.seekg(54);
            vector<uint8_t> pixels(1280*720*4);
            image.read(reinterpret_cast<char *>(pixels.data()), pixels.size());
            assert(image);
            int visible = 0, caption = 0;
            for (int y=0; y<720; ++y) for (int x=0; x<1280; ++x) {
                auto p = pixels.data()+((719-y)*1280+x)*4;
                if (p[0]+p[1]+p[2]>160) ++visible;
                if (y>=560 && y<=668 && x>420 && x<880 && p[0]+p[1]+p[2]>360) ++caption;
            }
            if (tag == "prologue" || tag == "starfield") {
                cout << "Prologue caption: " << caption << " bright pixels" << endl;
                assert(caption > (tag=="starfield" ? 1800:400) && visible < 32000);
            } else assert(visible > 80000);
        }
#else
        (void)tag;
#endif
    };
    auto playSeconds = [&](double seconds){
        auto start = chrono::steady_clock::now();
        while (chrono::duration<double>(chrono::steady_clock::now()-start).count()<seconds)
            tick();
    };
    start();
    capture("title");
    key("F1", "手柄");
    key("ArrowRight", "键盘与鼠标");
    key("Backspace", "开始游戏");
    key("F9", "消息速度");
    touch(562, 346, "消息速度");
    check(reply, "surface_size");
    check(reply, "1920x1080");
    touch(478, 346, "消息速度");
    check(reply, "1280x720");
    key("Backspace", "开始游戏");
    touch(1100, 94, "跳过视频");
    playSeconds(2.9);
    capture("prologue");
    key("Enter", "跳过视频");
    playSeconds(1.55);
    capture("starfield");
    key("Enter");
    tick(38);
    wants("自动");
    capture("first");
    key("Enter");
    tick(15);
    key("F2", "返回");
    key("Backspace", "自动");
    key("Digit1", "快速保存");
    key("Backspace", "自动");
    key("F11");
    check(reply, "fullscreen");
    key("F11");
    key("F8");
    key("F7", "快速存档 1    第");
    key("Backspace", "自动");
    key("F6", "存档 1");
    key("PageDown", "存档 9");
    if (panel.find("解锁") != string::npos)
        key("Insert");
    key("Enter");
    if (panel.find("取消") != string::npos) {
        key("ArrowLeft");
        key("Enter");
    }
    tick(12);
    wants("存档 9    第");
    key("Insert", "解锁");
    capture("saved");
    key("Backspace", "自动");
    end();

    start();
    key("F5", "存档 1");
    key("PageDown", "存档 9    第");
    wants("解锁");
    key("Insert", "锁定");
    key("Enter", "取消");
    key("ArrowLeft");
    key("Enter");
    tick(12);
    wants("自动");
    capture("restored");
    key("Escape", "取消");
    key("ArrowLeft");
    key("Enter");
    check(reply, "close_game");
    end();
    cout << "MAGES host test passed" << endl;
}
