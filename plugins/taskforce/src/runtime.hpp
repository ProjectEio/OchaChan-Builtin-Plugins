#pragma once
#include "ui.hpp"
#include "mixer.hpp"
namespace taskforce {
struct Runtime : Interface {
    Mixer mixer;
    bool started = false, paused = false;
    ~Runtime() { stop(); }
    void stop() {
        if (started) {
            mixer.stop(env);
            started = false;
        }
        clear();
        vm = {};
        arc = {};
        env = nullptr;
        history.clear();
        failed = paused = hidden = false;
        reason.clear();
        panel = Panel::None;
        focus = 0;
        automatic = pace = 0;
    }
    void notice(const string &s) const { ocha_notify(env, OCHA_NOTICE_MESSAGE, s.c_str()); }
    void block(string message) {
        failed = true;
        reason = std::move(message);
        mixer.paused = true;
        hidden = false;
        panel = Panel::None;
        notice(reason);
    }
    static string lookup(ocha_session h, const string &suffix, const string &wanted) {
        auto files = ocha_list_files(h, suffix.c_str());
        char rel[1025];
        string found;
        while (ocha_next_path(&files, rel, sizeof(rel)) > 0) {
            if (ocha_valid_path(rel) && lower(rel) == lower(wanted)) {
                if (!found.empty())
                    return {};
                found = rel;
            }
        }
        return found;
    }
    static bool entryReady(Assets &data) {
        Player first;
        first.begin(data);
        // Follow the original entry and timed operations to the first
        // interactive screen. A script containing only wait/quit is not a game.
        for (unsigned i = 0; i < 512; ++i) {
            if (!first.advance())
                return data.fail(first.error.empty() ? "Taskforce 入口没有可操作画面"
                                                     : first.error);
            if (first.stop == Stop::Delay || first.stop == Stop::Interruptible)
                continue;
            if (first.stop == Stop::Text || first.stop == Stop::Options ||
                first.stop == Stop::Buttons || first.stop == Stop::Schedule ||
                first.stop == Stop::Map || first.stop == Stop::Inventory)
                return true;
            if (first.stop == Stop::Key && (!first.background.empty() || !first.layers.empty()))
                return true;
        }
        return data.fail("Taskforce 入口等待次数超限");
    }
    int onParse(ocha_session h) {
        stop();
        string entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        string root = string(ocha_data_dir(h)) + "/";
        string xml = lookup(h, ".xml", dir + "taskforce.xml");
        if (xml.empty()) {
            using namespace ocha::pack;
            MountedPack pack;
            if (!mountArchive<mountTaskforceDat>((root + entry).c_str(), pack))
                return ocha_index_only(h, "Taskforce 资源包结构不完整或版本不支持");
            auto msg = "Taskforce DAT 目录共 " + to_string(pack.entries.size()) +
                       " 个条目，缺少同目录 taskforce.xml";
            return ocha_index_only(h, msg.c_str());
        }
        auto size = fileSize(root + xml);
        if (!size || size > 262144)
            return ocha_index_only(h, "Taskforce XML 尺寸不正确");
        auto raw = Entry{root + xml, 0, u32(size)}.read();
        Config cfg;
        if (raw.empty() ||
            !cfg.parse(string_view(reinterpret_cast<const char *>(raw.data()), raw.size())))
            return ocha_index_only(h, "Taskforce XML 配置不完整");
        auto dat = lookup(h, ".dat", dir + cfg.folder + ".dat");
        if (dat.empty())
            return ocha_index_only(h, "Taskforce XML 指定的原始 DAT 不存在或重名");
        if (!arc.load(root + xml, root + dat) || !entryReady(arc))
            return ocha_index_only(h, arc.error.c_str());
        ocha_set(h, OCHA_FIELD_RUNTIME, "Taskforce ADV");
        if (!arc.config.title.empty())
            ocha_set(h, OCHA_FIELD_TITLE, arc.config.title.c_str());
        return OCHA_READY;
    }
    void persist() {
        if (!ocha::runtime::writeSaveFile(ocha_save_dir(env), "taskforce", &saved, sizeof(saved)))
            notice("存档写入失败");
    }
    void levels() {
        lock_guard<mutex> guard(mixer.lock);
        for (int i = 0; i < 3; ++i)
            mixer.volume[i] = saved.levels[i] * .01f;
    }
    void show(Panel next) {
        focus = historyPage = 0;
        hidden = false;
        panel = next;
        automatic = pace = 0;
        mixer.paused = paused || failed || vm.ended || next != Panel::None;
    }
    void present(bool restoring = false) {
        focus = 0;
        pace = 0;
        hidden = false;
        if (vm.stop == Stop::Text) {
            history.push_back((vm.speaker.empty() ? "" : vm.speaker + "\n") + vm.text);
            if (history.size() > 128)
                history.pop_front();
        } else if (vm.choiceCount() || vm.stop == Stop::Map)
            automatic = 0;
        if (!mixer.sync(vm, restoring)) {
            block("Taskforce 音频无法解码");
            return;
        }
        if (vm.stop == Stop::Save)
            show(Panel::Save);
        if (vm.stop == Stop::Load)
            show(Panel::Load);
    }
    void next(int index = -1) {
        if (failed || vm.ended)
            return;
        auto resets = vm.resets;
        bool ok = vm.advance(index);
        if (!ok && !vm.ended) {
            block(vm.error.empty() ? "Taskforce 选择或执行状态无效" : vm.error);
            return;
        }
        if (resets != vm.resets || vm.ended) {
            if (vm.ended)
                saved.globals.collect(vm.values);
            else
                saved.globals = vm.mark.origin;
            persist();
            history.clear();
            automatic = 0;
            if (vm.ended) {
                mixer.paused = true;
                notice("剧本已结束");
                return;
            }
        }
        present();
    }
    void restart() {
        vm = {};
        vm.begin(arc, saved.voices != 0);
        vm.mark.origin = saved.globals;
        if (!vm.mark.origin.apply(vm.values)) {
            block("Taskforce 全局存档格式不正确");
            return;
        }
        failed = false;
        movies.clear();
        history.clear();
        show(Panel::None);
        next();
        if (!failed && !vm.ended)
            mixer.sync(vm, true);
    }
    void load(const Bookmark &mark) {
        if (!mark.page) {
            notice("暂无存档");
            return;
        }
        Player restored;
        if (!restored.restore(arc, mark)) {
            notice("无法恢复 Taskforce 存档");
            return;
        }
        vm = std::move(restored);
        failed = false;
        saved.voices = vm.voices;
        history.clear();
        movies.clear();
        show(Panel::None);
        present(true);
        if (vm.stop == Stop::Save || vm.stop == Stop::Load) {
            show(Panel::None);
            next();
        }
    }
    void closePanel() {
        show(Panel::None);
        if (vm.stop == Stop::Save || vm.stop == Stop::Load)
            next();
    }
    void act(int action) {
        if (action == OCHA_ACT_QLOAD) {
            load(saved.quick);
            return;
        }
        if (action == OCHA_ACT_LOAD) {
            show(Panel::Load);
            return;
        }
        if (action == OCHA_ACT_MENU || action == OCHA_ACT_BACK || action == OCHA_ACT_CONFIG) {
            if (panel == Panel::None)
                show(Panel::Pause);
            else
                closePanel();
            return;
        }
        if (action == OCHA_ACT_LEFT || action == OCHA_ACT_RIGHT || action == OCHA_ACT_UP ||
            action == OCHA_ACT_DOWN) {
            int direction = action == OCHA_ACT_LEFT || action == OCHA_ACT_UP ? -1 : 1;
            if (panel == Panel::History)
                historyPage =
                    clamp(historyPage - direction, 0, max(0, (int(history.size()) - 1) / 5));
            else if (panel == Panel::None && vm.stop == Stop::Inventory &&
                     (action == OCHA_ACT_LEFT || action == OCHA_ACT_RIGHT))
                focus = clamp(focus + 7 * direction, 0, vm.choiceCount() - 1);
            else {
                int n = int(areas().size());
                if (n)
                    focus = (focus + n + direction) % n;
            }
            return;
        }
        if (action == OCHA_ACT_CONFIRM) {
            if (automatic || hidden) {
                automatic = 0;
                hidden = false;
                return;
            }
            auto list = areas();
            if (size_t(focus) < list.size())
                action = list[focus].action;
            else if (!failed && !vm.ended && vm.stop != Stop::Map) {
                next();
                return;
            }
        }
        if (action == Restart) {
            restart();
            return;
        }
        if (action == Continue) {
            closePanel();
            return;
        }
        if (action == Voices) {
            saved.voices ^= 1;
            vm.voices = saved.voices != 0;
            vm.mark.voices = saved.voices;
            if (!vm.voices) {
                vm.silence(1);
                vm.silence(2);
                mixer.sync(vm);
            }
            persist();
            return;
        }
        if (action >= MusicLevel && action <= EffectsLevel) {
            auto &v = saved.levels[action - MusicLevel];
            v = v >= 100 ? 0 : min(100u, v + 10);
            levels();
            persist();
            return;
        }
        if (action >= SaveSlot && action < SaveSlot + 4) {
            auto &slot = action == SaveSlot ? saved.quick : saved.manual[action - SaveSlot - 1];
            if (panel == Panel::Load)
                load(slot);
            else if (panel == Panel::Save && !failed && !vm.ended) {
                slot = vm.mark;
                persist();
                closePanel();
            }
            return;
        }
        if (failed || vm.ended)
            return;
        if (action == OCHA_ACT_QSAVE) {
            saved.quick = vm.mark;
            persist();
            notice("已快存");
        } else if (action == OCHA_ACT_SAVE)
            show(Panel::Save);
        else if (action == OCHA_ACT_LOG)
            show(Panel::History);
        else if (action == OCHA_ACT_HIDE_UI && vm.stop == Stop::Text)
            hidden = !hidden;
        else if (action == OCHA_ACT_AUTO || action == OCHA_ACT_SKIP) {
            if (!vm.choiceCount() && vm.stop != Stop::Map)
                automatic = automatic ? 0 : action == OCHA_ACT_AUTO ? 3. : .08;
        } else if (action >= Answer && action - Answer < vm.choiceCount())
            next(action - Answer);
    }
    int onStart(ocha_session h, ocha_event) {
        env = h;
        started = true;
        ocha::runtime::readerInputs(h);
        if (!init(arc))
            return OCHA_EVENT_ERROR;
        viewport();
        if (!ocha::runtime::loadSaveFile(ocha_save_dir(h), "taskforce", &saved, sizeof(saved)) ||
            saved.format != 1 || saved.fingerprint != arc.fingerprint || saved.voices > 1 ||
            saved.globals.count > saved.globals.items.size() ||
            *max_element(std::begin(saved.levels), std::end(saved.levels)) > 100)
            saved = {};
        saved.fingerprint = arc.fingerprint;
        mixer.start(h);
        levels();
        if (!output.attach(h, ocha_window(h), false))
            return OCHA_EVENT_ERROR;
        restart();
        return 0;
    }
    int onStop(ocha_session, ocha_event) {
        stop();
        return 0;
    }
    int onSurface(ocha_session h, ocha_event e) {
        if (!e->window)
            mixer.device.close();
        return output.attach(h, e->window, paused) ? 0 : OCHA_EVENT_ERROR;
    }
    int onPause(ocha_session, ocha_event) {
        paused = true;
        mixer.device.close();
        mixer.paused = true;
        return 0;
    }
    int onResume(ocha_session, ocha_event) {
        paused = false;
        mixer.paused = failed || vm.ended || panel != Panel::None;
        return 0;
    }
    int onFrame(ocha_session h, ocha_event e) {
        bool running = !paused && !failed && !vm.ended && panel == Panel::None;
        if (running) {
            auto dt = isfinite(e->dt) ? clamp(e->dt, 0.f, .1f) : 0.f;
            vm.time += dt * 1000.;
            if ((vm.stop == Stop::Delay || vm.stop == Stop::Interruptible) && vm.time >= vm.until)
                next();
            else if (automatic && !vm.choiceCount() && vm.stop == Stop::Text &&
                     (pace += dt) >= automatic)
                next();
        }
        bool timed = vm.stop == Stop::Delay || vm.stop == Stop::Interruptible ||
                     !vm.weather.empty() || vm.time < vm.transitionStart + vm.transitionTime ||
                     vm.time < vm.shakeStart + vm.shakeTime ||
                     vm.time < vm.fade.start + vm.fade.duration ||
                     vm.time < vm.flash.start + vm.flash.duration;
        for (const auto &[id, l] : vm.layers)
            timed |= l.active(vm.time) || l.voicePass >= 0;
        if (!mixer.device.update(mixer, output.attached && !paused))
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "无法打开或写入 Android 音频设备");
        ocha_request_frames(h, running && (timed || automatic));
        if (!render(mixer.speech.load()) && !failed)
            block("Taskforce 图层或动画解码失败");
        return 0;
    }
    int onInput(ocha_session, ocha_event e) {
        if (e->phase == OCHA_PHASE_UP)
            act(e->action);
        return 0;
    }
    int onBack(ocha_session, ocha_event) {
        act(OCHA_ACT_BACK);
        return 0;
    }
    int hit(ocha_event e) {
        if (!isfinite(e->x) || !isfinite(e->y) || e->x < 0 || e->x > 1280 || e->y < 0 || e->y > 720)
            return -1;
        mouseX = int(floor((e->x - offsetX) / scale));
        mouseY = int(floor((e->y - offsetY) / scale));
        if (mouseX < 0 || mouseY < 0 || mouseX >= width || mouseY >= height)
            return -1;
        if (vm.stop == Stop::Inventory && panel == Panel::None && mouseY >= .82 * height &&
            mouseY <= .94 * height && mouseX < .55 * width)
            return mouseX < .31 * width ? OCHA_ACT_LEFT : OCHA_ACT_RIGHT;
        auto list = areas();
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].contains(mouseX, mouseY)) {
                focus = int(i);
                return list[i].action;
            }
        return 0;
    }
    int onDown(ocha_session, ocha_event e) {
        hit(e);
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        int action = hit(e);
        if (action > 0)
            act(action);
        else if (!action && panel == Panel::None && !failed && !vm.ended) {
            if (vm.stop == Stop::Map)
                next(Player::pointCode | (mouseX << 14) | mouseY);
            else if (!vm.choiceCount())
                act(OCHA_ACT_CONFIRM);
        }
        return 0;
    }
};
} // namespace taskforce
