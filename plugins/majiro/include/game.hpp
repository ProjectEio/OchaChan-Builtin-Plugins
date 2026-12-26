#pragma once
#include "script.hpp"
#include "reader.hpp"
#include "movie.hpp"
#include "audio.hpp"
#include "display.hpp"
namespace ocha::majiro {
namespace {
struct Game : Reader<Player, Archive, Game, Saves, Mixer, Display> {
    using Base = Reader<Player, Archive, Game, Saves, Mixer, Display>;
    using Menu = Player::Menu;
    Game() : Base("majiro-v2") {}
    ~Game() { film.stop(stage); }
    static constexpr int middleButton = OCHA_ACT_USER + 256;
    static void readerInputs(ocha_session h) {
        runtime::readerInputs(h);
        ocha_input(h, OCHA_ACT_BACK, OCHA_DEV_POINTER, "MouseRight", "右键");
        ocha_input(h, middleButton, OCHA_DEV_POINTER, "MouseMiddle", "中键");
    }
    Movie film;
    bool movieError = false, presented = false;
    double partial = 0;
    Player opening, intro;
    vector<string> captions;
    Bookmark latest;
    int previousStory = -1;

    // An explicit STARTUP owns the import. A missing or broken entry is not
    // replaced by some other script that happens to display text.
    string resolve(string key) const {
        if (key.empty())
            return {};
        key = resourceName(std::move(key));
        if (!key.ends_with(".mjo"))
            key += ".mjo";
        if (!arc.files.contains(key)) {
            auto alias = arc.aliases.find(key);
            if (alias != arc.aliases.end())
                key = alias->second;
        }
        return binary_search(arc.scripts.begin(), arc.scripts.end(), key) ? key : string{};
    }
    string startup(const string &setting) const {
        if (!setting.empty())
            return resolve(setting);
        if (arc.scripts.size() == 1)
            return arc.scripts.front();
        for (string key : {"start", "game", "main", "scenario", "opening", "prologue", "first"}) {
            auto path = resolve(key);
            if (!path.empty())
                return path;
            if (arc.find(key + ".mjo"))
                return {};
        }
        return {};
    }

    // Derive accessible actions by following the actual branch on a private
    // copy of the VM. No pictures, audio or game saves are produced here.
    void describeMenu() {
        for (size_t i = 0; i < opening.choices.size(); ++i) {
            Player state = opening;
            bool ok = state.step(int(i));
            for (unsigned j = 0; ok && state.waitMs && j < 30000; ++j)
                ok = state.step();
            string caption;
            switch (state.request) {
            case Menu::Load:
                caption = "读取存档";
                break;
            case Menu::Save:
                caption = "保存进度";
                break;
            case Menu::Config:
                caption = "设置";
                break;
            case Menu::Exit:
                caption = "退出游戏";
                break;
            case Menu::Confirm:
                caption = "确认操作";
                break;
            default:
                if (ok && (!state.text.empty() || state.movie.waiting)) {
                    caption = "开始游戏";
                    // The old save format stored progress from game.mjo,
                    // without the choice in the authored opening script.
                    if (state.transfer == "game.mjo" && entry == "start.mjo")
                        previousStory = previousStory == -1 ? int(i) : -2;
                }
                break;
            }
            if (caption.empty())
                caption = "选项 " + to_string(i + 1);
            captions.push_back(std::move(caption));
        }
    }
    int onParse(ocha_session h) {
        film.stop(stage);
        stage.glyphs.close();
        presented = false;
        stop();
        opening = {};
        intro = {};
        previousStory = -1;
        captions.clear();
        cover.clear();
        theme.clear();
        saveName = "majiro-v2";
        if (!arc.scan(ocha_data_dir(h)))
            return ocha_index_only(h, "Majiro 没有有效的 MJO 剧本");
        auto findTitleBase = [&]() {
            const string root = lower(arc.root);
            for (const char *prefix : {root.c_str(), ""}) {
                if (prefix != root.c_str() && root.empty())
                    continue;
                for (const char *ext : {".png", ".jpg", ".jpeg", ".webp"}) {
                    string leaf = string("title_base") + ext;
                    string target = string(prefix) + leaf;
                    const char *list = ocha_list_files(h, leaf.c_str());
                    char file[4096];
                    while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                        if (lower(file) == target && ocha_valid_path(file)) {
                            ocha_set(h, OCHA_FIELD_COVER, file);
                            return;
                        }
                    }
                }
            }
        };
        findTitleBase();
        const string path = ocha_data_dir(h);
        ocha_set(h, OCHA_FIELD_RUNTIME, "Majiro");
        if (arc.multiple)
            return ocha_index_only(h, "发现多个独立的 Majiro 游戏目录，请分别导入");
        const auto &env = arc.environment;
        title = setting(env, "APPNAME");
        if (title.empty())
            title = setting(env, "TITLEBAR");
        if (title.empty())
            title = ocha_get(h, OCHA_FIELD_TITLE);
        ocha_set(h, OCHA_FIELD_TITLE, title.c_str());
        ocha_set(h, OCHA_FIELD_ENTRY, arc.entry.c_str());
        ocha_set(h, OCHA_FIELD_VERSION, setting(env, "VERSION").c_str());
        auto exe = setting(env, "EXENAME");
        if (!exe.empty() && ocha_valid_path(exe.c_str()))
            ocha_set(h, OCHA_FIELD_BINARY, (arc.root + exe).c_str());

