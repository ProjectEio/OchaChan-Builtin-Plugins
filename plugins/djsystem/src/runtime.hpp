#pragma once
#include "sound.hpp"
#include "ui.hpp"
namespace djsystem {
struct Runtime : Interface {
    Mixer mixer;
    bool paused = false, automatic = false;
    ~Runtime() { stop(); }
    void stop() {
        mixer.stop();
        clear();
        game = {};
        vm = {};
        saved = {};
        panel = Panel::None;
        hidden = paused = automatic = false;
        focus = historyPage = 0;
        error.clear();
        env = nullptr;
    }
    int onParse(ocha_session h) {
        stop();
        string rel = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(rel.c_str()))
            return OCHA_API_ERROR;
        string dir = rel.substr(0, rel.rfind('/') + 1);
        string base = string(ocha_data_dir(h)) + "/";
        set<string> dat{rel};
        auto files = ocha_list_files(h, ".dat");
        char other[1025];
        while (ocha_next_path(&files, other, sizeof(other)) > 0) {
            string path = other;
            if (path == rel || !ocha_valid_path(other) ||
                path.substr(0, path.rfind('/') + 1) != dir)
                continue;
            char head[12];
            if (ocha::runtime::readFileAt((base + path).c_str(), 0, head, 12) == 12 &&
                !memcmp(head, "FILECMB-DATA", 12))
                dat.insert(path);
        }
        if (dat.size() > 512)
            return ocha_index_only(h, "FILECMB 数据包过多");
        for (auto &name : dat)
            if (!game.mount(base + name))
                return ocha_index_only(h, game.error.c_str());
        if (!game.load() || !verify(game))
            return ocha_index_only(h, game.error.c_str());
        ocha_set(h, OCHA_FIELD_RUNTIME, "DJSYSTEM DJCODE");
        return OCHA_READY;
    }
    void notify(const string &message) { ocha_notify(env, OCHA_NOTICE_MESSAGE, message.c_str()); }
    void syncPause() { mixer.paused = paused || panel != Panel::None || !active(); }
    void block(string why) {
        error = std::move(why);
        panel = Panel::None;
        automatic = hidden = false;
        syncPause();
        notify(error);
    }
    void persist() {
        if (!ocha::runtime::writeSaveFile(ocha_save_dir(env), "djsystem", &saved, sizeof(saved)))
            notify("无法写入 DJSYSTEM 存档");
    }
    void levels() {
        bool muted;
        {
            lock_guard<mutex> guard(mixer.lock);
            muted=all_of(mixer.volume.begin(),mixer.volume.end(),[](float v){return v==0;});
            for (int i = 0; i < 3; ++i)
                mixer.volume[i] = saved.levels[i] * .01f;
        }
        if(!saved.levels[0] && !saved.levels[1] && !saved.levels[2])
            mixer.device.close();
        else if(muted && active() && !mixer.sync(vm,true))
            block("DJSYSTEM 音频解码失败");
    }
    void show(Panel state) {
        focus = historyPage = 0;
        hidden = automatic = false;
        panel = state;
        syncPause();
    }
    void resume() {
        show(vm.stop == Stop::Begin && game.images.contains("titlebg.bmp") ? Panel::Title
                                                                           : Panel::None);
    }
    void advance(int selection = -1, bool reset = false) {
        focus = 0;
        hidden = false;
        if (!vm.next(selection)) {
            block(vm.error);
            return;
        }
        if (vm.stop == Stop::Choice)
            automatic = false;
        if (vm.stop == Stop::End) {
            for (int flag : vm.unlocks)
                saved.gallery[flag / 8] |= u8(1u << (flag % 8));
            persist();
            automatic = false;
            notify("剧本已结束");
        }
        if (!mixer.sync(vm, reset))
            block("DJSYSTEM 音频解码失败");
        syncPause();
    }
    void restart() {
        mixer.paused = true;
        vm = {};
        vm.begin(game);
        error.clear();
        show(Panel::None);
        advance(-1, true);
    }
    void load(const Mark &mark) {
        if (!mark.pc) {
            notify("暂无存档");
            return;
        }
        Player restored;
        if (!restored.restore(game, mark) || !mixer.sync(restored, true)) {
            notify("DJSYSTEM 存档无效");
            return;
        }
        vm = std::move(restored);
        error.clear();
        show(Panel::None);
    }
    void save(int slot) {
        if (!stable()) {
            notify("请在对话或选项处保存");
            return;
        }
        saved.slots[slot] = vm.save();
        for (int flag : vm.unlocks)
            saved.gallery[flag / 8] |= u8(1u << (flag % 8));
        persist();
    }
    void act(int action) {
        if (paused)
            return;
        if (action == OCHA_ACT_CONFIRM) {
            if (hidden || automatic) {
                hidden = automatic = false;
                return;
            }
            auto list = buttons();
            if (size_t(focus) < list.size())
                action = list[focus].action;
            else if (active() && panel == Panel::None) {
                if (vm.stop == Stop::Text || (vm.stop == Stop::Delay && vm.skippable))
                    advance();
                return;
            }
        }
        if (action == OCHA_ACT_QLOAD) {
            load(saved.slots[0]);
            return;
        }
        if (action == OCHA_ACT_QSAVE) {
            save(0);
            return;
        }
        if (action == OCHA_ACT_LOAD) {
            show(Panel::Load);
            return;
        }
        if (action == OCHA_ACT_SAVE && stable()) {
            show(Panel::Save);
            return;
        }
        if (action == OCHA_ACT_LOG && active()) {
            show(Panel::History);
            return;
        }
        if (action == OCHA_ACT_BACK || action == OCHA_ACT_CONFIG || action == OCHA_ACT_MENU) {
            if (hidden) {
                hidden = false;
                return;
            }
            if (panel == Panel::None || panel == Panel::Title)
                show(Panel::Menu);
            else
                resume();
            return;
        }
        if (action == Resume) {
            resume();
            return;
        }
        if (action == Restart) {
            restart();
            return;
        }
        if (action >= MusicLevel && action <= EffectsLevel && panel==Panel::Menu) {
            auto &level = saved.levels[action - MusicLevel];
            level = level >= 100 ? 0 : min(100u, level + 10);
            levels();
            persist();
            return;
        }
        if (action >= SaveAt && action < SaveAt + 4) {
            if (panel == Panel::Save) {
                save(action - SaveAt);
                resume();
            } else if (panel == Panel::Load)
                load(saved.slots[action - SaveAt]);
            return;
        }
        if (action >= Choose && panel == Panel::None && vm.stop == Stop::Choice &&
            size_t(action-Choose)<vm.current().options.size()) {
            advance(action - Choose);
            return;
        }
        if (action == OCHA_ACT_UP || action == OCHA_ACT_DOWN || action == OCHA_ACT_LEFT ||
            action == OCHA_ACT_RIGHT) {
            int sign = action == OCHA_ACT_UP || action == OCHA_ACT_LEFT ? -1 : 1;
            if (panel == Panel::History)
                historyPage =
                    clamp(historyPage - sign, 0, max(0, (int(vm.history.size()) - 1) / 5));
            else {
                int count = int(buttons().size());
                if (count)
                    focus = (focus + sign + count) % count;
            }
            return;
        }
        if (panel != Panel::None || !active())
            return;
        if (action == OCHA_ACT_HIDE_UI) {
            hidden = !hidden;
            automatic = false;
        }
        if (action == OCHA_ACT_AUTO && vm.stop == Stop::Text)
            automatic = !automatic;
        if (action == OCHA_ACT_SKIP &&
            (vm.stop == Stop::Text || (vm.stop == Stop::Delay && vm.skippable)))
            advance();
    }

