#pragma once
#include "stage.hpp"
#include "inputs.hpp"
#include "sound.hpp"
#include <deque>
#include <type_traits>

namespace ocha::playback {
namespace {
enum class Panel { None, Load, Save, Settings, History };
enum Command {
    NewGame = 100,
    Resume,
    ToTitle,
    Close,
    Slot = 110,
    Volume = 120,
    Speed = 124,
    Option = 150
};
template <class Mark, size_t Slots = 3> struct ReaderSaves {
    u32 format = 2, fingerprint = 0;
    Mark latest{}, quick{}, slots[Slots]{};
    u32 volume[3] = {2, 5, 3}, speed = 2;
};
using Saves = ReaderSaves<Bookmark>;
struct Button {
    int command;
    string label;
    float x, y, w, h;
    bool active = false;
    bool hit(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};

template <class VM, class Store = Resources, class Extension = void,
          class SaveData = Saves, class Mixer = Sound, class Renderer = Stage> struct Reader {
    using Mark = decltype(SaveData::latest);
    const char *saveName;
    explicit Reader(const char *slot) : saveName(slot) {}
    ~Reader() { stop(); }
    Store arc;
    string entry, title, cover, theme;
    decltype(VM::scene) previous;
    float fade = 1;
    double elapsed = 0, previousTime = 0;
    VM player;
    Renderer stage;
    Mixer sound;
    SaveData saves;
    Panel panel = Panel::None;
    bool atTitle = true, hidden = false, inBackground = false;
    int automatic = 0, focus = 0, pressed = 0, historyOffset = 0;
    deque<string> history;
    ocha_session host = nullptr;
    static constexpr u32 white = 0xfffaf9ff, accent = 0xffd9c8ff;

    bool reading() const { return !atTitle && panel == Panel::None; }
    bool canAdvance() const { return reading() && player.choices.empty(); }