        auto key = setting(env, "STARTUP");
        entry = startup(key);
        if (entry.empty())
            return ocha_index_only(h, key.empty() ? "无法确定 Majiro 启动入口"
                                                  : "Majiro 配置指定的启动剧本不存在或损坏");
        const auto &source = *arc.find(entry);
        string format =
            (source.archiveVersion ? "ARC V" + to_string(source.archiveVersion) + " / " : "") +
            scriptFormat(source);
        ocha_set(h, OCHA_FIELD_FORMAT, format.c_str());
        ocha_set(h, OCHA_FIELD_ENTRY, source.path.substr(path.size() + 1).c_str());
        ocha_set(h, OCHA_FIELD_METADATA, entry.c_str());
        if (!opening.start(arc, entry))
            return ocha_index_only(h, "Majiro 启动剧本未能到达首段对白或选项");
        if (opening.waiting()) {
            intro = opening;
            for (unsigned i = 0; opening.waiting(); ++i)
                if (i >= 30000 || !opening.step())
                    return ocha_index_only(h, "Majiro 片头后未能到达对白或菜单");
        }
        if (opening.graphicMenu()) {
            if (!arc.hasImage(opening.scene.background) && !arc.hasImage(opening.scene.overlay) &&
                opening.scene.tiles.empty() && opening.scene.paint.empty())
                return ocha_index_only(h, "Majiro 图形菜单缺少可显示的图像");
            theme = opening.scene.music;
            cover = opening.scene.background;
            saveName = "majiro-menu-v1";
            describeMenu();
        } else
            opening = {};
        return OCHA_READY;
    }
    void migrate() {
        if (previousStory < 0)
            return;
        Saves old{};
        auto dir = ocha_save_dir(host);
        if (runtime::loadSaveFile(dir, saveName, &old, sizeof(old)) ||
            !runtime::loadSaveFile(dir, "majiro-v2", &old, sizeof(old)) || old.format != 2 ||
            old.fingerprint != arc.fingerprint || old.speed > 4 ||
            *max_element(begin(old.volume), end(old.volume)) > 5)
            return;
        for (auto ptr : {&old.latest, &old.quick, &old.slots[0], &old.slots[1], &old.slots[2]}) {
            auto &mark = *ptr;
            if (!mark.page)
                continue;
            if (mark.page >= 100000 || mark.count >= mark.answers.size())
                return;
            copy_backward(mark.answers.begin(), mark.answers.begin() + mark.count,
                          mark.answers.begin() + mark.count + 1);
            mark.answers[0] = u8(previousStory);
            ++mark.count;
            ++mark.page;
        }
        saves = old;
        volumes();
    }
    int onStart(ocha_session h, ocha_event e) {
        stage.glyphs.env = h;
        int result = Base::onStart(h, e);
        if (!result) {
            movieError = false;
            partial = 0;
            migrate();
            latest = saves.latest;
            if (intro.waiting()) {
                player = intro;
                atTitle = false;
                present();
            }
        }
        return result;
    }
    int onStop(ocha_session, ocha_event) {
        film.stop(stage);
        stop();
        return 0;
    }
    bool holding() const { return !atTitle && (player.waitMs > 0 || player.inputWait); }
    bool transientPage() const { return watching() || holding(); }
    bool watching() const { return !atTitle && player.movie.waiting; }
    int onPause(ocha_session h, ocha_event e) {
        film.suspend();
        return Base::onPause(h, e);
    }
    int onSurface(ocha_session h, ocha_event e) {
        if (stage.window != e->window || !e->window) {
            film.release(stage);
            film.suspend();
        }
        return Base::onSurface(h, e);
    }
    int onInput(ocha_session h, ocha_event e) {
        if (reading()) {
            auto &keys = player.settings;
            if ((e->device == OCHA_DEV_GAMEPAD && !keys.joy) ||
                (e->device == OCHA_DEV_POINTER && !keys.mouse))
                return 0;
            int mask = e->action == OCHA_ACT_CONFIRM ? 1
                       : e->action == OCHA_ACT_BACK  ? 2
                       : e->action == middleButton   ? 4
                                                     : 0;
            if (mask) {
                keys.button(mask, e->phase == OCHA_PHASE_DOWN);
                if (e->phase == OCHA_PHASE_CANCEL)
                    keys.pressed &= ~mask;
                if (e->phase == OCHA_PHASE_UP && player.releaseWait && !(keys.held & 7)) {
                    next();
                    return 0;
                }
            }
        }
        return Base::onInput(h, e);
    }
    int onDown(ocha_session h, ocha_event e) {
        if (reading()) {
            if (!player.settings.mouse)
                return 0;
            player.settings.button(1, true);
        }
        return Base::onDown(h, e);
    }
    int onTouch(ocha_session h, ocha_event e) {
        player.settings.button(1, false);
        if (reading()) {
            if (player.releaseWait && !(player.settings.held & 7)) {
                pressed = 0;
                next();
                return 0;
            }
            if (!player.settings.mouse)
                return 0;
        }
        return Base::onTouch(h, e);
    }
    int onCancel(ocha_session h, ocha_event e) {
        player.settings.held = player.settings.pressed = 0;
        return Base::onCancel(h, e);
    }
    unsigned autoDelay() const {
        unsigned base = (5 - min(saves.speed, 4u)) * 1000;
        if (player.settings.autoSpeed < 0)
            return base;
        // Keep the host speed adjustment and scale the reading time by
        // the number of Unicode characters rather than encoded bytes.
        size_t count = count_if(player.text.begin(), player.text.end(),
                                [](u8 b) { return (b & 0xc0) != 0x80; });
        auto perLine = (min(count, size_t(1000)) * u64(player.settings.autoSpeed)) / 10;
        unsigned duration = unsigned(min<u64>(60000, base / 3 + perLine * base / 3000));
        auto &voice = player.audio.buses[1];
        if (!voice.loop && voice.length > voice.elapsed)
            duration = max(duration, unsigned(voice.length - voice.elapsed));
        return duration;
    }
    int onTimer(ocha_session h, ocha_event e) {
        return watching() || holding() ? 0 : Base::onTimer(h, e);
    }