    int onStart(ocha_session h, ocha_event) {
        env = h;
        ocha::runtime::readerInputs(h);
        if (!setup(game) || !output.attach(env, ocha_window(h), false))
            return OCHA_EVENT_ERROR;
        if (!ocha::runtime::loadSaveFile(ocha_save_dir(h), "djsystem", &saved, sizeof(saved)) ||
            saved.version != 1 || saved.fingerprint != game.fingerprint ||
            *max_element(begin(saved.levels), end(saved.levels)) > 100)
            saved = {};
        saved.fingerprint = game.fingerprint;
        levels();
        vm.begin(game);
        if (game.images.contains("titlebg.bmp"))
            show(Panel::Title);
        else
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
        syncPause();
        return 0;
    }
    int onResume(ocha_session, ocha_event) {
        paused = false;
        syncPause();
        return 0;
    }
    int onFrame(ocha_session h, ocha_event e) {
        if (!paused && active() && panel == Panel::None) {
            if (mixer.failed)
                block("DJSYSTEM 音频播放失败");
            else {
                auto dt = isfinite(e->dt) ? clamp(e->dt, 0.f, .1f) : 0.f;
                vm.time += 1000. * dt;
                if (vm.stop == Stop::Delay && vm.time >= vm.until)
                    advance();
                else if (automatic && vm.stop == Stop::Text) {
                    double delay = 2200;
                    auto it = vm.sounds.find(Player::Voice);
                    if (it != vm.sounds.end())
                        delay = max(delay, game.audio.at(it->second.name).duration() + 300);
                    if (vm.time - vm.start >= delay)
                        advance();
                }
            }
        }
        if (!mixer.device.update(mixer, output.attached && !paused))
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "无法打开或写入 Android 音频设备");
        ocha_request_frames(h, !paused && active() && panel == Panel::None &&
                                   (vm.stop == Stop::Delay || automatic));
        if(panel!=Panel::None && panel!=Panel::Title)ocha_notify(env,OCHA_NOTICE_MODAL,"1");
        if (!render() && error.empty())
            block("DJSYSTEM 无法绘制图层");
        return 0;
    }
    int onInput(ocha_session, ocha_event e) {
        if (e->phase == OCHA_PHASE_UP)
            act(e->action);
        return 0;
    }
    int onConfig(ocha_session,ocha_event e){
        if(output.gpu.handleFillConfig(e->action,e->value)){
            if(output.attached)render();
            return 0;
        }
        if(!paused && panel==Panel::Menu && e->action>=MusicLevel &&
           e->action<=EffectsLevel && u32(e->value)<=100){
            saved.levels[e->action-MusicLevel]=unsigned(e->value);
            levels();
            persist();
        }
        return 0;
    }
    int onBack(ocha_session, ocha_event) {
        act(OCHA_ACT_BACK);
        return 0;
    }
    int hit(ocha_event e) {
        if (!isfinite(e->x) || !isfinite(e->y) || e->x < dx || e->x >= 1280 - dx || e->y < dy ||
            e->y >= 720 - dy)
            return -1;
        int x = int((e->x - dx) / scale), y = int((e->y - dy) / scale);
        auto list = buttons();
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].has(x, y)) {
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
        int a = hit(e);
        if (a > 0)
            act(a);
        else if (a == 0 && panel == Panel::None && active() && (hidden || vm.stop != Stop::Choice))
            act(OCHA_ACT_CONFIRM);
        return 0;
    }
};
} // namespace djsystem
