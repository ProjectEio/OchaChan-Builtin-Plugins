#include "formats.hpp"
#include "runtime/inputs.hpp"
#include "web.hpp"
#include "panels.hpp"

using namespace ocha::unity;

namespace {

struct UnityPlugin {
#ifdef OCHA_TEST_PBUFFER
    static inline UnityPlugin *captured = nullptr;
#endif
    ~UnityPlugin() {
#ifdef OCHA_TEST_PBUFFER
        if (captured == this) captured = nullptr;
#endif
        reset();
    }
    Arena arena{};
    FileIndex files{};
    GpuRenderer gpu{};
    AudioEngine audio{};
    LzmaLibrary lzma{};
    Project project{};
    ResourceTable resources{};
    ScriptBook book{};
    ScenarioPlayer player{};
    SceneGraph scene{};
    PanelController panels{};

    Node *title = nullptr;
    Node *start = nullptr;
    Node *load = nullptr;
    Node *config = nullptr;
    Node *gallery = nullptr;
    Node *messages = nullptr;
    Node *choice = nullptr;
    Node *choiceText = nullptr;
    float stride = 0.0f;
    int atTitle = 0;
    int hidden = 0;

    void reset() noexcept {
        title = start = load = config = gallery = messages = choice = choiceText = nullptr;
        stride = 0.0f;
        atTitle = 0;
        hidden = 0;
        panels.reset();
        scene.reset();
        player.reset();
        book.reset();
        gpu.makeCurrent();
        resources.reset(gpu);
        project.reset();
        files.reset();
        audio.destroy();
        lzma.unload();
        gpu.destroy();
        arena.reset();
    }

    Node *messageText(Node *window) const noexcept {
        return scene.child(scene.child(window, "MessageTexts"), "MessageText");
    }

    Node *windowRoot(const char *name) const noexcept {
        return scene.child(scene.child(messages, name), "RootChildren");
    }

    Node *currentWindow() const noexcept {
        if (!player.story.line)
            return nullptr;
        Node *w = windowRoot(player.story.line->window);
        return w ? w : windowRoot("MessageWindow");
    }

    bool bindScene(ocha_session h) noexcept {
        if (!resources.load(arena, files, project) ||
            !book.load(arena, files, project, resources, lzma, h) || !scene.load(arena, resources))
            return false;
        start = scene.button(nullptr, "OnTapStart");
        if (!start || !start->parent)
            return false;
        title = start->parent;
        load = scene.button(title, "OnTapLoad");
        config = scene.button(title, "OnTapConfig");
        gallery = scene.button(title, "OnTapGallery");
        messages = scene.find("MessageWindowManager");
        choice = scene.find("SelectionItem");
        choiceText = scene.child(choice, "Label");
        if (choice && choice->parent) {
            stride = choice->h;
            const u32 cc = SceneGraph::componentCount(choice->parent->owner);
            for (u32 i = 0; i < cc; ++i) {
                Object *c = SceneGraph::componentAt(choice->parent, i);
                if (c && c->type == 114 && c->size == 56)
                    stride += real(c->data + 40);
            }
        }
        Node *text = messageText(windowRoot("MessageWindow"));
        if (!title->image || !start->image || !text || !text->graphic)
            return false;
        if (!choice || !choiceText || !choiceText->graphic) {
            for (int i = 0; i < book.rowCount; ++i)
                if (ocha_equal(book.rows[i].cmd, "Selection"))
                    return false;
        }
        return true;
    }

    int onParse(ocha_session h) noexcept {
        reset();
        if (!files.scan(arena, ocha_data_dir(h)) || !project.discover(files))
            return OCHA_DECLINED;
        char name[512];
        const int n = readFileAt(project.infoAbs, 0, name, sizeof(name) - 1);
        if (n > 0) {
            name[n] = 0;
            for (int i = 0; i < n; ++i) {
                if (name[i] == '\n' && i + 1 < n) {
                    ocha_set(h, OCHA_FIELD_TITLE, name + i + 1);
                    break;
                }
            }
        }
        ocha_set(h, OCHA_FIELD_ENTRY, project.levelRel);
        ocha_set(h, OCHA_FIELD_BINARY, files.findByTail("GameAssembly.dll"));
        ocha_set(h, OCHA_FIELD_METADATA, project.metadataRel);
        ocha_set(h, OCHA_FIELD_RUNTIME, "Unity");
        if (!bindScene(h)) {
            ocha_set(h, OCHA_FIELD_REASON, "已识别 Unity，未找到可运行的 Utage 场景");
            reset();
            return OCHA_INDEX_ONLY;
        }
        ocha_set(h, OCHA_FIELD_RUNTIME, "Utage");
        return OCHA_READY;
    }

