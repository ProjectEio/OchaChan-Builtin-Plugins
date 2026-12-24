#include "engine.hpp"
#include "frame_json.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <set>
#include <thread>
#include <memory>
#ifdef __ANDROID__
#include <media/NdkImageReader.h>
#include <unistd.h>
#endif
using namespace std;

#ifdef __ANDROID__
struct Screen {
    AImageReader *reader = nullptr;
    ANativeWindow *window = nullptr;
    set<unsigned> frames;
    Screen() {
        if (AImageReader_new(640, 360, AIMAGE_FORMAT_RGBA_8888, 3, &reader) ||
            AImageReader_getWindow(reader, &window)) throw runtime_error("image reader");
    }
    ~Screen() { AImageReader_delete(reader); }
    void read() {
        AImage *im = nullptr;
        for (int i = 0; i < 50 && !im; ++i) {
            AImageReader_acquireLatestImage(reader, &im);
            if (!im) usleep(1000);
        }
        if (!im) return;
        uint8_t *p = nullptr;
        int n = 0, stride = 0;
        if (AImage_getPlaneData(im, 0, &p, &n) || AImage_getPlaneRowStride(im, 0, &stride))
            throw runtime_error("read pixels");
        unsigned hash = 2166136261;
        bool visible = false;
        for (int y = 1; y < 359; y += 7)
            for (int x = 5; x < 639; x += 7) {
                auto pixel = reinterpret_cast<uint32_t *>(p + stride * y)[x] & 0xffffff;
                visible |= pixel != 0;
                hash = (hash ^ pixel) * 16777619;
            }
        if (visible) frames.insert(hash);
        AImage_delete(im);
    }
};
#endif

int runGame(int argc, char **argv) {
    if (argc != 5) return 2;
    try {
        string id = argv[3], mode = argv[4];
        string paths = argv[1];
#ifdef __ANDROID__
        std::unique_ptr<Screen> display;
        if (mode != "reject" && mode != "platform") display = std::make_unique<Screen>();
#endif
        ocha::Engine host("", &paths);
        auto info = host.analyze(argv[2], false);
        cout << id << " " << argv[2] << endl;
        if (mode == "reject") return info.find("playable\tno\n") != string::npos ? 0 : 3;
        if (info.find("playable\tyes\n") == string::npos ||
            info.find("engine_id\t" + id + "\n") == string::npos ||
            info.find("local-web") != string::npos)
            throw runtime_error(info);
        ocha::test::FrameSession session(host);
        session.open(argv[2]);
        if (mode == "platform") {
            auto result = session.frame();
            if (result.find("[\"open_player\",\"inner/game.pck\",\"godot\"]") == string::npos)
                throw runtime_error("bad player handoff " + result);
            cout << "PASS Godot handoff" << endl;
            return 0;
        }
#ifdef __ANDROID__
        auto &screen = *display;
        host.setSurface(screen.window, 640, 360);
        if (mode != "audio") screen.read();
#endif
        for (int t = 0; t < 240; ++t) {
            if (t == 80 || t == 158) host.dispatchInput("Enter", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY);
            if (t == 90 || t == 171) host.dispatchInput("Enter", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            if (t == 112) host.dispatchInput("ArrowRight", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY);
            if (t == 140) host.dispatchInput("ArrowRight", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            if (t == 191) host.dispatchInput("F5", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            if (t == 220) host.dispatchInput("F9", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            auto frame = session.frame(1.f / 60);
            if (id == "tic80" && ((t == 191 && frame.find("已存档") == string::npos) ||
                                  (t == 220 && frame.find("已读档") == string::npos)))
                throw runtime_error("TIC-80 persistence failed " + frame);
            if (mode == "movie" && (t == 90 || t == 171)) {
                auto flag = t == 90 ? "[\"animating\",\"0\"]" : "[\"animating\",\"1\"]";
                if (frame.find(flag) == string::npos) throw runtime_error("pause/resume " + frame);
            }
            if (mode == "game" && frame.find("[\"animating\",\"1\"]") == string::npos)
                throw runtime_error("game stopped " + frame);
#ifdef __ANDROID__
            if (mode != "audio") screen.read();
#endif
        }
#ifdef __ANDROID__
        cout << "visible frames=" << screen.frames.size() << endl;
        if (mode != "audio" && screen.frames.size() < 2) throw runtime_error("no change on screen");
        host.setSurface(nullptr, 0, 0);
#endif
        if (mode == "game") {
            session.open(argv[2]);
            if (session.frame(1.f / 60).find("[\"animating\",\"1\"]") == string::npos)
                throw runtime_error("restart failed");
        }
        cout << "PASS " << id << endl;
    } catch (const exception &e) {
        cerr << e.what() << endl;
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    // Mirror the Android engine thread and join it before process teardown.
    int result = 1;
    std::thread game([&]() { result = runGame(argc, argv); });
    game.join();
    return result;
}
