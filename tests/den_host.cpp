#include "frame_json.hpp"
// Exercise the installed trial through the normal host and real plugin DLL.
// No game assets or text are emitted by this test.
#include "trial_display.hpp"
#include "../plugins/den/src/player.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace den;
    assert(argc == 3);
    string path = argv[1], folder = argv[2];
    ocha::Engine host("", &path);
    auto info = host.analyze(folder, false);
    assert(info.find("engine_id\tden\n") != info.npos && info.find("playable\tyes\n") != info.npos);
    TrialDisplay display(host);
    display.open(folder);
    display.muteReader();
    Program game;
    for (string name : {"adv", "bgm", "script", "se", "sec", "std", "system", "voice"}) {
        name += ".dat";
        assert(game.mount(name, folder + "/data/Game/" + name));
    }
    assert(game.compile() && Player::verify(game));
    auto poll = [&](float dt) {
        auto s = display.frame(dt);
        display.consume();
        assert(s.find("无法合成") == s.npos && s.find("无法解码") == s.npos &&
               s.find("遇到暂不支持") == s.npos && s.find("无法读取该存档") == s.npos &&
               s.find("上传失败") == s.npos);
        return s;
    };
    auto key = [&](const char *code) {
        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return poll(0);
    };
    display.attach(true);
    assert(key("Enter").find("script010") != string::npos);
    key("F5");
    OchaEvent e{};
    e.device = OCHA_DEV_POINTER;
    e.type = OCHA_DOWN;
    e.phase = OCHA_PHASE_DOWN;
    e.x = 500;
    e.y = 88;
    host.dispatch(e);
    e.type = OCHA_TOUCH;
    e.phase = OCHA_PHASE_UP;
    host.dispatch(e);
    for (int i = 0; i < 85; ++i)
        poll(.1f);
    e.type = OCHA_PAUSE;
    host.dispatch(e);
    poll(.1f);
    e.type = OCHA_RESUME;
    host.dispatch(e);
    assert(key("F9").find("script016") != string::npos);
    for (int j = 0; j < 6; ++j)
        key("ArrowDown");
    assert(key("Enter").find("缺少资源") != string::npos);
    key("ArrowDown");
    auto absent = key("Enter");
    assert(absent.find("缺少资源") != absent.npos && absent.find("voice/") != absent.npos);
    display.detach();
    unsigned pages = 0, timers = 0, ends = 0, branches = 0;
    for (int unit = 0; unit < 7; ++unit)
        for (int mode = 0; mode < (unit == 3 || unit == 4 ? 2 : 1); ++mode) {
            auto displayed = key("F9");
            assert(displayed.find("script010") != displayed.npos);
            Player vm;
            vm.game = &game;
            assert(vm.step());
            for (int steps = 0; steps < 6000; ++steps) {
                int pick = -1;
                if (!vm.choices.empty()) {
                    pick = vm.unit ? mode : unit;
                    if (vm.unit)
                        ++branches;
                    assert(size_t(pick) < vm.choices.size() && vm.unavailable(pick).empty());
                    for (int j = 0; j < pick; ++j)
                        key("ArrowDown");
                } else {
                    if (vm.delay)
                        ++timers;
                    else
                        ++pages;
                    if (vm.text.size() > 1 && vm.speed &&
                        size_t((u8(vm.text[0]) < 128) ? 1 : 3) < vm.text.size())
                        displayed = key("Enter");
                    if (!vm.text.empty()) {
                        auto first = vm.text.substr(0, vm.text.find('\n'));
                        if (first.find_first_of("\"\\\r\t") == first.npos)
                            assert(displayed.find(first) != displayed.npos);
                    }
                }
                displayed = key("Enter");
                if (!vm.step(pick))
                    break;
            }
            assert(vm.ended && vm.error.empty());
            assert(displayed.find("剧本已结束") != displayed.npos);
            ++ends;
        }
    e.type = OCHA_STOP;
    host.dispatch(e);
    assert(ends == 9 && branches == 5);
    cout << "PASS Den host input, timed rendering, absent release, quick load, pause, routes="
         << ends << " pages=" << pages << " timed=" << timers << endl;
}
