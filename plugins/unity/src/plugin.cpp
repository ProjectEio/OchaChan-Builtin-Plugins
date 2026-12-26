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
    SceneGraph scene{};
    PanelController panels{};
    ScenarioPlayer player{panels.bank};

    Node *messages = nullptr;
    Node *choice = nullptr;
    Node *choiceText = nullptr;
    float stride = 0.0f;
    float revealChars = 0.0f;
    const Row *revealLine = nullptr;
    int pressedChoice = -1;

    void reset() noexcept {
        messages = choice = choiceText = nullptr;
        stride = 0.0f;
        revealChars = 0.0f;
        revealLine = nullptr;
        pressedChoice = -1;
        panels = {};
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
        Node *w = windowRoot(player.story.window);
        return w ? w : windowRoot("MessageWindow");
    }

    bool bindScene(ocha_session h) noexcept {
        if (!resources.load(arena, files, project) ||
            !book.load(arena, files, project, resources, lzma, h) || !scene.load(arena, resources))
            return false;
        panels.start = scene.button(nullptr, "OnTapStart");
        if (!panels.start || !panels.start->parent || !panels.start->parent->image ||
            !panels.start->image)
            return false;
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
        if (!text || !text->graphic)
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

    void applySettings() noexcept {
        scene.windowAlpha = panels.bank.sliders[Opacity];
        audio.setVolumes(panels.bank.sliders[Master], panels.bank.sliders[Music],
                         panels.bank.sliders[Sfx], panels.bank.sliders[Voice]);
    }

    int onStart(ocha_session h, ocha_event) noexcept {
        if (!panels.start) return -1;
        ocha::runtime::readerInputs(h);
        scene.useFont(h, resources, messageText(windowRoot("MessageWindow")));
        panels.init(h, resources, book, scene, messages);
        player.audio = &audio;
        player.host = h;
        applySettings();
        if (const AudioRef *titleBgm = resources.lookupAudio("bgm01"))
            audio.playBgm(h, keyHash("bgm01"), titleBgm, 1.0f);
        if (ocha_window(h))
            gpu.attachWindow(ocha_window(h), ocha_view_width(h), ocha_view_height(h));
        publishPanel(h);
        return 0;
    }

    static u32 utf8Length(const char *s) noexcept {
        u32 n = 0;
        if (!s) return 0;
        while (*s) {
            if ((static_cast<u8>(*s) & 0xc0u) != 0x80u) ++n;
            ++s;
        }
        return n;
    }

    static void sliceUtf8(const char *src, u32 maxChars, char *out, u32 limit) noexcept {
        u32 pos = 0, chars = 0;
        while (src && *src && pos + 4 < limit) {
            const u8 c = static_cast<u8>(*src);
            if ((c & 0xc0u) != 0x80u) {
                if (chars >= maxChars) break;
                ++chars;
            }
            out[pos++] = *src++;
        }
        out[pos] = 0;
    }

    float choiceOffsetY(int i) const noexcept {
        if (!choice || player.story.choices <= 0) return 0.0f;
        const float totalH = choice->h + (player.story.choices - 1) * stride;
        const float startY = (560.0f - totalH) * 0.5f;
        return (startY - choice->y) + i * stride;
    }

    void drawStageImage(const Node *stage, const Ref *r, float ox, float oy,
                        u32 tint = 0xffffffffu) noexcept {
        if (!r || !r->width || !r->height) return;
        const float sc = r->scale > 0.0f ? r->scale : 1.0f;
        const float w = static_cast<float>(r->width) * sc;
        const float h = static_cast<float>(r->height) * sc;
        const float cx = stage->x + stage->w * 0.5f + static_cast<float>(r->x) + ox;
        const float cy = stage->y + stage->h * 0.5f - static_cast<float>(r->y) - oy;
        resources.drawImage(gpu, r, cx - w * 0.5f, cy - h * 0.5f, w, h, tint);
    }

    void draw(ocha_session h) noexcept {
#ifdef OCHA_TEST_PBUFFER
        captured = this;
#endif
        if (!gpu.beginFrame())
            return;
        resources.cache.beginFrame();
        Node *title = panels.start->parent;

        if (panels.panel != Page::Play) {
            ocha_notify(h, OCHA_NOTICE_MODAL, "1");
            switch (panels.panel) {
            case Page::Settings:
                panels.drawSettings(h, gpu, resources, scene);
                break;
            case Page::Save:
            case Page::Load:
                panels.savePanel(h, gpu, resources, book, scene, player, nullptr);
                break;
            case Page::Log:
                panels.logPanel(h, gpu, resources, scene, player, nullptr);
                break;
            case Page::Gallery:
                panels.galleryPanel(h, gpu, resources, book, scene, nullptr);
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
        if (panels.playback == Playback::Title) {
            scene.paintTree(h, gpu, resources, title);
            resources.cache.evictUnused(gpu);
            gpu.endFrame();
            return;
        }
        const float camX = player.anim.cameraPan.offsetX + player.anim.cameraShake.offsetX;
        const float camY = player.anim.cameraPan.offsetY + player.anim.cameraShake.offsetY;
        if (player.anim.bgFade.active()) {
            const float p = player.anim.bgFade.progress();
            drawStageImage(title, player.anim.bgFade.prev,
                           player.anim.bgFade.prevX + player.anim.cameraShake.offsetX,
                           player.anim.bgFade.prevY + player.anim.cameraShake.offsetY, 0xffffffffu);
            drawStageImage(title, player.story.background, player.story.bgX + camX,
                           player.story.bgY + camY, withAlpha(0xffffffu, p));
        } else {
            drawStageImage(title, player.story.background, player.story.bgX + camX,
                           player.story.bgY + camY);
        }

        // Draw actors sorted by Utage Layer.Order (Z-order) with scale, X/Y offset, crossfade, and shake.
        int drawOrder[ScenarioPlayer::kCastSize];
        int drawCount = 0;
        for (int i = 0; i < ScenarioPlayer::kCastSize; ++i) {
            if (player.story.cast[i].image || player.anim.actors[i].crossfade.active())
                drawOrder[drawCount++] = i;
        }
        for (int i = 1; i < drawCount; ++i) {
            const int key = drawOrder[i];
            int j = i - 1;
            while (j >= 0 && player.story.cast[drawOrder[j]].order > player.story.cast[key].order) {
                drawOrder[j + 1] = drawOrder[j];
                --j;
            }
            drawOrder[j + 1] = key;
        }
        for (int idx = 0; idx < drawCount; ++idx) {
            const int i = drawOrder[idx];
            const Actor &a = player.story.cast[i];
            const ActorMotion &m = player.anim.actors[i];
            if (m.crossfade.active()) {
                const float p = m.crossfade.progress();
                const Ref *pr = m.crossfade.prev;
                const float psc = (pr->scale > 0.0f ? pr->scale : 1.0f) * m.crossfade.prevScale;
                const float pw = static_cast<float>(pr->width) * psc;
                const float ph = static_cast<float>(pr->height) * psc;
                const float px = title->x + (title->w - pw) * 0.5f + static_cast<float>(pr->x) * m.crossfade.prevScale +
                                 m.crossfade.prevX + m.shake.offsetX + camX;
                const float py = title->y + (title->h - ph) * 0.5f - static_cast<float>(pr->y) * m.crossfade.prevScale -
                                 m.crossfade.prevY - m.shake.offsetY - camY;
                const float prevAlpha = a.image ? m.alpha : m.alpha * (1.0f - p);
                resources.drawImage(gpu, pr, px, py, pw, ph, withAlpha(0xffffffu, prevAlpha));
                if (const Ref *r = a.image) {
                    const float sc = (r->scale > 0.0f ? r->scale : 1.0f) * a.scale;
                    const float w = static_cast<float>(r->width) * sc;
                    const float hh = static_cast<float>(r->height) * sc;
                    const float ax = title->x + (title->w - w) * 0.5f + static_cast<float>(r->x) * a.scale +
                                     a.x + m.offsetX + m.shake.offsetX + camX;
                    const float ay = title->y + (title->h - hh) * 0.5f - static_cast<float>(r->y) * a.scale -
                                     a.y - m.offsetY - m.shake.offsetY - camY;
                    resources.drawImage(gpu, r, ax, ay, w, hh, withAlpha(0xffffffu, m.alpha * p));
                }
            } else if (const Ref *r = a.image) {
                const float sc = (r->scale > 0.0f ? r->scale : 1.0f) * a.scale;
                const float w = static_cast<float>(r->width) * sc;
                const float hh = static_cast<float>(r->height) * sc;
                const float ax = title->x + (title->w - w) * 0.5f + static_cast<float>(r->x) * a.scale +
                                 a.x + m.offsetX + m.shake.offsetX + camX;
                const float ay = title->y + (title->h - hh) * 0.5f - static_cast<float>(r->y) * a.scale -
                                 a.y - m.offsetY - m.shake.offsetY - camY;
                resources.drawImage(gpu, r, ax, ay, w, hh, withAlpha(0xffffffu, m.alpha));
            }
        }
        if (player.anim.eventFade.active()) {
            const float p = player.anim.eventFade.progress();
            drawStageImage(title, player.anim.eventFade.prev,
                           player.anim.eventFade.prevX + player.anim.cameraShake.offsetX,
                           player.anim.eventFade.prevY + player.anim.cameraShake.offsetY, 0xffffffffu);
            drawStageImage(title, player.story.event, player.story.eventX + camX,
                           player.story.eventY + camY, withAlpha(0xffffffu, p));
        } else {
            drawStageImage(title, player.story.event, player.story.eventX + camX,
                           player.story.eventY + camY);
        }
        if (player.anim.screenFade.currentAlpha > 0.001f) {
            const int blinds = player.anim.screenFade.blinds;
            if (blinds > 1 && player.anim.screenFade.active()) {
                const float bandH = title->h / static_cast<float>(blinds);
                const float fillH = bandH * player.anim.screenFade.currentAlpha;
                const u32 solid = 0xff000000u | (player.anim.screenFade.rgb & 0x00ffffffu);
                for (int b = 0; b < blinds; ++b) {
                    gpu.drawColorRect(title->x, title->y + b * bandH, title->w, fillH + 0.5f, solid);
                }
            } else {
                gpu.drawColorRect(title->x, title->y, title->w, title->h,
                                  player.anim.screenFade.overlayArgb());
            }
        }
        if (panels.playback == Playback::Hidden)
            ocha_notify(h, OCHA_NOTICE_MODAL, "1");
        const bool cueBlocking = player.story.pausedForCue || player.story.waitingInput;
        const bool visible = panels.playback != Playback::Hidden && !cueBlocking;
        Node *root = visible && !player.story.choices ? currentWindow() : nullptr;
        if (player.story.line && player.story.line != revealLine) {
            revealLine = player.story.line;
            revealChars = 1e6f;
        }
        const char *fullLine = (root && player.story.line) ? player.story.line->text : nullptr;
        char plainBuf[2048];
        const char *plainLine = fullLine ? SceneGraph::plainText(fullLine, plainBuf, sizeof(plainBuf)) : nullptr;
        const u32 totalChars = plainLine ? utf8Length(plainLine) : 0u;
        const bool typing = root && totalChars > 0 && revealChars < static_cast<float>(totalChars);
        ocha_request_frames(h, player.anim.active() || typing || root);
        if (visible) {
            if (player.story.choices) {
                for (int i = 0; i < player.story.choices; ++i) {
                    const float dy = choiceOffsetY(i);
                    Node *savedPressed = scene.pressed;
                    scene.pressed = (pressedChoice == i) ? choice : nullptr;
                    scene.paintNode(gpu, resources, choice, dy);
                    scene.pressed = savedPressed;
                    scene.paintText(h, choiceText, book.rows[player.story.pc + i].text, dy);
                }
            } else {
                if (panels.advancing() && !typing) {
                    char time[16]{};
                    const u32 ms =
                        panels.playback == Playback::Skip
                            ? 80u
                            : static_cast<u32>(4500.0f - panels.bank.sliders[AutoSpeed] * 3800.0f);
                    ocha_notify(h, OCHA_NOTICE_TIMER, formatUint(ms, time + sizeof(time)));
                }
                if (root) {
                    scene.paintNode(gpu, resources,
                                    scene.child(scene.child(root, "MessageWindowCanvas"), "Image"),
                                    0);
                    scene.paintNode(gpu, resources, scene.child(root, "BackLogButton"), 0);
                    scene.paintNode(gpu, resources, scene.child(root, "CloseButton"), 0);
                    Node *text = messageText(root);
                    scene.paintText(
                        h,
                        scene.child(scene.child(scene.child(root, "MessageTexts"), "Name"),
                                    "NameText"),
                        player.story.speaker, 0);
                    if (typing && plainLine) {
                        char partial[2048];
                        sliceUtf8(plainLine, static_cast<u32>(revealChars), partial, sizeof(partial));
                        scene.paintText(h, text, partial, 0);
                    } else {
                        scene.paintText(h, text, fullLine, 0);
                        Node *icon = scene.child(scene.child(text, "IconRoot"), "IconBrPage");
                        if (icon && icon->image && text && text->graphic && plainLine && *plainLine) {
                            const float fontScale = text->scaleY > 0.0f ? text->scaleY : 1.0f;
                            const float drawSize = static_cast<float>(le(text->graphic->data + 100)) * fontScale;
                            const TextMeasure tm = scene.fontMetrics.measure(plainLine, drawSize, text->w, 1.30f);
                            const float lineH = drawSize * scene.fontMetrics.emLineRatio;
                            float starX = text->x + tm.endX + 6.0f;
                            float starY = text->y + tm.endY + (lineH - icon->h) * 0.5f;
                            if (starX + icon->w > text->x + text->w + 16.0f)
                                starX = text->x + text->w - icon->w;
                            resources.drawImage(gpu, icon->image, starX, starY, icon->w, icon->h,
                                                withAlpha(0xffffffu, player.anim.iconAlpha()));
                        } else {
                            scene.paintNode(gpu, resources, icon, 0.0f, player.anim.iconAlpha());
                        }
                    }
                    panels.drawToolbar(h, gpu, resources, scene);
                }
            }
        }
        resources.cache.evictUnused(gpu);
        gpu.endFrame();
    }

    enum { Gallery = OCHA_ACT_USER, SliderBase = 110, ToggleBase = 120, ChoiceBase = 130 };

    void publishPanel(ocha_session h) noexcept {
        if (panels.panel == Page::Settings) {
            static const char *const labels[] = {"窗口不透明度", "文字速度", "自动播放速度",
                                                 "主音量", "音乐", "音效", "语音"};
            static const char *const toggles[] = {"全屏", "跳过未读", "选项处停止快进"};
            OchaControl controls[SliderCount + 5];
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
            controls[count++] = gpu.fillModeControl();
            ocha_ui(h, controls, count);
        } else if (panels.panel != Page::Play) {
            ocha_ui(h, {ocha_button(OCHA_ACT_BACK, "返回"), gpu.fillModeControl()});
        } else if (panels.playback == Playback::Title) {
            OchaControl controls[5];
            unsigned count = 0;
            controls[count++] = ocha_button(OCHA_ACT_CONFIRM, "开始游戏");
            if (panels.load) controls[count++] = ocha_button(OCHA_ACT_LOAD, "读取存档");
            if (panels.config) controls[count++] = ocha_button(OCHA_ACT_CONFIG, "设置");
            if (panels.gallery) controls[count++] = ocha_button(Gallery, "鉴赏");
            controls[count++] = gpu.fillModeControl();
            ocha_ui(h, controls, count);
        } else if (panels.playback == Playback::Hidden) {
            ocha_ui(h, {ocha_button(OCHA_ACT_HIDE_UI, "显示界面"), gpu.fillModeControl()});
        } else if (player.story.choices) {
            OchaControl choices[OCHA_MAX_CONTROLS];
            unsigned n = 0;
            for (int i = 0; i < player.story.choices && n + 1 < OCHA_MAX_CONTROLS; ++i) {
                auto *text = book.rows[player.story.pc + i].text;
                if (text && *text) choices[n++] = ocha_button(ChoiceBase + i, text);
            }
            choices[n++] = gpu.fillModeControl();
            ocha_ui(h, choices, n);
        } else {
            ocha_ui(h, {ocha_button(OCHA_ACT_CONFIRM, "继续"), ocha_button(OCHA_ACT_LOG, "回看"),
                        ocha_button(OCHA_ACT_AUTO, "自动"), ocha_button(OCHA_ACT_SKIP, "快进"),
                        ocha_button(OCHA_ACT_SAVE, "保存"), ocha_button(OCHA_ACT_LOAD, "读取"),
                        ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读"),
                        ocha_button(OCHA_ACT_CONFIG, "设置"), ocha_button(OCHA_ACT_HIDE_UI, "隐藏界面"),
                        gpu.fillModeControl()});
        }
    }

    int onConfig(ocha_session h, ocha_event e) noexcept {
        if (gpu.handleFillConfig(e->action, e->value)) {
            publishPanel(h);
            draw(h);
            return 0;
        }
        if (panels.panel != Page::Settings) return 0;
        if (e->action >= SliderBase && e->action < SliderBase + int(SliderCount)) {
            panels.bank.sliders[e->action - SliderBase] = float(e->value) / 100;
            applySettings();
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
            panels.inGame() && panels.playback != Playback::Hidden) {
            if (!player.choose(book, resources, action - ChoiceBase)) return -1;
            return finishStep(h);
        }
        switch (action) {
        case Gallery:
            if (panels.playback == Playback::Title && panels.gallery)
                panels.show(h, Page::Gallery);
            break;
        case OCHA_ACT_BACK:
            if (panels.panel == Page::Play && panels.playback == Playback::Hidden)
                panels.playback = Playback::Manual;
            else
                panels.close(h);
            break;
        case OCHA_ACT_HIDE_UI:
            panels.toggle(Playback::Hidden);
            break;
        case OCHA_ACT_AUTO:
            panels.toggle(Playback::Auto);
            break;
        case OCHA_ACT_SKIP:
            panels.toggle(Playback::Skip);
            break;
        case OCHA_ACT_LOG:
            if (panels.inGame()) panels.show(h, Page::Log);
            break;
        case OCHA_ACT_SAVE:
            if (panels.inGame()) panels.show(h, Page::Save);
            break;
        case OCHA_ACT_LOAD:
            panels.show(h, Page::Load);
            break;
        case OCHA_ACT_QSAVE:
            if (!panels.inGame()) return 0;
            panels.bank.quick = panels.bank.latest;
            panels.persist(h);
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "已快速保存");
            break;
        case OCHA_ACT_QLOAD:
            if (!panels.inGame()) return 0;
            return panels.resumeBookmark(h, book, resources, player, panels.bank.quick) ? 0 : -1;
        case OCHA_ACT_CONFIG:
            panels.show(h, Page::Settings);
            break;
        case OCHA_ACT_CONFIRM:
            if (panels.panel != Page::Play) return 0;
            if (panels.playback == Playback::Title) {
                if (!player.begin(book, resources)) return -1;
                panels.playback = Playback::Manual;
                return finishStep(h);
            }
            if (player.story.choices) return 0;
            if (panels.playback != Playback::Manual) {
                panels.playback = Playback::Manual;
                return 0;
            }
            if (player.story.pausedForCue || player.story.waitingInput) {
                return player.advance(book, resources, false) ? finishStep(h) : -1;
            }
            if (player.story.line) {
                char tmp[2048];
                const u32 total = utf8Length(SceneGraph::plainText(player.story.line->text, tmp, sizeof(tmp)));
                if (revealChars < static_cast<float>(total)) {
                    revealChars = static_cast<float>(total);
                    return 0;
                }
            }
            return player.advance(book, resources) ? finishStep(h) : -1;
        }
        return 0;
    }

    int finishStep(ocha_session h) noexcept {
        if (player.story.ended) {
            panels.playback = Playback::Title;
            audio.stopSfx();
            audio.stopVoice();
            if (const AudioRef *titleBgm = resources.lookupAudio("bgm01"))
                audio.playBgm(h, keyHash("bgm01"), titleBgm, 1.0f, 0.6f);
            return 0;
        }
        if (player.story.line != revealLine) {
            revealLine = player.story.line;
            if (panels.playback == Playback::Skip || panels.bank.sliders[Speed] >= 0.98f)
                revealChars = 1e6f;
            else
                revealChars = 0.0f;
        }
        if (player.story.choices &&
            (panels.playback == Playback::Auto || (panels.bank.toggles & 4u)))
            panels.playback = Playback::Manual;
        if (!player.story.pausedForCue && !player.story.waitingInput) {
            panels.recordLatest(book, player);
            panels.persist(h);
        }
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
        if (panels.inGame() && player.story.pausedForCue &&
            !player.anim.screenFade.active() && player.anim.waitLeft <= 0.0f) {
            const bool allowCues = panels.playback != Playback::Skip;
            if (player.advance(book, resources, allowCues, false))
                finishStep(h);
        }
        if (panels.inGame() && panels.playback != Playback::Hidden &&
            !player.story.choices && !player.story.pausedForCue && !player.story.waitingInput &&
            player.story.line) {
            if (panels.playback == Playback::Skip || panels.bank.sliders[Speed] >= 0.98f) {
                revealChars = 1e6f;
            } else {
                const float cps = 16.0f + panels.bank.sliders[Speed] * 84.0f;
                const float dt = e->dt > 0.0f ? (e->dt < 0.1f ? e->dt : 0.1f) : 0.0f;
                revealChars += cps * dt;
            }
            player.anim.stepIcon(e->dt);
        }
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
        panels.persist(h);
        return 0;
    }
    int onDown(ocha_session, ocha_event e) noexcept {
        pressedChoice = -1;
        if (panels.beginSliderDrag(scene, e)) {
            applySettings();
            return 0;
        }
        if (panels.beginLogDrag(scene, e))
            return 0;
        scene.pressed = scene.findPressed(panels.rootFor(panels.panel), e);
        if (!scene.pressed && panels.inGame()) {
            if (player.story.choices) {
                for (int i = 0; i < player.story.choices; ++i) {
                    if (SceneGraph::hit(choice, e, choiceOffsetY(i))) {
                        pressedChoice = i;
                        break;
                    }
                }
            } else {
                scene.pressed = scene.findPressed(currentWindow(), e);
            }
        }
        return 0;
    }
    int onCancel(ocha_session, ocha_event) noexcept {
        panels.endSliderDrag();
        panels.endLogDrag();
        pressedChoice = -1;
        scene.pressed = nullptr;
        return 0;
    }
    int onInput(ocha_session h, ocha_event e) noexcept {
        if (e->phase == OCHA_PHASE_MOVE) {
            if (panels.moveSliderDrag(scene, e)) applySettings();
            else panels.moveLogDrag(scene, player, e);
            return 0;
        }
        pressedChoice = -1;
        scene.pressed = nullptr;
        return e->phase == OCHA_PHASE_UP ? handleAction(h, e->action) : 0;
    }
    int onBack(ocha_session h, ocha_event) noexcept {
        scene.pressed = nullptr;
        if (panels.panel == Page::Play && panels.playback == Playback::Hidden)
            panels.playback = Playback::Manual;
        else
            panels.close(h);
        return 0;
    }
    int onTimer(ocha_session h, ocha_event) noexcept {
        scene.pressed = nullptr;
        if (!panels.advancing() || player.story.choices) return 0;
        const bool allowCues = panels.playback != Playback::Skip;
        return player.advance(book, resources, allowCues) ? finishStep(h) : -1;
    }

    int tappedAction(ocha_event e) const noexcept {
        auto hit = [e](Node *node) { return SceneGraph::hit(node, e, 0); };
        if (panels.playback == Playback::Title) {
            if (hit(panels.config)) return OCHA_ACT_CONFIG;
            if (hit(panels.gallery)) return Gallery;
            if (hit(panels.load)) return OCHA_ACT_LOAD;
            return hit(panels.start) ? OCHA_ACT_CONFIRM : OCHA_ACT_NONE;
        }
        if (panels.playback == Playback::Hidden) return OCHA_ACT_HIDE_UI;
        if (player.story.choices) {
            for (int i = 0; i < player.story.choices; ++i)
                if (SceneGraph::hit(choice, e, choiceOffsetY(i))) return ChoiceBase + i;
            return OCHA_ACT_NONE;
        }
        Node *root = currentWindow();
        if (hit(scene.child(root, "CloseButton"))) return OCHA_ACT_HIDE_UI;
        if (hit(scene.child(root, "BackLogButton"))) return OCHA_ACT_LOG;
        if (hit(PanelController::toggleGraphic(scene, panels.skipBtn))) return OCHA_ACT_SKIP;
        if (hit(PanelController::toggleGraphic(scene, panels.autoBtn))) return OCHA_ACT_AUTO;
        if (hit(panels.saveBtn)) return OCHA_ACT_SAVE;
        if (hit(panels.loadBtn)) return OCHA_ACT_LOAD;
        if (hit(panels.qsaveBtn)) return OCHA_ACT_QSAVE;
        if (hit(panels.qloadBtn)) return OCHA_ACT_QLOAD;
        if (hit(panels.configBtn)) return OCHA_ACT_CONFIG;
        return OCHA_ACT_CONFIRM;
    }

    int onTouch(ocha_session h, ocha_event e) noexcept {
        pressedChoice = -1;
        scene.pressed = nullptr;
        panels.endLogDrag();
        if (panels.draggingSlider < 0 && !panels.logDragged) {
            if (const AudioRef *click = resources.lookupAudio("mouse_click_1"))
                audio.playSfx(h, click, false, 0.7f);
        }
        switch (panels.panel) {
        case Page::Play:
            return handleAction(h, tappedAction(e));
        case Page::Settings:
            panels.handleSettings(h, scene, e, &audio, &resources);
            applySettings();
            break;
        case Page::Gallery:
            panels.galleryPanel(h, gpu, resources, book, scene, e);
            break;
        case Page::Viewer:
            panels.advanceViewer(h, book);
            break;
        case Page::Save:
        case Page::Load:
            return panels.savePanel(h, gpu, resources, book, scene, player, e) ? 0 : -1;
        case Page::Log:
            panels.logPanel(h, gpu, resources, scene, player, e);
            break;
        }
        return 0;
    }
};

} // namespace

constexpr ModuleSpec spec{"unity", "Unity", {
    ocha_create_detector("globalgamemanagers", "Unity", ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("unity", OCHA_ENGINE, ocha_register_player<UnityPlugin>)
