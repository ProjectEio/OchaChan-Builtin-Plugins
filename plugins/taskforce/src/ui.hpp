#pragma once
#include "compositor.hpp"
#include "runtime/inputs.hpp"
#include <deque>
namespace taskforce {
enum class Panel { None, Pause, Save, Load, History };
enum Action {
    Continue = 100,
    Voices,
    Restart,
    SaveSlot = 110,
    MusicLevel = 120,
    VoiceLevel,
    EffectsLevel,
    Answer = 150
};
struct Area {
    int action, x, y, w, h;
    string label, normal, over;
    bool contains(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
struct SaveData {
    u32 format = 1, fingerprint = 0, voices = 1, levels[3] = {45, 100, 68};
    Globals globals;
    Bookmark quick;
    array<Bookmark, 3> manual;
};
struct Interface : Compositor {
    Assets arc;
    Player vm;
    ocha_session env = nullptr;
    SaveData saved;
    deque<string> history;
    Panel panel = Panel::None;
    int focus = 0, historyPage = 0;
    bool hidden = false, failed = false;
    double automatic = 0, pace = 0;
    string reason;
    float scale = 1, offsetX = 0, offsetY = 0;
    void viewport() {
        scale = min(1280.f / width, 720.f / height);
        offsetX = .5f * (1280.f - width * scale);
        offsetY = .5f * (720.f - height * scale);
    }
    void label(const string &s, float x, float y, float size, float maxW, u32 color = 0xffffffff,
               bool center = false) const {
        if (!s.empty() && size > 0 && maxW > 0)
            ocha_draw_text(env, center, offsetX + x * scale, offsetY + y * scale, size * scale,
                           maxW * scale, color, s.c_str());
    }
    static string slotName(int slot, const Bookmark &mark) {
        string title = slot ? "存档 " + to_string(slot) : "快速存档";
        return title + (mark.page ? "    第 " + to_string(mark.page) + " 页" : "    空");
    }
    vector<Area> areas() const {
        vector<Area> list;
        int unit = max(14, height / 25), wide = width * 3 / 5;
        auto add = [&](int id, string word) {
            list.push_back({id,
                            (width - wide) / 2,
                            int(height * .13 + list.size() * unit * 1.66),
                            wide,
                            int(unit * 1.45),
                            std::move(word),
                            {},
                            {}});
        };
        if (panel == Panel::Pause) {
            if (!failed && !vm.ended)
                add(Continue, "继续");
            add(Voices, saved.voices ? "语音    开" : "语音    关");
            add(MusicLevel, "音乐    " + to_string(saved.levels[0]) + "%");
            add(VoiceLevel, "语音音量    " + to_string(saved.levels[1]) + "%");
            add(EffectsLevel, "音效    " + to_string(saved.levels[2]) + "%");
            if (!failed && !vm.ended)
                add(OCHA_ACT_SAVE, "保存");
            add(OCHA_ACT_LOAD, "读取");
            add(Restart, "从头开始");
            return list;
        }
        if (panel == Panel::Save || panel == Panel::Load) {
            add(SaveSlot, slotName(0, saved.quick));
            for (int i = 0; i < 3; ++i)
                add(SaveSlot + 1 + i, slotName(i + 1, saved.manual[i]));
            add(Continue, "返回");
            return list;
        }
        if (panel == Panel::History) {
            list.push_back({Continue, 0, height - unit * 2, width, unit * 2, "返回", {}, {}});
            return list;
        }
        if (failed || vm.ended) {
            list.push_back(
                {OCHA_ACT_MENU, width / 4, height * 2 / 3, width / 2, unit * 2, "菜单", {}, {}});
            return list;
        }
        if (hidden)
            return list;
        const auto &select = arc.config.select;
        if (vm.stop == Stop::Options) {
            int n = int(vm.options.size());
            int h = min(select.size + 18, max(12, (height - 12) / max(1, n)));
            int w = width * 4 / 5;
            if (!select.image.empty())
                w = min(width, arc.meta.at(select.image).w);
            int y = clamp((height - h * n) / 2 + select.y, 0, max(0, height - h * n));
            for (int i = 0; i < n; ++i)
                list.push_back({Answer + i,
                                (width - w) / 2 + select.x,
                                y + i * h,
                                w,
                                h,
                                vm.options[i],
                                select.image,
                                {}});
        } else if (vm.stop == Stop::Buttons) {
            for (const auto &button : vm.buttons)
                list.push_back({Answer + int(list.size()),
                                button.x,
                                button.y,
                                button.w,
                                button.h,
                                {},
                                button.normal,
                                button.over});
        } else if (vm.stop == Stop::Inventory) {
            int rowHeight = height / 11;
            for (size_t i = 0; i < vm.displayItems.size(); ++i) {
                const auto &row = vm.displayItems[i];
                string label =
                    row.id ? arc.catalog.at(row.id).name + "    ¥ " + to_string(row.price) : "返回";
                int y =
                    int(i) / 7 == focus / 7 ? height / 7 + int(i % 7) * rowHeight : -2 * rowHeight;
                list.push_back({Answer + int(i),
                                width / 16,
                                y,
                                width / 2,
                                rowHeight - 2,
                                std::move(label),
                                {},
                                {}});
            }
        } else if (vm.stop == Stop::Map) {
            int y = 8;
            for (const auto &icon : vm.icons) {
                auto pic = arc.meta.at(icon.image);
                list.push_back({Answer + int(list.size()),
                                width - pic.w - 12,
                                y,
                                pic.w,
                                pic.h,
                                {},
                                icon.image,
                                {}});
                y += pic.h + 6;
            }
        } else if (vm.stop == Stop::Schedule) {
            if (vm.week.size() < vm.workDays) {
                int columns = min(5, int(vm.activities.size()));
                for (size_t i = 0; i < vm.activities.size(); ++i) {
                    string key = vm.activities[i].icon;
                    auto &pic = arc.meta.at(key);
                    int x = width / 2 - columns * 42 + int(i % columns) * 84;
                    int y = height / 2 - 32 + int(i / columns) * 51;
                    list.push_back({Answer + int(i), x, y, pic.w, pic.h, {}, key, {}});
                }
            } else {
                for (int i = 0; i < 2; ++i) {
                    string stem = "system/schedule/schedule_button_" + string(i ? "clear" : "ok");
                    auto &pic = arc.meta.at(stem + ".png");
                    list.push_back({Answer + i,
                                    width / 2 + (i ? 14 : -pic.w - 14),
                                    height / 2 + 45,
                                    pic.w,
                                    pic.h,
                                    {},
                                    stem + ".png",
                                    stem + "_over.png"});
                }
            }
        }
        return list;
    }
    void buttons(const vector<Area> &areas, bool pixels) {
        vector<OchaControl> controls;
        int index = 0;
        for (auto &b : areas) {
            bool selected = index++ == focus;
            if (b.y + b.h <= 0)
                continue;
            if (pixels) {
                if (!b.normal.empty()) {
                    auto img = picture(selected && !b.over.empty() ? b.over : b.normal);
                    if (img)
                        blit(img, b.x, b.y, double(b.w) / img->w, double(b.h) / img->h);
                    if (selected && b.over.empty())
                        rect(b.x, b.y, b.w, b.h, 0xfff4c3, 78);
                } else
                    rect(b.x, b.y, b.w, b.h - 2, selected ? 0x926333 : 0x452c27, 242);
                if (selected && (b.over == b.normal || b.over.empty()))
                    rect(b.x, b.y, 3, b.h, 0xacebff);
            }
            if (!b.label.empty()) {
                bool option = panel == Panel::None && vm.stop == Stop::Options;
                auto &style = arc.config.select;
                float size = min(float(option ? style.size : max(12, height / 29)), b.h * .73f);
                float y = b.y + (b.h - size) / 2 + (option ? style.offsetY : 0);
                float x = b.x + (option ? style.offsetX : 6);
                if (option)
                    label(b.label, x + 1, y + 1, size, b.w - 12, style.shadow, true);
                label(b.label, x, y, size, b.w - 12, option ? style.color : 0xffffffff, true);
                controls.push_back(ocha_button(b.action, b.label.c_str()));
            }
        }
        if (panel == Panel::None && !failed && !vm.ended) {
            controls.push_back(ocha_button(OCHA_ACT_MENU, "菜单"));
            controls.push_back(ocha_button(OCHA_ACT_QSAVE, "快存"));
            controls.push_back(ocha_button(OCHA_ACT_QLOAD, "快读"));
            controls.push_back(ocha_button(OCHA_ACT_LOG, "回看"));
            controls.push_back(ocha_button(OCHA_ACT_AUTO, automatic ? "停止自动" : "自动"));
        }
        ocha_ui(env, controls.data(), unsigned(controls.size()));
    }
    void dialogue(bool pixels) {
        auto &style = arc.config;
        if (pixels) {
            draw(vm.window, vm.boxX, vm.boxY, style.box.alpha);
            if (!style.prompt.empty()) {
                auto p = arc.meta.at(style.prompt);
                draw(style.prompt, width - p.w - 32, height - p.h - 20);
            }
        }
        auto run = [&](const string &line, const Config::Style &s) {
            int x = vm.boxX + s.x, y = vm.boxY + s.y;
            int extent = s.width ? s.width : width - x - 18;
            if (!line.empty()) {
                label(line, x + 1, y + 1, s.size, extent, s.shadow);
                label(line, x, y, s.size, extent, s.color);
            }
        };
        run(vm.speaker, style.name);
        run(vm.text, style.text);
    }
    void status(bool pixels) {
        auto value = [&](const string &key) {
            auto it = vm.values.find(key);
            return it == vm.values.end() ? 0 : int(it->second);
        };
        if (vm.showDate || vm.showCalendar) {
            string day = to_string(value("_year")) + " / " + to_string(value("_month")) + " / " +
                         to_string(value("_day"));
            if (pixels)
                rect(10, 12, 200, 32, 0x351d18, 175);
            label(day, 18, 15, 20, 190);
        }
        if (vm.showMoney || vm.showSmall) {
            if (pixels)
                rect(width - 209, 12, 198, 32, 0x351d18, 175);
            label("¥ " + to_string(value("_money")), width - 198, 15, 20, 180);
        }
        for (auto &[id, bar] : vm.meters) {
            if (!bar.show)
                continue;
            int v = bar.watch.empty() ? bar.value : value(bar.watch);
            double ratio = clamp(double(v) / bar.maximum, 0., 1.);
            int extent = min(186, width - bar.x - 12);
            if (pixels) {
                draw(bar.file, bar.x, bar.y);
                rect(bar.x + 6, bar.y + 24, int(extent * ratio), 6, 0x96df7b, 221);
            }
            label(to_string(v) + " / " + to_string(bar.maximum), bar.x + 80, bar.y + 3, 14, 110);
        }
    }
    bool render(float speech) {
        bool pixels = output.attached;
        volume = speech;
        if (pixels && !compose(vm))
            return false;
        if (!hidden && panel == Panel::None && !failed && !vm.ended) {
            if (vm.stop == Stop::Inventory) {
                if (pixels)
                    draw(vm.itemScreen, 0, 0);
                if (size_t(focus) < vm.displayItems.size()) {
                    auto id = vm.displayItems[focus].id;
                    if (id) {
                        string description = arc.catalog.at(id).description;
                        for (size_t i = 0; (i = description.find("<br>", i)) != string::npos;)
                            description.replace(i, 4, "\n");
                        if (pixels)
                            rect(width * 3 / 5, height / 4, width * 3 / 8, height / 3, 0x352619,
                                 210);
                        label(description, width * .61f, height * .28f, height * .028f,
                              width * .34f);
                    }
                }
                label("◀     " + to_string(focus / 7 + 1) + " / " +
                          to_string((vm.choiceCount() + 6) / 7) + "     ▶",
                      width * .1f, height * .84f, height * .04f, width * .42f, 0xffffffff, true);
            }
            status(pixels);
            if (vm.stop == Stop::Text)
                dialogue(pixels);
            if (!vm.link.empty())
                label(vm.link, 20, height * .45f, 20, width - 40, 0xffffffff, true);
            if (pixels && vm.stop == Stop::Schedule) {
                draw("system/schedule/schedule_input.png", width / 2 - 223, height / 2 - 120);
                for (size_t i = 0; i < vm.week.size(); ++i)
                    draw(vm.activities[vm.week[i]].icon, width / 2 - 210 + int(i) * 84,
                         height / 2 - 90);
            }
            if (pixels && vm.stop == Stop::Map && !vm.cursor.empty())
                draw(vm.cursor, mouseX - vm.hotX, mouseY - vm.hotY);
        }
        if (failed || vm.ended || panel != Panel::None) {
            if (pixels)
                rect(0, 0, width, height, 0x281911, 205);
            if (panel == Panel::None)
                label(failed ? reason : "剧本已结束", 30, height * .37f, 21, width - 60, 0xffffffff,
                      true);
            if (panel == Panel::History) {
                int n = int(history.size()), top = max(0, n - historyPage * 5 - 5);
                for (int i = top; i < min(n, top + 5); ++i)
                    label(history[i], width * .07f, height * (.06f + (i - top) * .16f), 16,
                          width * .86f);
            }
        }
        buttons(areas(), pixels);
        if (pixels)
            output.present(0, false);
        return !pixels || good;
    }
};
} // namespace taskforce