    void syncAudioSettings() noexcept {
        audio.setVolumes(panels.bank.sliders[Master], panels.bank.sliders[Music],
                         panels.bank.sliders[Sfx], panels.bank.sliders[Voice]);
        player.stopOnNextVoice = (panels.bank.toggles & (1u << 3)) != 0;
    }

    int onStart(ocha_session h, ocha_event) noexcept {
        if (!title || !start || !messages)
            return -1;
        ocha::runtime::readerInputs(h);
        title->active = 1;
        SceneGraph::useFont(h, resources, messageText(windowRoot("MessageWindow")));
        atTitle = 1;
        panels.init(h, resources, book, scene, player, title, messages);
        player.audio = &audio;
        player.host = h;
        syncAudioSettings();
        if (const AudioRef *titleBgm = resources.lookupAudio("bgm01"))
            audio.playBgm(h, keyHash("bgm01"), titleBgm, 1.0f);
        if (ocha_window(h))
            gpu.attachWindow(ocha_window(h), ocha_view_width(h), ocha_view_height(h));
        return 0;
    }

    void draw(ocha_session h) noexcept {
#ifdef OCHA_TEST_PBUFFER
        captured = this;
#endif
        if (!gpu.beginFrame())
            return;
        resources.cache.beginFrame();

        if (panels.panel != Page::Play) {
            ocha_notify(h, OCHA_NOTICE_MODAL, "1");
            switch (panels.panel) {
            case Page::Settings:
                panels.drawSettings(h, gpu, resources, scene);
                break;
            case Page::Save:
            case Page::Load:
                panels.savePanel(h, gpu, resources, book, scene, player, nullptr, atTitle, hidden);
                break;
            case Page::Log:
                panels.logPanel(h, gpu, resources, book, scene, player, nullptr);
                break;
            case Page::Gallery:
                panels.galleryPanel(h, gpu, resources, book, scene, player, nullptr);
                break;
            case Page::Viewer:
                resources.drawImage(gpu, book.album[panels.viewIndex].picture, title->x, title->y,
                                    title->w, title->h);
                break;
            default:
                break;
            }
            resources.cache.evictUnused(gpu);
            gpu.endFrame();
            return;
        }
        if (atTitle) {
            scene.paintTree(h, gpu, resources, title);
            resources.cache.evictUnused(gpu);
            gpu.endFrame();
            return;
        }
        const float shakeX = player.anim.cameraShake.offsetX;
        const float shakeY = player.anim.cameraShake.offsetY;
        if (player.anim.bgFade.active()) {
            const float p = player.anim.bgFade.progress();
            resources.drawImage(gpu, player.anim.bgFade.prev, title->x + shakeX, title->y + shakeY,
                                title->w, title->h, 0xffffffffu);
            resources.drawImage(gpu, player.story.background, title->x + shakeX, title->y + shakeY,
                                title->w, title->h, withAlpha(0xffffffu, p));
        } else {
            resources.drawImage(gpu, player.story.background, title->x + shakeX, title->y + shakeY,
                                title->w, title->h);
        }
        for (int i = 0; i < ScenarioPlayer::kCastSize; ++i) {
            const Actor &a = player.story.cast[i];
            if (const Ref *r = a.image) {
                const ActorMotion &m = player.anim.actors[i];
                const float ax = title->x + (title->w - r->width) * 0.5f + a.x + m.offsetX +
                                 m.shake.offsetX + shakeX;
                const float ay = title->y + (title->h - r->height) * 0.5f - r->y - m.offsetY +
                                 m.shake.offsetY + shakeY;
                resources.drawImage(gpu, r, ax, ay, static_cast<float>(r->width),
                                    static_cast<float>(r->height), withAlpha(0xffffffu, m.alpha));
            }
        }
        if (player.anim.eventFade.active()) {
            const float p = player.anim.eventFade.progress();
            resources.drawImage(gpu, player.anim.eventFade.prev, title->x + shakeX,
                                title->y + shakeY, title->w, title->h, 0xffffffffu);
            resources.drawImage(gpu, player.story.event, title->x + shakeX, title->y + shakeY,
                                title->w, title->h, withAlpha(0xffffffu, p));
        } else {
            resources.drawImage(gpu, player.story.event, title->x + shakeX, title->y + shakeY,
                                title->w, title->h);
        }
        if (player.anim.screenFade.currentAlpha > 0.001f) {
            gpu.drawColorRect(title->x, title->y, title->w, title->h,
                              player.anim.screenFade.overlayArgb());
        }
        const bool showWaitIcon =
            !hidden && !player.story.choices && currentWindow() && player.story.line;
        ocha_request_frames(h, player.anim.active() || showWaitIcon);
        if (!hidden) {
            if (player.story.choices) {
                for (int i = 0; i < player.story.choices; ++i) {
                    scene.paintNode(gpu, resources, choice, i * stride);
                    SceneGraph::paintText(h, choiceText, book.rows[player.story.pc + i].text,
                                          i * stride);
                }
            } else {
                if (panels.automatic || panels.skipping) {
                    char time[16]{};
                    const u32 ms =
                        panels.skipping
                            ? 80u
                            : static_cast<u32>(4500.0f - panels.bank.sliders[AutoSpeed] * 3800.0f);
                    ocha_notify(h, OCHA_NOTICE_TIMER, formatUint(ms, time + sizeof(time)));
                }
                if (Node *root = currentWindow(); root && player.story.line) {
                    scene.paintNode(gpu, resources,
                                    scene.child(scene.child(root, "MessageWindowCanvas"), "Image"),
                                    0);
                    scene.paintNode(gpu, resources, scene.child(root, "BackLogButton"), 0);
                    scene.paintNode(gpu, resources, scene.child(root, "CloseButton"), 0);
                    Node *text = messageText(root);
                    SceneGraph::paintText(
                        h,
                        scene.child(scene.child(scene.child(root, "MessageTexts"), "Name"),
                                    "NameText"),
                        player.story.speaker, 0);
                    SceneGraph::paintText(h, text, player.story.line->text, 0);
                    scene.paintNode(gpu, resources,
                                    scene.child(scene.child(text, "IconRoot"), "IconBrPage"),
                                    0.0f, player.anim.iconAlpha());
                    panels.drawToolbar(h, gpu, resources, scene);
                }
            }
        }
        resources.cache.evictUnused(gpu);
        gpu.endFrame();
    }

