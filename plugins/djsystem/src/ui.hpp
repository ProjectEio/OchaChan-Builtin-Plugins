#pragma once
#include "screen.hpp"
#include "runtime/inputs.hpp"
namespace djsystem {
enum class Panel { None, Title, Menu, Save, Load, History };
enum Action {
    Resume = 120,
    Restart,
    Read,
    MusicLevel,
    VoiceLevel,
    EffectsLevel,
    SaveAt = 150,
    Choose = 200
};
struct State {
    u32 version = 1, fingerprint = 0;
    unsigned levels[3] = {45, 100, 70};
    Mark slots[4]{};
    array<u8, 8192> gallery{};
};
struct Area {
    int action, x, y, w, h;
    string text;
    bool has(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
struct Interface : Screen {
    Program game;
    Player vm;
    State saved;
    ocha_session env = nullptr;
    Panel panel = Panel::None;
    int focus = 0, historyPage = 0;
    bool hidden = false;
    string error;
    bool active() const { return error.empty() && vm.stop != Stop::End && vm.stop != Stop::Begin; }
    bool stable() const { return active() && (vm.stop == Stop::Text || vm.stop == Stop::Choice); }
    vector<Area> buttons() const {
        vector<Area> list;
        auto add = [&](int action, string title) {
            list.push_back({action, 0, 0, 0, 0, std::move(title)});
        };
        switch (panel) {
        case Panel::Title:
            add(Restart, "开始");
            add(OCHA_ACT_LOAD, "读取");
            add(OCHA_ACT_MENU, "设置");
            break;
        case Panel::Menu:
            if (active())
                add(Resume, "继续");
            if (stable())
                add(OCHA_ACT_SAVE, "保存");
            add(OCHA_ACT_LOAD, "读取");
            if (active())
                add(OCHA_ACT_LOG, "回看");
            add(MusicLevel, "音乐   " + to_string(saved.levels[0]) + "%");
            add(VoiceLevel, "语音   " + to_string(saved.levels[1]) + "%");
            add(EffectsLevel, "音效   " + to_string(saved.levels[2]) + "%");
            add(Restart, "从头开始");
            if (!active())
                add(Resume, "返回");
            break;
        case Panel::Save:
        case Panel::Load:
            for (int i = 0; i < 4; ++i) {
                auto &slot = saved.slots[i];
                add(SaveAt + i, (i ? "存档 " + to_string(i) : string("快速存档")) +
                                    (slot.pc ? "    #" + to_string(slot.pc) : "    空"));
            }
            add(Resume, "返回");
            break;
        case Panel::History:
            return {{Resume, width / 4, height * 9 / 10, width / 2, height / 15, "返回"}};
        case Panel::None:
            if (!active())
                add(OCHA_ACT_MENU, "菜单");
            else if (!hidden && vm.stop == Stop::Choice) {
                int index = 0;
                for (auto &text : vm.current().options)
                    add(Choose + index++, text);
            }
            break;
        }
        int w = panel == Panel::None && active() ? min(516, width * 8 / 10) : width * 9 / 20;
        int step = min(height / 9, height * 4 / max(5, int(list.size() + 1) * 5));
        int top = panel == Panel::None && !active() ? height * 2 / 3
                                                    : (height - int(list.size()) * step) / 2;
        if (panel == Panel::Title)
            top = height - int(list.size() + 1) * step;
        for (auto &b : list) {
            b.x = (width - w) / 2;
            b.w = w;
            b.y = top;
            b.h = step * 9 / 10;
            top += step;
        }
        return list;
    }
    bool dialogue(bool pixels) {
        int alpha = int(vm.fromWindow + (vm.window - vm.fromWindow) * vm.fraction());
        if (vm.stop == Stop::Text && alpha == 0)
            alpha = 255;
        if (!alpha)
            return true;
        int w = width * 9 / 10, h = height / 4, x = (width - w) / 2, y = height - h - height / 24;
        bool skin = game.images.contains("messagewindow.dds") && width >= 540 && height >= 300;
        if (skin) {
            w = 540;
            h = 116;
            x = (width - w) / 2;
            y = height - h - height / 24;
        }
        if (pixels) {
            box(x, y, w, h, 0x26170f, alpha * 4 / 5);
            if (skin) {
                auto frame = get(game, "messagewindow.dds");
                if (!frame)
                    return false;
                blit(*frame, x, y, alpha, false, 0, 0, 0, 0, w, h);
            }
        }
        auto rgb = [&](u32 value) { return value | (u32(alpha) << 24); };
        int size = max(1, min(height / 30, w / 25));
        if (!vm.speaker.empty())
            label(env, vm.speaker, x + size, y + size / 3, size, w - size * 2, rgb(0xbce9ff));
        label(env, vm.text, x + size, y + size * 5 / 3, size, w - size * 2, rgb(0xffffff));
        return true;
    }
    void publish(const vector<Area> &visible)const{
        array<OchaControl,OCHA_MAX_CONTROLS> controls{};
        unsigned count=0;
        auto button=[&](int id,const char *text){
            if(count<controls.size())controls[count++]=ocha_button(id,text);
        };
        for(const auto &b:visible){
            if(count>=controls.size())break;
            if(b.action>=MusicLevel && b.action<=EffectsLevel) {
                static constexpr const char *caption[]={"音乐","语音","音效"};
                int i=b.action-MusicLevel;
                controls[count++]=ocha_slider(b.action,caption[i],int(saved.levels[i]),0,100,1);
            } else button(b.action,b.text.c_str());
        }
        if(panel==Panel::None && active() && !hidden){
            if(stable()){
                button(OCHA_ACT_QSAVE,"快存");
                button(OCHA_ACT_SAVE,"保存");
                button(OCHA_ACT_LOG,"回看");
            }
            if(vm.stop==Stop::Text){
                button(OCHA_ACT_AUTO,"自动");
                button(OCHA_ACT_HIDE_UI,"隐藏界面");
            }
            button(OCHA_ACT_MENU,"菜单");
        }
        if(panel==Panel::History){
            button(OCHA_ACT_LEFT,"上一页");
            button(OCHA_ACT_RIGHT,"下一页");
        }
        if(count<controls.size())controls[count++]=output.gpu.fillModeControl();
        ocha_ui(env,controls.data(),count);
    }
    bool render() {
        bool pixels = output.attached;
        if (!stage(vm, env, pixels))
            return false;
        if (vm.stop == Stop::Begin && pixels && game.images.contains("titlebg.bmp")) {
            auto title = get(game, "titlebg.bmp");
            if (!title)
                return false;
            blit(*title, (width - int(title->w)) / 2, (height - int(title->h)) / 2, 255);
        }
        if (panel == Panel::None && active() && !hidden) {
            if (!dialogue(pixels))
                return false;
        } else if (panel != Panel::Title && (panel != Panel::None || !active())) {
            if (pixels)
                box(0, 0, width, height, 0x271a0e, 209);
            if (panel == Panel::None)
                label(env, error.empty() ? "剧本已结束" : error, width / 10, height * 2 / 5,
                      height / 28, width * 8 / 10, 0xffffffff, true);
            if (panel == Panel::History) {
                int n = int(vm.history.size());
                int end = max(0, n - 5 * historyPage), top = max(0, end - 5);
                for (int i = top; i < end; ++i)
                    label(env, vm.history[i], width / 15, height / 24 + (i - top) * height / 6,
                          height / 36, width * 13 / 15);
            }
        }
        int index = 0;
        auto visible=buttons();
        publish(visible);
        for (auto &b : visible) {
            bool on = focus == index++;
            if (pixels) {
                box(b.x, b.y, b.w, b.h, on ? 0x875629 : 0x482d20, 222);
                if (b.action >= Choose && game.images.contains("selectwindow.dds") && b.w == 516) {
                    auto pic = get(game, "selectwindow.dds");
                    if (!pic)
                        return false;
                    blit(*pic, b.x, b.y + (b.h - 68) / 2, 255, false, 0, 0, 0, on ? 68 : 0, 516,
                         68);
                }
            }
            int size = max(1, min(b.h / 2, height / 30));
            label(env, b.text, b.x, b.y + (b.h - size) / 2, size, b.w, on ? 0xffbcedff : 0xffffffff,
                  true);
        }
        if (pixels)
            output.present(0, false);
        return true;
    }
};
} // namespace djsystem