    bool onTitle() const { return atTitle && panel == Panel::None && !captions.empty(); }
    bool originalMenu() const {
        return onTitle() || (reading() && !hidden && player.graphicMenu());
    }
    bool returned() const {
        return !captions.empty() && player.graphicMenu() && !player.frames.empty() &&
               player.frames.back().file == opening.frames.back().file &&
               player.frames.back().code.pos == opening.frames.back().code.pos;
    }
    bool reportedImage = false;
    void beforeSwap() {
        if (stage.incomplete && !reportedImage && !atTitle)
            message("当前画面有图像缺失或无法绘制");
        reportedImage = !atTitle && stage.incomplete;
    }
    bool keepHistory() {
        if (exchange(player.settings.clearHistory, false)) {
            history.clear();
            historyOffset = 0;
        }
        return !player.settings.historyDepth;
    }
    void synchronizeMode() {
        auto &s = player.settings;
        if (exchange(s.modeChanged, false))
            automatic = s.mode;
        if ((automatic == 2 && !s.fastAllowed) || !player.choices.empty())
            automatic = 0;
        s.mode = automatic;
        if (automatic != 2)
            s.ultra = false;
    }
    void playPageAudio() {
        synchronizeMode();
        presented = false;
        if (!sound.apply(arc, player.audio, player.restored))
            message("当前页面的音频资源缺失或无法解码");
        player.audio.begin(true);
        player.restored = false;
    }
    void onPage() {
        if (player.request == Menu::Exit) {
            tell(OCHA_NOTICE_CLOSE_GAME, "1");
            return;
        }
        if (player.ended || player.failed)
            return;
        movieError = false;
        if (returned()) {
            saves.latest = latest;
            titleScreen();
        } else if (player.request == Menu::Confirm || !player.saveEnabled)
            saves.latest = latest;
        else
            latest = player.mark;
        switch (player.request) {
        case Menu::Load:
            show(Panel::Load);
            break;
        case Menu::Save:
            if (!atTitle)
                show(Panel::Save);
            break;
        case Menu::Config:
            show(Panel::Settings);
            break;
        default:
            break;
        }
    }
    bool hasConsole() const {
        return reading() && !hidden && !player.console.name.empty() &&
               player.choices.empty() && player.settings.console && !watching() &&
               (!holding() || !player.text.empty());
    }
    bool canSave() const { return player.saveEnabled && player.saveMenu; }
    void consoleButtons(vector<Button> &buttons) const {
        static constexpr int actions[] = {OCHA_ACT_SAVE,    OCHA_ACT_LOAD,   OCHA_ACT_LOG,
                                          OCHA_ACT_SKIP,    OCHA_ACT_AUTO,   OCHA_ACT_MENU,
                                          OCHA_ACT_HIDE_UI, OCHA_ACT_CONFIG, OCHA_ACT_QSAVE,
                                          OCHA_ACT_QLOAD,   ToTitle};
        static constexpr const char *names[] = {"保存", "读取", "回看", "快进", "自动",    "菜单",
                                                "隐藏", "设置", "快存", "快读", "返回标题"};
        static_assert(size(actions) == size(names));
        auto box = player.placement(Plane::Message);
        float sx = 1280.f / player.width, sy = 720.f / player.height;
        buttons.clear();
        for (size_t i = 0; i < size(actions); ++i) {
            auto b = player.console.buttons[i];
            if (!b.valid())
                continue;
            auto cmd = actions[i];
            if (!canSave() && (cmd == OCHA_ACT_QSAVE || cmd == OCHA_ACT_SAVE))
                continue;
            bool active = (automatic == 1 && cmd == OCHA_ACT_AUTO) ||
                          (automatic == 2 && cmd == OCHA_ACT_SKIP);
            buttons.push_back({cmd, names[i], (b.x + box.x) * sx, (b.y + box.y) * sy, b.w * sx,
                               b.h * sy, active});
        }
    }
    void paintConsole() {
        auto &c = player.console;
        auto m = player.placement(Plane::Message);
        auto speaker = player.placement(Plane::Speaker);
        auto face = player.placement(Plane::Face);
        float sx = 1280.f / player.width, sy = 720.f / player.height;
        if (stage.ready) {
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
            auto at = [&](const string &name, const Sprite &pos) {
                auto tex = stage.texture(arc, name);
                if (tex.id && !pos.hidden)
                    stage.drawQuad(tex.id, pos.x * sx, pos.y * sy, tex.w * sx, tex.h * sy,
                                   (u32(lroundf(pos.alpha * 255)) << 24) | 0xffffff, false);
            };
            at(c.normal, m);
            if (!player.scene.face.empty()) {
                at(c.face, face);
                if (!face.hidden &&
                    !stage.actor(arc, player, player.scene.face, true, face.x * sx, face.y * sy))
                    stage.incomplete = true;
            }
            if (automatic) {
                auto icon = stage.texture(arc, automatic == 2 ? c.fast : c.autoPlay);
                if (icon.id)
                    stage.drawQuad(icon.id, (m.x + c.indicatorX) * sx, (m.y + c.indicatorY) * sy,
                                   icon.w * sx, icon.h * sy, 0xffffffff, false);
            }
            if (c.cells && c.interval > 0) {
                auto cursor = stage.texture(arc, c.advance);
                if (cursor.id && cursor.w % c.cells == 0) {
                    unsigned frame = unsigned(player.clock / c.interval) % c.cells;
                    stage.drawQuad(cursor.id, (m.x + c.cursorX) * sx, (m.y + c.cursorY) * sy,
                                   cursor.w * sx / c.cells, cursor.h * sy, 0xffffffff, false, 0,
                                   false, 1, 1, 1, frame, c.cells);
                }
            }
        }
        auto &line = player.text;
        auto q = line.find("「");
        bool hasName =
            q != string::npos && q > 0 && q < 80 && line.find('\n') > q && c.speaker.valid();
        if (hasName)
            label(line.substr(0, q), (c.speaker.x + speaker.x) * sx, (c.speaker.y + speaker.y) * sy,
                  c.nameSize * sy, c.speaker.w * sx);
        auto msg = hasName ? line.substr(q) : line;
        label(msg, (c.message.x + m.x) * sx, (c.message.y + m.y) * sy, c.size * sy,
              c.message.w * sx);
    }
    void extraButtons(vector<Button> &buttons) const {
        if (holding()) {
            buttons = {{player.inputWait ? OCHA_ACT_CONFIRM : OCHA_ACT_SKIP,
                        player.inputWait ? "点击继续" : "跳过等待", 0, 0, 1280, 720}};
            return;
        }
        if (watching()) {
            buttons.clear();
            if (movieError) {
                buttons.push_back({OCHA_ACT_CONFIRM, "重试", 365, 410, 240, 54});
                buttons.push_back({ToTitle, "返回标题", 675, 410, 240, 54});
            } else
                buttons.push_back({OCHA_ACT_SKIP, "跳过影片", 0, 0, 1280, 720});
            return;
        }
        if (hasConsole()) {
            consoleButtons(buttons);
            return;
        }
        if (!onTitle())
            return;
        buttons.clear();
        for (size_t i = 0; i < opening.choices.size(); ++i) {
            auto &c = opening.choices[i];
            buttons.push_back({Option + int(i), captions[i], c.x, c.y, c.w, c.h});
        }
        if (saves.latest.page)
            buttons.push_back({Resume, "继续游戏", 1000, 655, 240, 50});
    }
    bool extraAction(int command) {
        if (reading()) {
            if (player.keyWait) {
                int mask = command == OCHA_ACT_BACK                                  ? 2
                           : command == middleButton                                 ? 4
                           : command == OCHA_ACT_CONFIRM || command == OCHA_ACT_SKIP ? 1
                                                                                     : 0;
                if (mask && player.sendKey(mask))
                    next();
                return true;
            }
            if (player.releaseWait && (player.settings.held & 7))
                return true;
            if (!holding() && !watching() && command == OCHA_ACT_SKIP &&
                !player.settings.fastAllowed)
                return true;
            synchronizeMode();
        }
        if (reading() && !hidden && !movieError && !automatic &&
            (command == OCHA_ACT_CONFIRM || command == OCHA_ACT_BACK || command == middleButton ||
             ((holding() || watching()) && command == OCHA_ACT_SKIP))) {
            unsigned button = command == OCHA_ACT_BACK ? 2 : command == middleButton ? 1 : 0;
            if (player.listener(button) != SIZE_MAX) {
                if (!player.click(button)) {
                    message("无法记录本次剧本分支");
                    return true;
                }
                if (watching())
                    film.stop(stage);
                next();
                return true;
            }
        }
        if (command == middleButton)
            return true;
        if (holding()) {
            if (command == OCHA_ACT_CONFIRM || command == OCHA_ACT_SKIP || command == OCHA_ACT_BACK)
                next();
            return true;
        }
        if (watching()) {
            if (movieError) {
                if (command == OCHA_ACT_CONFIRM)
                    movieError = false;
                else if (command == OCHA_ACT_BACK || command == ToTitle) {
                    movieError = false;
                    titleScreen();
                }
            } else if (command == OCHA_ACT_CONFIRM || command == OCHA_ACT_SKIP ||
                       command == OCHA_ACT_BACK) {
                film.stop(stage);
                next();
            }
            return true;
        }
        if (!atTitle && !canSave() && (command == OCHA_ACT_SAVE || command == OCHA_ACT_QSAVE)) {
            message("当前场景暂时不能保存");
            return true;
        }
        if (!atTitle && canSave() &&
            (command == OCHA_ACT_QSAVE || command == OCHA_ACT_SAVE || command == ToTitle))
            player.remember();
        if (!onTitle())
            return false;
        if (command == OCHA_ACT_CONFIRM)
            command = size_t(focus) < captions.size() ? Option + focus : Resume;
        if (command < Option)
            return false;
        auto index = command - Option;
        if (size_t(index) >= captions.size())
            return true;
        history.clear();
        player = opening;
        atTitle = false;
        show(Panel::None);
        next(index);
        return true;
    }
    bool customFrame(float dt, bool &playing) {
        if (reading() && !inBackground) {
            synchronizeMode();
            partial += min(dt, 1.f) * 1000.;
            int budget = int(partial);
            partial -= budget;
            for (unsigned pass = 0; pass < 128; ++pass) {
                if (!reading() || watching())
                    break;
                if (player.presentWait) {
                    if (!presented)
                        break;
                    next();
                    continue;
                }
                int step =
                    player.waitMs > 0 ? min(budget, player.waitMs - player.waitElapsed) : budget;
                player.animate(step);
                if (player.failed) {
                    message("当前脚本的并行指令执行失败");
                    titleScreen();
                    break;
                }
                if (player.audio.pending)
                    playPageAudio();
                budget -= step;
                if (pass > 0) {
                    elapsed += step;
                    if (fade < 1 && player.scene.duration())
                        fade = min(1.f, fade + float(step) / player.scene.duration());
                }
                if (!holding() || player.inputWait ||
                    (player.waitElapsed < player.waitMs && automatic != 2))
                    break;
                next();
                dt = budget / 1000.f;
            }
        }
        if (holding()) {
            if (!player.settings.invalidateDepth && stage.ready && stage.beginFrame()) {
                if (hasConsole())
                    paintConsole();
                else
                    stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
                beforeSwap();
                stage.endFrame();
                presented = player.presentWait;
            } else if (!stage.ready)
                presented = player.presentWait;
            ocha_request_frames(host,
                                !inBackground && (!player.inputWait || fade < 1 ||
                                            player.sprites.remaining() > 0 || player.scheduled()));
            OchaControl controls[] = {
                player.inputWait ? ocha_button(OCHA_ACT_CONFIRM, "点击继续")
                                 : ocha_button(OCHA_ACT_SKIP, "跳过等待"),
                stage.fillModeControl(),
            };
            ocha_ui(host, controls, 2);
            sound.update(host, stage.ready);
            return true;
        }
        playing |= !inBackground && reading() &&
                   (player.sprites.remaining() > 0 || player.scheduled() ||
                    (hasConsole() && player.console.cells > 1));
        if (!watching() || movieError)
            return false;
        auto fail = [&] {
            film.stop(stage);
            movieError = true;
            automatic = 0;
            return false;
        };
        if (!film.stream && !film.start(host, arc, player.movie, saves.volume[0] / 5.f))
            return fail();
        if (!inBackground && !film.advance(stage, dt))
            return fail();
        if (film.done()) {
            film.stop(stage);
            next();
            if (!watching())
                return customFrame(0, playing);
        }
        ocha_request_frames(host, !inBackground);
        OchaControl controls[] = {ocha_button(OCHA_ACT_SKIP, "跳过影片"), stage.fillModeControl()};
        ocha_ui(host, controls, 2);
        sound.update(host, stage.ready);
        if (!film.output.update(film, stage.ready && !inBackground))
            message("无法打开或写入影片音频设备");
        if (stage.ready && stage.beginFrame()) {
            stage.compose(arc, player, player.scene);
            if (!film.draw(stage, player))
                return fail();
            stage.endFrame();
        }
        return true;
    }
    bool customScreen() {
        if (watching() && movieError) {
            stage.drawColorRect(0, 0, 1280, 720, 0xff171629);
            label("无法解码影片，请检查原始影片和插件解码库", 140, 294, 30, 1000, white, true);
            return true;
        }
        if (hasConsole()) {
            paintConsole();
            return true;
        }
        if (!onTitle())
            return false;
        if (stage.ready)
            stage.scene(arc, opening, {}, 1);
        return true;
    }
    void extraDisplay() {
        if (reading() && !hidden && !player.prompt.empty())
            label(player.prompt, 135, 170, 30, 1010, white, true);
    }
    bool drawHotspot(const Button &button, bool selected) {
        bool console = hasConsole();
        if (!console && (button.command < Option || !originalMenu()))
            return false;
        if (!selected || !stage.ready || (pressed && pressed != button.command))
            return true;
        auto &menu = onTitle() ? opening : player;
        auto &name = console ? (pressed ? player.console.pressed : player.console.selected)
                             : (pressed && !menu.pushed.empty() ? menu.pushed : menu.highlight);
        if (name.empty())
            return true;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        int w = stage.renderWidth(), h = stage.renderHeight();
        auto x = [&](float v) { return int(roundf(clamp(v, 0.f, 1280.f) * w / 1280.f)); };
        auto y = [&](float v) { return int(roundf(clamp(v, 0.f, 720.f) * h / 720.f)); };
        int l = x(button.x), r = x(button.x + button.w);
        int top = y(button.y), bottom = y(button.y + button.h);
        glEnable(GL_SCISSOR_TEST);
        glScissor(l, h - bottom, r - l, bottom - top);
        if (console) {
            auto m = player.placement(Plane::Message);
            float sx = 1280.f / player.width, sy = 720.f / player.height;
            auto tex = stage.texture(arc, name);
            if (tex.id)
                stage.drawQuad(tex.id, m.x * sx, m.y * sy, tex.w * sx, tex.h * sy, 0xffffffff,
                               false);
        } else
            stage.picture(arc, name);
        glDisable(GL_SCISSOR_TEST);
#endif
        return true;
    }
};
} // namespace
} // namespace ocha::majiro