    enum { Gallery = OCHA_ACT_USER, SliderBase = 110, ToggleBase = 120, ChoiceBase = 130 };
    int lastPage = -1, lastChoice = -1;

    void publishPanel(ocha_session h) noexcept {
        const int page = int(panels.panel) * 4 + atTitle * 2 + hidden;
        const int pc = player.story.choices ? player.story.pc : -1;
        if (panels.panel != Page::Settings && lastPage == page && lastChoice == pc) return;
        lastPage = page;
        lastChoice = pc;
        if (panels.panel == Page::Settings) {
            static const char *const labels[] = {"窗口不透明度", "文字速度", "自动播放速度",
                                                 "主音量", "音乐", "音效", "语音"};
            static const char *const toggles[] = {"全屏", "跳过未读", "选项处停止快进"};
            OchaControl controls[SliderCount + 4];
            unsigned count = 0;
            for (int i = 0; i < SliderCount; ++i)
                if (panels.sliders[i])
                    controls[count++] = ocha_slider(SliderBase + i, labels[i],
                        int(PanelController::clamp01(panels.bank.sliders[i]) * 100 + .5f), 0, 100, 1);
            for (int i = 0; i < 3; ++i)
                if (panels.toggles[i])
                    controls[count++] = ocha_toggle(ToggleBase + i, toggles[i],
                                                     (panels.bank.toggles >> i) & 1u);
            controls[count++] = ocha_button(OCHA_ACT_BACK, "返回");
            ocha_ui(h, controls, count);
        } else if (panels.panel != Page::Play) {
            ocha_ui(h, {ocha_button(OCHA_ACT_BACK, "返回")});
        } else if (atTitle) {
            OchaControl controls[4];
            unsigned count = 0;
            controls[count++] = ocha_button(OCHA_ACT_CONFIRM, "开始游戏");
            if (load) controls[count++] = ocha_button(OCHA_ACT_LOAD, "读取存档");
            if (config) controls[count++] = ocha_button(OCHA_ACT_CONFIG, "设置");
            if (gallery) controls[count++] = ocha_button(Gallery, "鉴赏");
            ocha_ui(h, controls, count);
        } else if (hidden) {
            ocha_ui(h, {ocha_button(OCHA_ACT_HIDE_UI, "显示界面")});
        } else if (player.story.choices) {
            OchaControl choices[OCHA_MAX_CONTROLS];
            unsigned n = 0;
            for (int i = 0; i < player.story.choices && n < OCHA_MAX_CONTROLS; ++i) {
                auto *text = book.rows[pc + i].text;
                if (text && *text) choices[n++] = ocha_button(ChoiceBase + i, text);
            }
            ocha_ui(h, choices, n);
        } else {
            ocha_ui(h, {ocha_button(OCHA_ACT_CONFIRM, "继续"), ocha_button(OCHA_ACT_LOG, "回看"),
                        ocha_button(OCHA_ACT_AUTO, "自动"), ocha_button(OCHA_ACT_SKIP, "快进"),
                        ocha_button(OCHA_ACT_SAVE, "保存"), ocha_button(OCHA_ACT_LOAD, "读取"),
                        ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读"),
                        ocha_button(OCHA_ACT_CONFIG, "设置"), ocha_button(OCHA_ACT_HIDE_UI, "隐藏界面")});
        }
    }