    void tell(OchaNotice notice, const char *value) { ocha_notify(host, notice, value); }
    void message(const char *value) { tell(OCHA_NOTICE_MESSAGE, value); }
    bool persist() {
        if constexpr (requires { saves.write(ocha_save_dir(host), saveName); }) {
            if (saves.write(ocha_save_dir(host), saveName)) return true;
        } else {
            static_assert(std::is_trivially_copyable_v<SaveData>);
            if (runtime::writeSaveFile(ocha_save_dir(host), saveName, &saves, sizeof(saves)))
                return true;
        }
        message("存档写入失败");
        return false;
    }
    void stop() {
        if (host) {
            sound.stop(host);
            stage.clear();
            host = nullptr;
        }
        player = {};
        arc = {};
        history.clear();
    }
    bool beginParse(ocha_session env, string &source) {
        stop();
        source = ocha_get(env, OCHA_FIELD_ENTRY);
        return ocha_valid_path(source.c_str());
    }
    int ready(ocha_session env, const char *runtimeName) {
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, runtimeName);
        return OCHA_READY;
    }
    void volumes() {
        lock_guard<mutex> guard(sound.lock);
        for (int i = 0; i < 3; ++i)
            sound.volume[i] = saves.volume[i] / 5.f;
    }
    void show(Panel p) {
        previous = {};
        stage.captured = false;
        fade = 1;
        panel = p;
        focus = pressed = historyOffset = automatic = 0;
        hidden = false;
    }
    void titleScreen() {
        atTitle = true;
        show(Panel::None);
        sound.play(arc, 0, theme);
        sound.play(arc, 1, {});
        for (int bus = 2; bus < int(size(sound.tracks)); ++bus) sound.play(arc, bus, {});
    }
    int onStart(ocha_session h, ocha_event) {
        host = h;
        inBackground = false;
        if constexpr (requires { Extension::readerInputs(h); })
            Extension::readerInputs(h);
        else
            runtime::readerInputs(h);
        saves = {};
        if constexpr (requires { saves.read(ocha_save_dir(h), saveName, arc.fingerprint); }) {
            saves.read(ocha_save_dir(h), saveName, arc.fingerprint);
        } else {
            static_assert(std::is_trivially_copyable_v<SaveData>);
            if (!runtime::loadSaveFile(ocha_save_dir(h), saveName, &saves, sizeof(saves)) ||
                saves.format != 2 || saves.fingerprint != arc.fingerprint || saves.speed > 4 ||
                saves.volume[0] > 5 || saves.volume[1] > 5 || saves.volume[2] > 5)
                saves = {};
        }
        saves.fingerprint = arc.fingerprint;
        if (arc.fontSize)
            ocha_set_font(h, arc.font.c_str(), 0, arc.fontSize);
        stage.setup(arc);
        sound.start(h);
        volumes();
        titleScreen();
        if (ocha_window(h) && !stage.attachWindow(ocha_window(h), ocha_view_width(h), ocha_view_height(h))) {
            stop();
            return -1;
        }
        return 0;
    }
    void present() {
        focus = 0;
        if (!player.choices.empty())
            automatic = 0;
        bool transient = false;
        if constexpr (requires(const Extension *ext) { ext->transientPage(); })
            transient = static_cast<const Extension *>(this)->transientPage();
        bool record = !transient && !player.text.empty();
        if constexpr (requires(Extension *ext) { ext->keepHistory(); })
            record = static_cast<Extension *>(this)->keepHistory() && record;
        if (record) {
            history.push_back(player.text);
            if (history.size() > 80)
                history.pop_front();
        }
        if constexpr (requires(Extension *ext) { ext->playPageAudio(); }) {
            static_cast<Extension *>(this)->playPageAudio();
        } else {
            sound.play(arc, 0, player.scene.music);
            if constexpr (requires(Extension *ext) { ext->deferVoice(); }) {
                if (static_cast<Extension *>(this)->deferVoice())
                    sound.play(arc, 1, {});
                else
                    sound.play(arc, 1, player.scene.voice);
            } else
                sound.play(arc, 1, player.scene.voice);
            if (player.scene.stopEffect || !player.scene.effect.empty())
                sound.play(arc, 2, player.scene.effect);
        }
        if (transient) return;
        if constexpr (requires(Extension *ext) { ext->prepareBookmark(); })
            if (!static_cast<Extension *>(this)->prepareBookmark()) return;
        saves.latest = player.mark;
        if constexpr (requires(Extension *ext) { ext->onPage(); })
            static_cast<Extension *>(this)->onPage();
        persist();
    }
    void open(const Mark &bookmark, bool fresh = false) {
        if (!bookmark.page) {
            message("暂无存档");
            return;
        }
        VM next;
        if (!next.restore(arc, entry, bookmark)) {
            message("无法读取该存档");
            return;
        }
        player = std::move(next);
        history.clear();
        atTitle = false;
        show(Panel::None);
        elapsed = previousTime = 0;
        // There is no outgoing composition on the first page. Keep character
        // animation but never blend the first background with an empty stage.
        if (fresh) {
            player.scene.fadeMs = 0;
            if (player.scene.duration()) fade = 0;
        }
        present();
    }
    void next(int choice = -1) {
        previous = player.scene;
        previousTime = elapsed;
        elapsed = 0;
        stage.captured = false;
        if (player.step(choice)) {
            fade = automatic != 2 && player.scene.duration() ? 0.f : 1.f;
            present();
            return;
        }
        if constexpr (requires(Extension *ext) { ext->onPage(); })
            static_cast<Extension *>(this)->onPage();
        message(player.ended ? "剧本已结束" : "遇到暂不支持的剧本指令");
        titleScreen();
    }

