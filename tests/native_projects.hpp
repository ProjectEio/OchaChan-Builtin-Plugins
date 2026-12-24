#pragma once
#include "frame_json.hpp"
static void checkNativeProject(ocha::test::FrameSession &session, const string &name, string frame) {
    auto &host = session.host;
    auto advance = [&](int times) {
        for (int i = 0; i < times; i++) {
            frame = session.frame(.1f);
            if (frame.find("[\"animating\",\"1\"]") == string::npos ||
                frame.find("执行中止") != string::npos)
                throw runtime_error("project stopped " + frame);
        }
    };
    auto key = [&](const char *code, int phase) {
        host.dispatchInput(code, phase, 0, 0, OCHA_DEV_KEY);
    };
#ifdef __ANDROID__
    auto pixel = [&](int x, int y) {
        Output output;
        host.setSurface(output.window, 640, 360);
        auto p = output.pixel(x, y);
        host.setSurface(nullptr, 0, 0);
        return p;
    };
#endif
    if (name == "defold-pong") {
        if (frame.find("smallest_pixel-7.ttf") == string::npos ||
            frame.find("0 : 0") == string::npos)
            throw runtime_error("initial score " + frame);
#ifdef __ANDROID__
        auto start = pixel(34, 180);
#endif
        key("ArrowUp", OCHA_PHASE_DOWN);
        advance(4);
#ifdef __ANDROID__
        if (!start || pixel(34, 180) == start)
            throw runtime_error("paddle did not move");
#endif
        key("ArrowUp", OCHA_PHASE_UP);
        for (int i = 0; i < 250 && frame.find("0 : 0") != string::npos; i++)
            advance(1);
        if (frame.find(" : ") == string::npos || frame.find("0 : 0") != string::npos)
            throw runtime_error("score never changed " + frame);
    } else if (name == "defold-breakout") {
#ifdef __ANDROID__
        // Native 640 by 1136 portrait framebuffer, centred inside a 640 by 360 surface.
        auto greenPixels = [&]() {
            Output output;
            host.setSurface(output.window, 640, 360);
            auto count = output.sample([](const uint8_t *pixels, int stride) {
                unsigned green = 0;
                for (int y = 0; y < 180; ++y)
                    for (int x = 219; x <= 420; ++x) {
                        auto p = pixels + y * stride + x * 4;
                        if (p[1] > p[0] + 30 && p[1] > p[2] + 30)
                            ++green;
                    }
                return green;
            });
            host.setSurface(nullptr, 0, 0);
            return count;
        };
        auto bricks = greenPixels();
        auto ball = pixel(320, 316);
#endif
        key("ArrowLeft", OCHA_PHASE_DOWN);
        advance(3);
        key("ArrowLeft", OCHA_PHASE_UP);
        key("Space", OCHA_PHASE_DOWN);
        advance(1);
#ifdef __ANDROID__
        if (pixel(320, 316) == ball || pixel(277, 316) != ball)
            throw runtime_error("parent transform did not move attached ball");
#endif
        key("Space", OCHA_PHASE_UP);
        advance(2);
#ifdef __ANDROID__
        if (pixel(277, 316) == ball)
            throw runtime_error("release did not launch ball");
#endif
        advance(10);
#ifdef __ANDROID__
        if (greenPixels() + 40 >= bricks)
            throw runtime_error("no brick disappeared after collision");
#endif
        advance(33);
    } else if (name == "gm-pong") {
        auto zero = string(",\"0\"]");
        if (frame.find(zero) == string::npos)
            throw runtime_error("initial GML score " + frame);
#ifdef __ANDROID__
        auto start = pixel(24, 190);
#endif
        key("KeyW", OCHA_PHASE_DOWN);
        advance(9);
#ifdef __ANDROID__
        if (!start || pixel(24, 190) == start)
            throw runtime_error("GML keyboard movement");
#endif
        key("KeyW", OCHA_PHASE_UP);
        for (int i = 0; i < 2000 && frame.find("Press any key") == string::npos; i++)
            advance(1);
        if (frame.find(",\"10\"]") == string::npos || frame.find("Press any key") == string::npos)
            throw runtime_error("GML did not finish the round " + frame);
        key("Space", OCHA_PHASE_UP);
        advance(2);
        auto first = frame.find(zero);
        if (first == string::npos || frame.find(zero, first + 1) == string::npos ||
            frame.find("Press any key") != string::npos)
            throw runtime_error("GML did not reset both scores " + frame);
    } else if (name == "cocos-snake") {
        auto tap = [&](int x, int y) {
            OchaEvent e{};
            e.x = float(x);
            e.y = float(y);
            e.type = OCHA_DOWN;
            e.device = OCHA_DEV_POINTER;
            e.phase = OCHA_PHASE_DOWN;
            host.dispatch(e);
            e.type = OCHA_TOUCH;
            e.phase = OCHA_PHASE_UP;
            host.dispatch(e);
        };
        advance(3);
#ifdef __ANDROID__
        auto start = pixel(215, 72);
#endif
        tap(426, 145);
        advance(2);
#ifdef __ANDROID__
        if (pixel(215, 72) == start)
            throw runtime_error("Cocos scene did not change");
#endif
        // Each of the three random maps has a barrier along this path.
        // A second tap resumes movement when the game pauses after a collision.
        for (int i = 0; i < 15 && frame.find("重玩") == string::npos; ++i) {
            if (i != 0 && i != 5)
                tap(1050, 100);
            tap(1050, 100);
            advance(2);
        }
        if (frame.find("重玩") == string::npos || frame.find("最高纪录") == string::npos)
            throw runtime_error("no game over " + frame);
        tap(426, 480);
        advance(3);
        if (frame.find("重玩") != string::npos)
            throw runtime_error("restart failed " + frame);
    } else
        throw runtime_error("missing project checks " + name);
}
