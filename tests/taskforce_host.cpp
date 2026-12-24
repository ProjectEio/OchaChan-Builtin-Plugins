#include "frame_json.hpp"
// Optional host regression for the publisher's Taskforce trial. The second
// argument is a locally imported game folder, including index.tsv.
#include "trial_display.hpp"
#include "../plugins/taskforce/src/ui.hpp"
#include <cassert>
#include <iostream>
#include <string>
int main(int argc, char **argv) {
    using namespace std;
    assert(argc == 3);
    string plugin = argv[1];
    ocha::Engine host("", &plugin);
    auto info = host.analyze(argv[2], false);
    assert(info.find("engine_id\ttaskforce\n") != info.npos &&
           info.find("playable\tyes\n") != info.npos);
    TrialDisplay display(host);
    display.open(argv[2]);
    taskforce::Assets data;
    auto base = string(argv[2]) + "/data/Game/";
    assert(data.load(base + "taskforce.xml", base + "musume_trial.dat"));
    auto globals = [&] {
        taskforce::SaveData saved{};
        if (ocha::runtime::loadSaveFile(argv[2], "taskforce", &saved, sizeof saved) &&
            saved.format == 1 && saved.fingerprint == data.fingerprint)
            return saved.globals;
        return taskforce::Globals{};
    };
    const auto origin = globals();
    auto opening = [&](const taskforce::Globals &state) {
        taskforce::Player vm;
        vm.begin(data, true);
        vm.mark.origin = state;
        assert(state.apply(vm.values));
        bool pressed = false;
        for (unsigned i = 0; i < 48; ++i) {
            assert(vm.advance(vm.choiceCount() ? 0 : -1));
            if (vm.stop == taskforce::Stop::Buttons) {
                assert(!pressed && vm.buttons.size() == 3);
                pressed = true;
            } else if (vm.stop == taskforce::Stop::Options) {
                assert(pressed && vm.choiceCount() == 2);
                return true;
            } else if (vm.stop == taskforce::Stop::Text) {
                assert(pressed);
                return false;
            }
        }
        assert(false);
        return false;
    };
    bool unlocked = opening(origin);
    display.muteTaskforce();
    display.attach(false);
    float tick = .1f;
    auto frame = [&]() {
        auto json = display.frame(tick);
        display.consume();
        assert(json.find("无法解码") == string::npos && json.find("执行状态无效") == string::npos &&
               json.find("解码失败") == string::npos && json.find("资源缺失") == string::npos);
        auto pos = json.find("\"texts\":");
        auto end = json.find(",\"notifications\":", pos);
        assert(pos != json.npos && end != json.npos);
        return json.substr(pos, end - pos);
    };
    auto key = [&](const char *code) {
        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return frame();
    };
    for (int i = 0; i < 46; ++i)
        frame();
    OchaEvent e{};
    e.device = OCHA_DEV_POINTER;
    e.type = OCHA_DOWN;
    e.phase = OCHA_PHASE_DOWN;
    // Inside the first picture button, with the 4:3 screen centered.
    e.x = 160 + 50 * 1.2f;
    e.y = 352 * 1.2f;
    host.dispatch(e);
    e.type = OCHA_TOUCH;
    e.phase = OCHA_PHASE_UP;
    host.dispatch(e);
    string first;
    for (int i = 0; i < 128; ++i)
        first = frame();
    if (unlocked) {
        // After completion the title offers an extra two-way branch before
        // the prologue. Pick its first answer and let the intro finish.
        assert(first.size() > 64);
        key("Enter");
        for (int i = 0; i < 65; ++i)
            first = frame();
    }
    assert(first.size() > 64);
    assert(key("F5") == first);
    auto second = key("Enter");
    assert(second != first && second.size() > 64);
    assert(key("F9") == first);
    assert(key("Enter") == second);
    e.type = OCHA_PAUSE;
    host.dispatch(e);
    assert(frame() == second);
    e.type = OCHA_RESUME;
    host.dispatch(e);
    assert(frame() == second);
    assert(key("PageUp") != second);
    assert(key("Escape") == second);
    display.detach();
    e.type = OCHA_STOP;
    host.dispatch(e);
    cout << "PASS Taskforce original host entry, timed title, touch, dialogue, quick save/load and "
            "pause"
         << endl;

    // Compare the VM's blocking states to actual input delivered through the
    // SDK, including five-day schedules and the final quit. No frames, labels
    // or script strings are written to disk.
    display.open(argv[2]);
    tick = 0;
    auto menu = key("F10");
    if (menu.find("语音    开") != string::npos) {
        key("ArrowDown");
        assert(key("Enter").find("语音    关") != string::npos);
    } else
        assert(menu.find("语音    关") != string::npos);
    key("Escape");
    taskforce::Player expected;
    expected.begin(data, false);
    expected.mark.origin = origin;
    assert(origin.apply(expected.values));
    assert(expected.advance());
    unsigned picks = 0, selections = 0, pages = 0;
    auto visible = frame();
    for (unsigned i = 0; i < 12000; ++i) {
        int pick = -1;
        if (expected.stop == taskforce::Stop::Text) {
            ++pages;
            assert(visible.size() > 32);
        }
        if (expected.choiceCount()) {
            pick = 0;
            bool prelude = !pages && unlocked && expected.stop == taskforce::Stop::Options;
            if (!prelude)
                ++picks;
            if (expected.stop == taskforce::Stop::Options && !prelude) {
                ++selections;
                if (selections == 4 || picks == 29)
                    pick = 1;
                if (picks == 63)
                    pick = 3;
            } else if (expected.stop == taskforce::Stop::Buttons && expected.buttons.size() >= 4)
                pick = 2;
            else if (expected.stop == taskforce::Stop::Schedule && expected.week.size() < 5)
                pick = "03133"[expected.week.size()] - '0';
            assert(pick < expected.choiceCount());
            for (int j = 0; j < pick; ++j)
                key("ArrowDown");
        }
        visible = key("Enter");
        if (!expected.advance(pick))
            break;
    }
    assert(expected.ended && expected.error.empty() && pages == 3695);
    assert(visible.find("剧本已结束") != string::npos);
    key("F10");
    assert(key("Enter").find("语音    开") != string::npos);
    host.dispatch(e);
    assert(opening(globals()));
    cout << "PASS Taskforce host replayed " << pages
         << " pages through final quit with voice disabled, unlocked menu=" << unlocked << endl;
}