    vector<Button> buttons() const {
        vector<Button> b;
        if (panel != Panel::None) {
            if (panel == Panel::Save || panel == Panel::Load) {
                auto slot = [&](int i, const string &label, const Mark &m) {
                    b.push_back(
                        {Slot + i,
                         label + (m.page ? "    第 " + to_string(m.page) + " 页" : "    空"), 372,
                         174.f + 73 * i, 536, 59});
                };
                slot(0, "快速存档", saves.quick);
                for (int i = 0; i < 3; ++i)
                    slot(i + 1, "存档 " + to_string(i + 1), saves.slots[i]);
                if (panel == Panel::Load)
                    slot(4, "自动存档", saves.latest);
            }
            if (panel == Panel::Settings) {
                static constexpr const char *name[] = {"音乐", "语音", "音效"};
                for (int i = 0; i < 3; ++i)
                    b.push_back({Volume + i,
                                 string(name[i]) + "    " + to_string(saves.volume[i] * 20) + "%",
                                 372, 166.f + 70 * i, 536, 56});
                b.push_back({Speed, "自动间隔    " + to_string(5 - saves.speed) + " 秒", 372, 376,
                             536, 56});
                if (!atTitle)
                    b.push_back({ToTitle, "返回标题", 372, 446, 536, 56});
            }
            if (panel == Panel::History) {
                if (historyOffset + 4 < int(history.size()))
                    b.push_back({OCHA_ACT_LEFT, "更早", 250, 552, 212, 56});
                if (historyOffset)
                    b.push_back({OCHA_ACT_RIGHT, "更新", 818, 552, 212, 56});
            }
            b.push_back({Close, "返回", 517, 552, 246, 56});
        } else if (atTitle) {
            b.push_back({NewGame, "开始游戏", 578, 170, 306, 56});
            b.push_back({OCHA_ACT_LOAD, "读取存档", 578, 236, 306, 56});
            b.push_back({OCHA_ACT_CONFIG, "设置", 578, 302, 306, 56});
            if (saves.latest.page)
                b.push_back({Resume, "继续游戏", 578, 368, 306, 56});
        } else if (!hidden) {
            if (!player.choices.empty()) {
                int i = 0, n = int(player.choices.size());
                float stride = min(80.f, 600.f / n);
                for (auto &c : player.choices) {
                    if (c.w > 0)
                        b.push_back({Option + i, c.label, c.x, c.y, c.w, c.h});
                    else
                        b.push_back({Option + i, c.label, 205, 340 + (i - n * .5f) * stride, 870,
                                     stride - 9});
                    ++i;
                }
            }
            if (player.choices.empty() || !player.choices.front().label.empty()) {
                auto item = [&](int cmd, const char *label, bool active = false) {
                    float x = 28 + 153.f * (b.size() - player.choices.size());
                    b.push_back({cmd, label, x, 667, 146, 44, active});
                };
                item(OCHA_ACT_LOG, "回看");
                item(OCHA_ACT_AUTO, "自动", automatic == 1);
                item(OCHA_ACT_SKIP, "快进", automatic == 2);
                item(OCHA_ACT_SAVE, "保存");
                item(OCHA_ACT_LOAD, "读取");
                item(OCHA_ACT_QSAVE, "快存");
                item(OCHA_ACT_CONFIG, "设置");
                item(OCHA_ACT_HIDE_UI, "隐藏");
            }
        }
        if constexpr (requires(const Extension *ext) { ext->extraButtons(b); })
            static_cast<const Extension *>(this)->extraButtons(b);
        return b;
    }