    int onConfig(ocha_session h, ocha_event e) noexcept {
        if (panels.panel != Page::Settings) return 0;
        if (e->action >= SliderBase && e->action < SliderBase + int(SliderCount)) {
            panels.bank.sliders[e->action - SliderBase] = float(e->value) / 100;
            scene.windowAlpha = panels.bank.sliders[Opacity];
            syncAudioSettings();
        } else if (e->action >= ToggleBase && e->action < ToggleBase + 3) {
            const auto mask = 1u << (e->action - ToggleBase);
            if (e->value) panels.bank.toggles |= mask;
            else panels.bank.toggles &= ~mask;
            if (e->action == ToggleBase) ocha_notify(h, OCHA_NOTICE_FULLSCREEN, e->value ? "1" : "0");
        }
        return 0;
    }

    int handleAction(ocha_session h, int action) noexcept {
        if (action >= ChoiceBase && action - ChoiceBase < player.story.choices &&
            panels.panel == Page::Play && !atTitle && !hidden) {
            if (!player.choose(book, resources, action - ChoiceBase)) return -1;
            return finishStep(h);
        }
        switch (action) {
        case Gallery:
            if (atTitle && gallery) panels.show(h, Page::Gallery, panels.albumPanel);
            return 0;
        case OCHA_ACT_BACK:
            panels.close(h, book, player);
            return 0;
        case OCHA_ACT_HIDE_UI:
            if (panels.panel == Page::Play && !atTitle) {
                hidden = !hidden;
                panels.automatic = panels.skipping = false;
            }
            return 0;
        case OCHA_ACT_AUTO:
            if (panels.panel == Page::Play && !atTitle) {
                panels.automatic = !panels.automatic;
                panels.skipping = false;
            }
            return 0;
        case OCHA_ACT_SKIP:
            if (panels.panel == Page::Play && !atTitle) {
                panels.skipping = !panels.skipping;
                panels.automatic = false;
            }
            return 0;
        case OCHA_ACT_LOG:
            if (panels.panel == Page::Play && !atTitle)
                panels.show(h, Page::Log, panels.backlog);
            return 0;
        case OCHA_ACT_SAVE:
            if (panels.panel == Page::Play && !atTitle)
                panels.show(h, Page::Save, panels.saves);
            return 0;
        case OCHA_ACT_LOAD:
            panels.show(h, Page::Load, panels.saves);
            return 0;
        case OCHA_ACT_QSAVE:
            if (panels.panel == Page::Play && !atTitle) {
                panels.bank.quick = player.save;
                panels.persist(h, book, player);
                ocha_notify(h, OCHA_NOTICE_MESSAGE, "已快速保存");
            }
            return 0;
        case OCHA_ACT_QLOAD:
            if (panels.panel == Page::Play && !atTitle)
                return panels.resumeBookmark(h, book, resources, player, panels.bank.quick, atTitle,
                                             hidden)
                           ? 0
                           : -1;
            return 0;
        case OCHA_ACT_CONFIG:
            panels.show(h, Page::Settings, panels.settings);
            return 0;
        case OCHA_ACT_CONFIRM:
            if (atTitle && panels.panel == Page::Play) {
                if (!player.begin(book, resources, false))
                    return -1;
                atTitle = 0;
                return finishStep(h);
            }
            if (panels.panel == Page::Play && !player.story.choices) {
                if (hidden) {
                    hidden = 0;
                    return 0;
                }
                if (panels.automatic || panels.skipping) {
                    panels.automatic = panels.skipping = false;
                    return 0;
                }
                if (!player.advance(book, resources))
                    return -1;
                return finishStep(h);
            }
            return 0;
        default:
            return 0;
        }
    }

