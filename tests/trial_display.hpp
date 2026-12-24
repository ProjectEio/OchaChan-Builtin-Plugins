#pragma once
#include "engine.hpp"
#include "frame_json.hpp"
#include "android_output.hpp"
#include <cassert>
#include <set>
#include <iostream>

// Run publisher trials without opening an on-screen window. Android still
// renders into a real native surface. Only the number of different frames
// is reported. No images, script excerpts or audio are saved.
struct TrialDisplay : ocha::test::FrameSession {
    using FrameSession::FrameSession;
#ifdef __ANDROID__
    Output out;
    std::set<unsigned> seen;
#endif
    bool attached = false;
    void attach(bool drawOnAttach) {
        attached = true;
#ifdef __ANDROID__
        host.setSurface(out.window, 640, 360);
        if (drawOnAttach)
            consume();
#else
        (void)drawOnAttach;
        host.setSurface(reinterpret_cast<void *>(1), 1280, 720);
#endif
    }
    void consume() {
#ifdef __ANDROID__
        if (attached) {
            seen.insert(out.sample([](const uint8_t *base, int stride) {
                unsigned sum = 2166136261u;
                for (int y = 3; y < 360; y += 9)
                    for (int x = 80; x < 560; x += 8) {
                        auto p = base + y * stride + 4 * x;
                        for (int c = 0; c < 3; ++c)
                            sum = (sum ^ p[c]) * 16777619u;
                    }
                return sum;
            }));
        }
#endif
    }
    void detach() {
        host.setSurface(nullptr, 1280, 720);
        attached = false;
#ifdef __ANDROID__
        std::cout << "Android sampled distinct frames=" << seen.size() << std::endl;
        assert(seen.size() > 1);
#endif
    }
    void muteReader() {
#ifdef __ANDROID__
        host.dispatchInput("F10", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        for (int bus = 0; bus < 3; ++bus) {
            OchaEvent e{};
            e.type = OCHA_CONFIG;
            e.action = 120 + bus;
            e.value = 0;
            host.dispatch(e);
        }
        host.dispatchInput("Escape", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
#endif
    }
    void muteTaskforce() {
#ifdef __ANDROID__
        host.dispatchInput("F10", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        const char *targets[] = {"音乐    0%", "语音音量    0%", "音效    0%"};
        for (int bus = 0; bus < 3; ++bus) {
            OchaEvent e{};
            e.type = OCHA_INPUT;
            e.device = OCHA_DEV_KEY;
            e.phase = OCHA_PHASE_UP;
            e.action = 120 + bus;
            int clicks = 0;
            while (frame().find(targets[bus]) == std::string::npos) {
                assert(++clicks <= 11);
                host.dispatch(e);
            }
        }
        host.dispatchInput("Escape", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
#endif
    }
};