    void label(const string &s, float x, float y, float size, float width, u32 color = white,
               bool center = false) {
        ocha_draw_text(host, center, x, y, size, width, color, s.c_str());
    }
    void dialogue() {
        stage.drawColorRect(0, 487, 1280, 233, 0xe5151529);
        stage.drawColorRect(0, 487, 1280, 3, 0xf59489cb);
        auto &line = player.text;
        // Engines with indexed bitmap fonts keep their own glyph runs in the log.
        if constexpr (requires { arc.drawLine(stage, line, 66, 503, 1148, 154); }) {
            arc.drawLine(stage, line, 66, 503, 1148, 154);
            return;
        }
        size_t quote = line.find("「");
        bool speaker = quote != string::npos && quote > 0 && quote < 48 && line.find('\n') > quote;
        bool face = speaker && !player.scene.face.empty();
        float x = face ? 236 : 66;
        if (face) {
            stage.drawColorRect(42, 500, 164, 160, 0x80464568);
            if (stage.ready)
                stage.actor(arc, player, player.scene.face, true);
        }
        if (speaker)
            label(line.substr(0, quote), x, 503, 26, 980, accent);
        float font =
            (line.size() > 300 || count(line.begin(), line.end(), '\n') >= 3) ? 23.f : 29.f;
        label(speaker ? line.substr(quote) : line, x, speaker ? 540 : 517, font, 1220 - x);
    }
    void draw(float dt = 0) {
        dt = !inBackground && isfinite(dt) ? clamp(dt, 0.f, .25f) : 0.f;
        if (fade < 1) {
            const auto duration = player.scene.duration();
            if (duration > 0) fade = clamp(fade + dt * 1000 / duration, 0.f, 1.f);
        }
        if (reading()) elapsed += dt * 1000;
        bool playing = reading() && any_of(player.scene.sprites.begin(), player.scene.sprites.end(),
                                        [&](auto &item) { return item.second.playing(u64(elapsed)); });
        if constexpr (requires(Extension *ext) { ext->customFrame(dt, playing); }) {
            if (static_cast<Extension *>(this)->customFrame(dt, playing)) return;
        }
        sound.update(host, stage.ready);
        ocha_request_frames(host, fade < 1 || playing);
        if (panel != Panel::None)
            tell(OCHA_NOTICE_MODAL, "1");
        if (automatic && !hidden && canAdvance()) {
            unsigned ms = automatic == 2 ? 80 : (5 - saves.speed) * 1000;
            if constexpr (requires(Extension *ext) { ext->autoDelay(); })
                if (automatic == 1) ms = static_cast<Extension *>(this)->autoDelay();
            string delay = to_string(ms);
            tell(OCHA_NOTICE_TIMER, delay.c_str());
        }
        // The host requests its initial text overlay before attaching a window.
        // With no surface the renderer ignores solid rectangles and swaps.
        if (stage.ready && !stage.beginFrame())
            return;
        bool custom = false;
        if constexpr (requires(Extension *ext) { ext->customScreen(); })
            custom = static_cast<Extension *>(this)->customScreen();
        if (custom) {
            // A full-screen overlay owns the entire scene and text layer.
        } else if (atTitle) {
            stage.drawColorRect(0, 0, 1280, 720, 0xff26213c);
            if (stage.ready)
                stage.picture(arc, cover);
            if (panel == Panel::None) {
                stage.drawColorRect(556, 70, 350, saves.latest.page ? 376 : 310, 0xd919182e);
                stage.drawColorRect(556, 70, 350, 4, 0xffceb3ff);
                label(title, 565, 96, 36, 332, white, true);
            }
        } else if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        if (!custom && panel != Panel::None) {
            stage.drawColorRect(0, 0, 1280, 720, 0x94070515);
            stage.drawColorRect(138, 76, 1004, 568, 0xf41a192e);
            string header = panel == Panel::Load      ? "读取存档"
                            : panel == Panel::Save    ? "保存进度"
                            : panel == Panel::History ? "回看"
                                                      : "设置";
            label(header, 150, 104, 32, 980, accent, true);
            if (panel == Panel::History) {
                int end = int(history.size()) - historyOffset, begin = max(0, end - 4);
                for (int i = begin; i < end; ++i) {
                    float y = 175 + 91.f * (i - begin);
                    if constexpr (requires { arc.drawLine(stage, history[i], 186, y, 908, 84); })
                        arc.drawLine(stage, history[i], 186, y, 908, 84);
                    else
                        label(history[i], 186, y, 21, 908);
                }
            }
        } else if (!custom && !atTitle && !hidden) {
            if (player.choices.empty())
                dialogue();
            else if (!player.choices.front().label.empty())
                stage.drawColorRect(0, 0, 1280, 720, 0x7606061a);
        }
        if constexpr (requires(Extension *ext) { ext->extraDisplay(); })
            static_cast<Extension *>(this)->extraDisplay();
        const auto visible = buttons();
        OchaControl controls[OCHA_MAX_CONTROLS];
        unsigned count = 0;
        int i = 0;
        for (const auto &b : visible) {
            if (!b.label.empty() && count < OCHA_MAX_CONTROLS) {
                if (b.command >= Volume && b.command < Volume + 3) {
                    const int index = b.command - Volume;
                    static const char *const channels[] = {"音乐", "语音", "音效"};
                    controls[count++] = ocha_slider(b.command, channels[index], int(saves.volume[index]) * 20,
                                                    0, 100, 20);
                } else if (b.command == Speed) {
                    static const char *const intervals[] = {"5 秒", "4 秒", "3 秒", "2 秒", "1 秒"};
                    controls[count++] = ocha_select(Speed, "自动间隔", int(saves.speed), intervals);
                } else {
                    controls[count++] = ocha_button(b.command, b.label.c_str());
                }
            }
            bool sel = b.active || pressed == b.command ||
                       (i == focus && (!reading() || b.command >= Option));
            ++i;
            if constexpr (requires(Extension *ext) { ext->drawHotspot(b, sel); })
                if (static_cast<Extension *>(this)->drawHotspot(b, sel)) continue;
            if constexpr (requires(Extension *ext) { ext->drawButton(b, sel); }) {
                static_cast<Extension *>(this)->drawButton(b, sel);
                continue;
            }
            if (b.label.empty()) {
                if (sel)
                    stage.drawColorRect(b.x, b.y, b.w, b.h, 0x45c8bdff);
                continue;
            }
            float size = b.y >= 660 ? 22.f : b.label.size() > 72 ? 21.f : 26.f;
            stage.drawColorRect(b.x, b.y, b.w, b.h, sel ? 0xff685691 : 0xf32b2a49);
            if (sel)
                stage.drawColorRect(b.x, b.y, 5, b.h, 0xffd9c8ff);
            label(b.label, b.x + 6, b.y + (b.h - size * 1.16f) / 2, size, b.w - 12, white, true);
        }
        if (count < OCHA_MAX_CONTROLS)
            controls[count++] = stage.fillModeControl();
        ocha_ui(host, controls, count);
        if (stage.ready) {
            if constexpr (requires(Extension *ext) { ext->beforeSwap(); })
                static_cast<Extension *>(this)->beforeSwap();
            stage.endFrame();
        }
    }