    int finishStep(ocha_session h) noexcept {
        if (player.story.ended) {
            atTitle = 1;
            panels.automatic = panels.skipping = false;
            return 0;
        }
        if (player.story.choices) {
            panels.automatic = false;
            if (panels.bank.toggles & 4u)
                panels.skipping = false;
        }
        player.save.version = book.checksum;
        player.save.line = player.story.pc;
        panels.bank.latest = player.save;
        panels.persist(h, book, player);
        return 0;
    }

    int onSurface(ocha_session h, ocha_event e) noexcept {
        if (!e->window) {
            gpu.makeCurrent();
            resources.cache.reset(gpu);
            gpu.destroy();
            return 0;
        }
        if (!gpu.attachWindow(e->window, static_cast<u32>(e->width),
                              static_cast<u32>(e->height)))
            return -1;
        draw(h);
        return 0;
    }
    int onFrame(ocha_session h, ocha_event e) noexcept {
        publishPanel(h);
        player.anim.step(e->dt);
        if (!atTitle && panels.panel == Page::Play && !hidden && !player.story.choices &&
            player.story.line)
            player.anim.stepIcon(e->dt);
        syncAudioSettings();
        draw(h);
        return 0;
    }
    int onPause(ocha_session, ocha_event) noexcept {
        audio.setPaused(true);
        return 0;
    }
    int onResume(ocha_session, ocha_event) noexcept {
        audio.setPaused(false);
        return 0;
    }
    int onStop(ocha_session h, ocha_event) noexcept {
        panels.persist(h, book, player);
        return 0;
    }
    int onDown(ocha_session, ocha_event e) noexcept {
        if (panels.beginSliderDrag(scene, e)) {
            syncAudioSettings();
            return 0;
        }
        Node *target = panels.panel == Page::Settings   ? panels.settings
                       : panels.panel == Page::Log      ? panels.backlog
                       : panels.panel == Page::Gallery  ? panels.albumPanel
                       : (panels.panel == Page::Save || panels.panel == Page::Load)
                           ? panels.saves
                       : atTitle ? title
                                 : panels.toolbar;
        scene.pressed = scene.findPressed(target, e);
        if (!scene.pressed && panels.panel == Page::Play && !atTitle)
            scene.pressed = scene.findPressed(currentWindow(), e);
        return 0;
    }
    int onCancel(ocha_session, ocha_event) noexcept {
        panels.endSliderDrag();
        scene.pressed = nullptr;
        return 0;
    }
    int onInput(ocha_session h, ocha_event e) noexcept {
        if (e->phase == OCHA_PHASE_MOVE) {
            if (panels.moveSliderDrag(scene, e)) syncAudioSettings();
            return 0;
        }
        scene.pressed = nullptr;
        return e->phase == OCHA_PHASE_UP ? handleAction(h, e->action) : 0;
    }
    int onBack(ocha_session h, ocha_event) noexcept {
        scene.pressed = nullptr;
        panels.close(h, book, player);
        return 0;
    }
    int onTimer(ocha_session h, ocha_event) noexcept {
        scene.pressed = nullptr;
        if (panels.panel != Page::Play || atTitle || hidden || player.story.choices ||
            (!panels.automatic && !panels.skipping))
            return 0;
        if (!player.advance(book, resources))
            return -1;
        return finishStep(h);
    }
    int onTouch(ocha_session h, ocha_event e) noexcept {
        scene.pressed = nullptr;
        const bool wasDraggingSlider = panels.draggingSlider >= 0;
        if (!wasDraggingSlider) {
            if (const AudioRef *click = resources.lookupAudio("mouse_click_1"))
                audio.playSfx(h, click, false, 0.7f);
        }
        if (panels.panel == Page::Settings) {
            panels.handleSettings(h, book, scene, player, e, atTitle, hidden);
            syncAudioSettings();
            return 0;
        }
        if (panels.panel == Page::Gallery) {
            panels.galleryPanel(h, gpu, resources, book, scene, player, e);
            return 0;
        }
        if (panels.panel == Page::Viewer) {
            panels.close(h, book, player);
            return 0;
        }
        if (panels.panel == Page::Save || panels.panel == Page::Load)
            return panels.savePanel(h, gpu, resources, book, scene, player, e, atTitle, hidden) ? 0
                                                                                                : -1;
        if (panels.panel == Page::Log) {
            panels.logPanel(h, gpu, resources, book, scene, player, e);
            return 0;
        }

        if (atTitle) {
            if (SceneGraph::hit(config, e, 0)) {
                panels.show(h, Page::Settings, panels.settings);
                return 0;
            }
            if (SceneGraph::hit(gallery, e, 0)) {
                panels.show(h, Page::Gallery, panels.albumPanel);
                return 0;
            }
            if (SceneGraph::hit(load, e, 0)) {
                panels.show(h, Page::Load, panels.saves);
                return 0;
            }
            if (!SceneGraph::hit(start, e, 0))
                return 0;
            if (!player.begin(book, resources, false))
                return -1;
            atTitle = 0;
        } else if (hidden) {
            hidden = 0;
            return 0;
        } else if (player.story.choices) {
            int i = 0;
            while (i < player.story.choices && !SceneGraph::hit(choice, e, stride * i))
                ++i;
            if (i == player.story.choices)
                return 0;
            if (!player.choose(book, resources, i))
                return -1;
        } else if (SceneGraph::hit(scene.child(currentWindow(), "CloseButton"), e, 0)) {
            hidden = 1;
            panels.skipping = panels.automatic = false;
            return 0;
        } else if (SceneGraph::hit(scene.child(currentWindow(), "BackLogButton"), e, 0)) {
            panels.show(h, Page::Log, panels.backlog);
            return 0;
        } else if (SceneGraph::hit(PanelController::toggleGraphic(scene, panels.skipBtn), e, 0)) {
            panels.skipping = !panels.skipping;
            panels.automatic = false;
            return 0;
        } else if (SceneGraph::hit(PanelController::toggleGraphic(scene, panels.autoBtn), e, 0)) {
            panels.automatic = !panels.automatic;
            panels.skipping = false;
            return 0;
        } else if (SceneGraph::hit(panels.saveBtn, e, 0)) {
            panels.show(h, Page::Save, panels.saves);
            return 0;
        } else if (SceneGraph::hit(panels.loadBtn, e, 0)) {
            panels.show(h, Page::Load, panels.saves);
            return 0;
        } else if (SceneGraph::hit(panels.qsaveBtn, e, 0)) {
            panels.bank.quick = player.save;
            panels.persist(h, book, player);
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "已快速保存");
            return 0;
        } else if (SceneGraph::hit(panels.qloadBtn, e, 0)) {
            return panels.resumeBookmark(h, book, resources, player, panels.bank.quick, atTitle,
                                         hidden)
                       ? 0
                       : -1;
        } else if (SceneGraph::hit(panels.configBtn, e, 0)) {
            panels.show(h, Page::Settings, panels.settings);
            return 0;
        } else if (panels.automatic || panels.skipping) {
            panels.automatic = panels.skipping = false;
            return 0;
        } else if (!player.advance(book, resources)) {
            return -1;
        }
        return finishStep(h);
    }
};

} // namespace

constexpr ModuleSpec spec{"unity", "Unity", {
    ocha_create_detector("globalgamemanagers", "Unity", ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("unity", OCHA_ENGINE, ocha_register_player<UnityPlugin>)
