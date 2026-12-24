#include "frame_json.hpp"
// Feed input through the real module and compare blocking states with the
// SCB instruction stream. The publisher trial is read locally only.
#include "trial_display.hpp"
#include "../plugins/caramelbox/src/player.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace caramel;
    assert(argc == 3);
    string plugin = argv[1], folder = argv[2];
    ocha::Engine host("", &plugin);
    auto info = host.analyze(folder, false);
    if (info.find("engine_id\tcaramelbox\n") == info.npos ||
        info.find("playable\tyes\n") == info.npos) {
        cerr << info << endl;
        return 2;
    }
    TrialDisplay display(host);
    display.open(folder);
    display.muteReader();
    Program g;
    assert(g.mount(folder + "/data/Game/trial.bin") && g.compile());
    auto frame = [&](float dt) {
        auto s = display.frame(dt);
        display.consume();
        assert(s.find("无法解码") == s.npos && s.find("解码失败") == s.npos &&
               s.find("上传失败") == s.npos && s.find("无法合成") == s.npos &&
               s.find("暂不支持") == s.npos && s.find("无法读取该存档") == s.npos);
        return s;
    };
    auto key = [&](const char *name) {
        host.dispatchInput(name, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return frame(0);
    };
    OchaEvent evt{};
    display.attach(true);
    key("Enter");
    for (int i = 0; i < 33; i++)
        frame(.1f);
    evt.type = OCHA_PAUSE;
    host.dispatch(evt);
    frame(.1f);
    evt.type = OCHA_RESUME;
    host.dispatch(evt);
    display.detach();
    Player vm;
    assert(vm.begin(g) && vm.step());
    assert(vm.delay == 3000 && vm.step() && vm.message);
    auto visible = frame(0);
    unsigned choices = 0, pages = 0, delays = 0;
    for (int i = 0; i < 9000; i++) {
        int pick = -1;
        if (!vm.choices.empty()) {
            assert(visible.find(vm.choices[0].label) != visible.npos);
            key("F5");
            auto chosen = vm.choices.size() - 1;
            for (size_t j = 0; j < chosen; j++)
                key("ArrowDown");
            key("Enter");
            visible = key("F9");
            assert(visible.find(vm.choices[0].label) != visible.npos);
            pick = 0;
            ++choices;
        } else if (vm.message) {
            auto &s = vm.message->plain;
            if (s.find_first_of("\n\\\"\r\t") == s.npos && visible.find(s) == visible.npos) {
                cerr << "host divergence " << vm.unit->file << " +" << vm.at << " page=" << pages
                     << endl;
                return 3;
            }
            ++pages;
        } else
            ++delays;
        if (!choices && pages == 10 && vm.message) {
            key("F5");
            key("Enter");
            auto restored = key("F9");
            assert(restored.find(vm.message->plain) != restored.npos);
        }
        if (pick >= 0) {
            evt.device = OCHA_DEV_POINTER;
            evt.x = 510;
            evt.y = 355 - 40 * float(vm.choices.size());
            evt.type = OCHA_DOWN;
            evt.phase = OCHA_PHASE_DOWN;
            host.dispatch(evt);
            evt.type = OCHA_TOUCH;
            evt.phase = OCHA_PHASE_UP;
            host.dispatch(evt);
            visible = frame(0);
        } else
            visible = key("Enter");
        if (!vm.step(pick))
            break;
    }
    assert(vm.ended && vm.day == 7 && vm.error.empty() &&
           visible.find("剧本已结束") != visible.npos);
    assert(choices >= 7 && pages > 4000);
    evt.type = OCHA_STOP;
    host.dispatch(evt);
    cout << "PASS Caramel BOX original host, timed boot, touch, all chapters, resume, menus="
         << choices << " text=" << pages << " other timed=" << delays << endl;
}