    void action(int command) {
        if constexpr (requires(Extension *ext) { ext->extraAction(command); })
            if (static_cast<Extension *>(this)->extraAction(command)) return;
        if (command == OCHA_ACT_BACK || command == Close) {
            if (panel != Panel::None || hidden || automatic)
                show(Panel::None);
            else if (!atTitle)
                show(Panel::Settings);
            return;
        }
        if (command == OCHA_ACT_UP || command == OCHA_ACT_DOWN || command == OCHA_ACT_LEFT ||
            command == OCHA_ACT_RIGHT) {
            const bool back = command == OCHA_ACT_UP || command == OCHA_ACT_LEFT;
            if (panel == Panel::History) {
                if (back && historyOffset + 4 < int(history.size())) historyOffset += 4;
                if (!back && historyOffset) historyOffset -= 4;
                return;
            }
            const int n = int(reading() ? player.choices.size() : buttons().size());
            if (n) focus = (focus + (back ? n - 1 : 1)) % n;
            return;
        }
        if (command == OCHA_ACT_CONFIRM) {
            if (reading() && (hidden || automatic)) {
                show(Panel::None);
                return;
            }
            if (canAdvance()) {
                next();
                return;
            }
            auto items = buttons();
            if (size_t(focus) >= items.size())
                return;
            command = items[focus].command;
        }
        if (command >= Option) {
            if (size_t(command - Option) < player.choices.size())
                next(command - Option);
            return;
        }
        if (command >= Slot && command <= Slot + 4) {
            int i = command - Slot;
            auto &m = !i ? saves.quick : i == 4 ? saves.latest : saves.slots[i - 1];
            if (panel == Panel::Save && !atTitle && i < 4) {
                m = player.mark;
                persist();
                show(Panel::None);
            } else
                open(m);
            return;
        }
        if (command >= Volume && command < Volume + 3) {
            auto &v = saves.volume[command - Volume];
            v = (v + 1) % 6;
            volumes();
            persist();
            return;
        }
        if (command == Speed) {
            saves.speed = (saves.speed + 1) % 5;
            persist();
            return;
        }
        switch (command) {
        case NewGame:
            open(Mark{1}, true);
            break;
        case ToTitle:
            titleScreen();
            break;
        case Resume:
            open(saves.latest);
            break;
        case OCHA_ACT_LOAD:
            show(Panel::Load);
            break;
        case OCHA_ACT_QLOAD:
            open(saves.quick);
            break;
        case OCHA_ACT_MENU:
        case OCHA_ACT_CONFIG:
            show(Panel::Settings);
            break;
        case OCHA_ACT_SAVE:
            if (!atTitle)
                show(Panel::Save);
            break;
        case OCHA_ACT_QSAVE:
            if (!atTitle) {
                saves.quick = player.mark;
                if (persist())
                    message("已快存");
            }
            break;
        case OCHA_ACT_LOG:
            if (!atTitle)
                show(Panel::History);
            break;
        case OCHA_ACT_AUTO:
        case OCHA_ACT_SKIP:
            if (canAdvance()) {
                hidden = false;
                int mode = command == OCHA_ACT_AUTO ? 1 : 2;
                automatic = automatic == mode ? 0 : mode;
            }
            break;
        case OCHA_ACT_HIDE_UI:
            if (reading()) {
                automatic = 0;
                hidden = !hidden;
            }
            break;
        }
    }
    int onConfig(ocha_session, ocha_event e) {
        if (stage.handleFillConfig(e->action, e->value)) {
            if (stage.ready) draw();
            return 0;
        }
        if (panel != Panel::Settings) return 0;
        if (e->action == Speed) saves.speed = unsigned(e->value);
        else if (e->action >= Volume && e->action < Volume + 3) {
            saves.volume[e->action - Volume] = unsigned(e->value / 20);
            volumes();
        } else return 0;
        persist();
        return 0;
    }
    int onSurface(ocha_session, ocha_event e) {
        if (!e->window) sound.device.close();
        if (stage.window != e->window || !e->window) stage.clear();
        if (e->window) {
            if (!stage.attachWindow(e->window, u32(e->width), u32(e->height))) return -1;
            draw();
        }
        return 0;
    }
    int onPause(ocha_session, ocha_event) {
        inBackground = true;
        sound.pause(true);
        return 0;
    }
    int onResume(ocha_session, ocha_event) {
        inBackground = false;
        sound.pause(false);
        sound.update(host, stage.ready);
        return 0;
    }
    int onFrame(ocha_session, ocha_event e) {
        draw(e->dt);
        return 0;
    }
    int onInput(ocha_session, ocha_event e) {
        if (e->phase == OCHA_PHASE_UP) action(e->action);
        return 0;
    }
    int onBack(ocha_session, ocha_event) {
        action(OCHA_ACT_BACK);
        return 0;
    }
    int onTimer(ocha_session, ocha_event) {
        if (!inBackground && automatic && canAdvance()) next();
        return 0;
    }
    int onCancel(ocha_session, ocha_event) {
        pressed = 0;
        return 0;
    }
    int commandAt(ocha_event e) const {
        for (const auto &b : buttons())
            if (b.hit(e->x, e->y)) return b.command;
        return OCHA_ACT_NONE;
    }
    int onDown(ocha_session, ocha_event e) {
        pressed = commandAt(e);
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        pressed = OCHA_ACT_NONE;
        if (const int command = commandAt(e))
            action(command);
        else if (reading() && (hidden || player.choices.empty()))
            action(OCHA_ACT_CONFIRM);
        return 0;
    }
};

} // namespace
} // namespace ocha::playback
