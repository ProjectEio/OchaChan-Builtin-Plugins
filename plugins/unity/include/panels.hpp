#pragma once
#include "scenario.hpp"
#include "scene.hpp"
#include <cstdio>
#include <ctime>

namespace ocha::unity {

enum class Page { Play, Settings, Save, Load, Gallery, Viewer, Log };
enum class Playback { Title, Manual, Hidden, Auto, Skip };

struct GridView {
    Node *item = nullptr;
    Node *arrows = nullptr;
    float x = 0, y = 0, w = 0, h = 0, dx = 0, dy = 0;
    int cols = 0, rows = 0;
};

struct PanelController {
    static constexpr const char *kSliderNames[SliderCount] = {
        "Slider-MessageWindowTransparency",
        "Slider-MessageSpeed",
        "Slider-AutoBrPageSpeed",
        "Slider-MasterVolume",
        "Slider-BgmVolume",
        "Slider-SeVolume",
        "Slider-VoiceVolume",
    };
    static constexpr const char *kToggleNames[5] = {
        "Toggle-FullScreen",      "Toggle-SkipUnread",  "Toggle-StopSkipInSelection",
        "Toggle-StopOnNextVoice", "Toggle-StopOnClick",
    };

    Bank bank{};
    Page panel = Page::Play;
    int page = 0;
    int viewIndex = 0;
    u32 viewGroup = 0;
    int viewSubIndex = 0;
    int historyTop = 0;
    Playback playback = Playback::Title;
    bool logDragging = false;
    bool logDragged = false;
    float logDragStartY = 0.0f;
    int logDragStartTop = 0;

    Node *start = nullptr;
    Node *load = nullptr;
    Node *config = nullptr;
    Node *gallery = nullptr;
    Node *settings = nullptr;
    Node *saves = nullptr;
    Node *albumPanel = nullptr;
    Node *backlog = nullptr;
    Node *toolbar = nullptr;
    Node *logItem = nullptr;
    Node *sliders[SliderCount]{};
    Node *toggles[5]{};
    Node *autoBtn = nullptr;
    Node *skipBtn = nullptr;
    Node *saveBtn = nullptr;
    Node *loadBtn = nullptr;
    Node *qsaveBtn = nullptr;
    Node *qloadBtn = nullptr;
    Node *configBtn = nullptr;

    int draggingSlider = -1;

    bool inGame() const noexcept { return panel == Page::Play && playback != Playback::Title; }

    bool advancing() const noexcept {
        return playback == Playback::Auto || playback == Playback::Skip;
    }

    void toggle(Playback next) noexcept {
        if (inGame()) playback = playback == next ? Playback::Manual : next;
    }

    void applyDefaults() noexcept {
        for (int i = 0; i < SliderCount; ++i)
            bank.sliders[i] = 1.0f;
        bank.sliders[Speed] = bank.sliders[AutoSpeed] = 0.5f;
        bank.toggles = (1u << 2) | (1u << 3);
    }

    void persist(ocha_session h) const noexcept {
        if (!writeSaveFile(ocha_save_dir(h), "unity", &bank, sizeof(bank)))
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "无法保存进度");
    }

    void init(ocha_session h, const ResourceTable &res, const ScriptBook &book, SceneGraph &scene,
              Node *messages) noexcept {
        Node *title = start->parent;
        title->active = 1;
        load = scene.button(title, "OnTapLoad");
        config = scene.button(title, "OnTapConfig");
        gallery = scene.button(title, "OnTapGallery");
        settings = scene.child(title->parent, "Config");
        saves = scene.child(title->parent, "SaveLoad");
        albumPanel = scene.child(title->parent, "Gallery");
        backlog = scene.child(messages->parent, "BackLog");
        toolbar = scene.child(scene.child(title->parent, "MainGame"), "Buttons");
        if (toolbar) {
            autoBtn = scene.button(toolbar, "OnTapAuto");
            skipBtn = scene.button(toolbar, "OnTapSkip");
            saveBtn = scene.button(toolbar, "OnTapSave");
            loadBtn = scene.button(toolbar, "OnTapLoad");
            qsaveBtn = scene.button(toolbar, "OnTapQSave");
            qloadBtn = scene.button(toolbar, "OnTapQLoad");
            configBtn = scene.button(toolbar, "OnTapConfig");
        }
        Node *list = scene.child(backlog, "ListView");
        Object *tmpl = SceneGraph::behaviour(list, 80);
        if (tmpl && le(tmpl->data + 36)) {
            const u32 go = le(tmpl->data + 40);
            for (u32 i = 0; i < scene.count; ++i) {
                if (scene.nodes[i].source == &res.shared && scene.nodes[i].owner->id == go) {
                    logItem = scene.nodes + i;
                    break;
                }
            }
        }
        for (int i = 0; i < SliderCount; ++i)
            sliders[i] = scene.find(kSliderNames[i]);
        for (int i = 0; i < 5; ++i)
            toggles[i] = scene.find(kToggleNames[i]);
        const bool loaded = loadSaveFile(ocha_save_dir(h), "unity", &bank, sizeof(bank)) &&
                            bank.magic == Bank::kMagic && bank.version == book.checksum;
        if (!loaded) {
            bank = {};
            bank.magic = Bank::kMagic;
            bank.version = book.checksum;
            applyDefaults();
        } else {
            bool valid = (bank.toggles & 24u) == 8u || (bank.toggles & 24u) == 16u;
            for (float value : bank.sliders)
                valid = valid && value >= 0.0f && value <= 1.0f;
            if (!valid)
                applyDefaults();
        }
        if (bank.toggles & 1u)
            ocha_notify(h, OCHA_NOTICE_FULLSCREEN, "1");
    }

    static u64 nowEpoch() noexcept {
        const std::time_t t = std::time(nullptr);
        return t > 0 ? static_cast<u64>(t) : 0ull;
    }

    static void formatTimestamp(u64 epoch, char *out, size_t limit) noexcept {
        if (!epoch || limit < 18) {
            if (limit) out[0] = 0;
            return;
        }
        const std::time_t tt = static_cast<std::time_t>(epoch);
        std::tm lt{};
#ifdef _WIN32
        localtime_s(&lt, &tt);
#else
        localtime_r(&tt, &lt);
#endif
        std::snprintf(out, limit, "%04d/%02d/%02d %02d:%02d",
                      lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    }

    static void clipPreviewText(const char *src, char *out, size_t limit, u32 maxChars = 34) noexcept {
        if (!src || !*src || limit < 8) {
            if (limit) out[0] = 0;
            return;
        }
        size_t pos = 0;
        u32 chars = 0;
        const char *p = src;
        while (*p && pos + 8 < limit) {
            if (*p == '\n' || *p == '\r') {
                ++p;
                continue;
            }
            const u8 c = static_cast<u8>(*p);
            if ((c & 0xc0u) != 0x80u) {
                if (chars >= maxChars) {
                    out[pos++] = static_cast<char>(0xe2);
                    out[pos++] = static_cast<char>(0x80);
                    out[pos++] = static_cast<char>(0xa6);
                    break;
                }
                ++chars;
            }
            out[pos++] = *p++;
        }
        out[pos] = 0;
    }

    void recordLatest(const ScriptBook &book, const ScenarioPlayer &player) noexcept {
        bank.latest = player.bookmark(book);
        const Ref *image = player.story.event ? player.story.event : player.story.background;
        bank.latestPreview = image ? Bank::Preview{image->name, image->variant} : Bank::Preview{};
        bank.latestTime = nowEpoch();
    }

    static bool validBookmark(const ScriptBook &book, Bookmark b) noexcept {
        return b.version == book.checksum && b.line > 0 && b.line <= book.rowCount;
    }

    static Node *toggleGraphic(const SceneGraph &scene, Node *n) noexcept {
        Node *bg = scene.child(n, "Background");
        return bg ? bg : n;
    }

    static void setCheckmark(const SceneGraph &scene, Node *n, bool enabled) noexcept {
        if (Node *mark = scene.child(toggleGraphic(scene, n), "Checkmark"))
            mark->active = enabled ? 1 : 0;
    }

    Node *rootFor(Page target) const noexcept {
        switch (target) {
        case Page::Play: return playback == Playback::Title ? start->parent : toolbar;
        case Page::Settings: return settings;
        case Page::Log: return backlog;
        case Page::Gallery: return albumPanel;
        case Page::Save:
        case Page::Load: return saves;
        case Page::Viewer: return nullptr;
        }
        return nullptr;
    }

    void show(ocha_session h, Page next) noexcept {
        Node *root = rootFor(next);
        if (!root) {
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "场景缺少对应面板");
            return;
        }
        panel = next;
        page = historyTop = 0;
        draggingSlider = -1;
        if (advancing()) playback = Playback::Manual;
        root->active = 1;
    }

    void close(ocha_session h) noexcept {
        draggingSlider = -1;
        if (panel == Page::Settings)
            persist(h);
        panel = (panel == Page::Viewer) ? Page::Gallery : Page::Play;
    }

    bool resumeBookmark(ocha_session h, const ScriptBook &book, const ResourceTable &res,
                        ScenarioPlayer &player, Bookmark b) noexcept {
        if (!validBookmark(book, b)) {
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "没有可读取的进度");
            return true;
        }
        if (!player.restore(book, res, b))
            return false;
        playback = Playback::Manual;
        panel = Page::Play;
        recordLatest(book, player);
        persist(h);
        return true;
    }

    static float clamp01(float v) noexcept {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    static bool hitSlider(const Node *n, ocha_event e, float padY = 18.0f) noexcept {
        return n && n->active && n->w > 0 && e->x >= n->x - 12.0f && e->x <= n->x + n->w + 12.0f &&
               e->y >= n->y - padY && e->y <= n->y + n->h + padY;
    }

    void updateSlider(int idx, float ex, SceneGraph &scene) noexcept {
        const Node *track = sliders[idx];
        const Node *area = scene.child(sliders[idx], "Handle Area");
        if (area && area->w > 0) track = area;
        bank.sliders[idx] = clamp01((ex - track->x) / track->w);
    }

    bool beginSliderDrag(SceneGraph &scene, ocha_event e) noexcept {
        draggingSlider = -1;
        if (panel != Page::Settings)
            return false;
        for (int i = 0; i < SliderCount; ++i) {
            if (hitSlider(sliders[i], e)) {
                draggingSlider = i;
                updateSlider(i, e->x, scene);
                return true;
            }
        }
        return false;
    }

    bool moveSliderDrag(SceneGraph &scene, ocha_event e) noexcept {
        if (draggingSlider < 0) return false;
        updateSlider(draggingSlider, e->x, scene);
        return true;
    }

    void endSliderDrag() noexcept {
        draggingSlider = -1;
    }

    bool beginLogDrag(const SceneGraph &scene, ocha_event e) noexcept {
        logDragging = logDragged = false;
        if (panel != Page::Log) return false;
        Node *list = scene.child(backlog, "ListView");
        if (!SceneGraph::hit(list, e, 0)) return false;
        logDragging = true;
        logDragStartY = e->y;
        logDragStartTop = historyTop;
        return true;
    }

    bool moveLogDrag(const SceneGraph &scene, const ScenarioPlayer &player, ocha_event e) noexcept {
        if (!logDragging || panel != Page::Log) return false;
        Node *list = scene.child(backlog, "ListView");
        if (!list || !logItem) return false;
        SceneGraph::place(logItem, list);
        Object *layout = SceneGraph::behaviour(scene.child(list, "Content"), 56);
        const float step = logItem->h + (layout ? real(layout->data + 40) : 0.0f);
        if (!(step > 0.0f)) return false;
        const float usableH = list->h > 54.0f ? (list->h - 54.0f) : list->h;
        const int count = static_cast<int>(usableH / step);
        const int total = player.historyCount < ScenarioPlayer::kLogSize
                              ? static_cast<int>(player.historyCount)
                              : ScenarioPlayer::kLogSize;
        const int maxTop = total > count ? (total - count) : 0;
        const float dy = e->y - logDragStartY;
        if (dy > 14.0f || dy < -14.0f) logDragged = true;
        int nextTop = logDragStartTop + static_cast<int>(dy / (step * 0.65f));
        if (nextTop < 0) nextTop = 0;
        if (nextTop > maxTop) nextTop = maxTop;
        historyTop = nextTop;
        return true;
    }

    void endLogDrag() noexcept {
        logDragging = false;
    }

    void drawSettings(ocha_session h, GpuRenderer &gpu, ResourceTable &res,
                      SceneGraph &scene) const noexcept {
        for (int i = 0; i < SliderCount; ++i) {
            Node *n = sliders[i];
            if (!n)
                continue;
            const float v = clamp01(bank.sliders[i]);
            SceneGraph::layoutChildren(n);
            Node *handle = scene.child(scene.child(n, "Handle Area"), "handle");
            float handleCenterX = 0.0f;
            if (handle) {
                const float areaX = handle->parent->x;
                const float areaW = handle->parent->w;
                handleCenterX = areaX + v * areaW;
                handle->x = handleCenterX - handle->w * 0.5f;
            }
            if (Node *fill = scene.child(scene.child(n, "Fill Area"), "Fill")) {
                if (handle) {
                    const float maxW = fill->w;
                    float fw = handleCenterX - fill->x;
                    if (fw < 0.0f) fw = 0.0f;
                    if (fw > maxW) fw = maxW;
                    fill->w = fw;
                } else {
                    fill->w *= v;
                }
            }
        }
        for (int i = 0; i < 5; ++i)
            setCheckmark(scene, toggles[i], (bank.toggles & (1u << i)) != 0);
        scene.paintTree(h, gpu, res, settings);
    }

    void handleSettings(ocha_session h, SceneGraph &scene, ocha_event e,
                        AudioEngine *audio = nullptr, const ResourceTable *res = nullptr) noexcept {
        if (draggingSlider >= 0) {
            updateSlider(draggingSlider, e->x, scene);
            endSliderDrag();
            return;
        }
        Node *buttons = scene.child(settings, "Buttons");
        if (SceneGraph::hit(scene.child(buttons, "Button-Back"), e, 0)) {
            close(h);
        } else if (SceneGraph::hit(scene.child(buttons, "Button-BackTitle"), e, 0)) {
            close(h);
            playback = Playback::Title;
            if (audio) {
                audio->stopSfx();
                audio->stopVoice();
                if (res) {
                    if (const AudioRef *titleBgm = res->lookupAudio("bgm01"))
                        audio->playBgm(h, keyHash("bgm01"), titleBgm, 1.0f, 0.4f);
                }
            }
        } else if (SceneGraph::hit(scene.child(buttons, "Button-DefaultAll"), e, 0)) {
            applyDefaults();
            ocha_notify(h, OCHA_NOTICE_FULLSCREEN, "0");
        } else {
            for (int i = 0; i < SliderCount; ++i) {
                if (hitSlider(sliders[i], e)) {
                    updateSlider(i, e->x, scene);
                    break;
                }
            }
            for (int i = 0; i < 5; ++i) {
                if (SceneGraph::hit(toggleGraphic(scene, toggles[i]), e, 0)) {
                    if (i >= 3)
                        bank.toggles = (bank.toggles & ~24u) | (1u << i);
                    else
                        bank.toggles ^= (1u << i);
                    if (i == 0)
                        ocha_notify(h, OCHA_NOTICE_FULLSCREEN, (bank.toggles & 1u) ? "1" : "0");
                    break;
                }
            }
        }
    }

    static int gridLayout(const SceneGraph &scene, Node *container, const char *name,
                          GridView &g) noexcept {
        Node *pageRoot = scene.child(container, "GridPage");
        Node *gridNode = scene.child(pageRoot, "Grid");
        Object *layout = SceneGraph::behaviour(gridNode, 84);
        g.item = scene.child(gridNode, name);
        g.arrows = scene.child(pageRoot, "PageCarousels");
        if (!layout || !g.item)
            return 0;
        const u8 *b = layout->data;
        const float left = static_cast<float>(le(b + 32));
        const float top = static_cast<float>(le(b + 40));
        const float w = gridNode->w - left - static_cast<float>(le(b + 36));
        const float h = gridNode->h - top - static_cast<float>(le(b + 44));
        g.w = real(b + 60);
        g.h = real(b + 64);
        g.dx = g.w + real(b + 68);
        g.dy = g.h + real(b + 72);
        if (!(g.dx >= 1.0f && g.dy >= 1.0f && w > 0 && h > 0 && w < 16384 && h < 16384))
            return 0;
        g.cols = static_cast<int>((w + real(b + 68)) / g.dx);
        g.rows = static_cast<int>((h + real(b + 72)) / g.dy);
        if (le(b + 76) == 1)
            g.cols = static_cast<int>(le(b + 80));
        if (le(b + 76) == 2)
            g.rows = static_cast<int>(le(b + 80));
        if (g.cols < 1 || g.rows < 1 || g.cols > 32 || g.rows > 32)
            return 0;
        const int align = static_cast<int>(le(b + 48));
        g.x = gridNode->x + left + (w - g.w - (g.cols - 1) * g.dx) * (align % 3) * 0.5f;
        g.y = gridNode->y + top + (h - g.h - (g.rows - 1) * g.dy) * (align / 3) * 0.5f;
        return g.cols * g.rows;
    }

    static void placeCell(GridView &g, int i) noexcept {
        Node *n = g.item;
        n->x = g.x + (i % g.cols) * g.dx;
        n->y = g.y + (i / g.cols) * g.dy;
        n->w = g.w;
        n->h = g.h;
        SceneGraph::layoutChildren(n);
    }

    static void paintNumber(ocha_session h, const SceneGraph &scene, Node *label, u32 value) noexcept {
        char buf[16]{};
        scene.paintText(h, label, formatUint(value, buf + sizeof(buf)), 0);
    }

    bool carousel(GpuRenderer &gpu, ResourceTable &res, const SceneGraph &scene, Node *arrows, int pages,
                  ocha_event e) noexcept {
        Node *group = scene.child(arrows, "Carousels");
        Node *dot = scene.child(group, "CarouselButton");
        if (!dot || !group->active || pages < 1)
            return false;
        Object *layout = SceneGraph::behaviour(group, 56);
        float stride = dot->w + (layout ? real(layout->data + 40) : 0.0f);
        float center = group->x + group->w * 0.5f;
        Node *leftBtn = scene.child(arrows, "ShiftLeft");
        Node *rightBtn = scene.child(arrows, "ShiftRight");
        const float origW = dot->w, origH = dot->h, origY = dot->y;
        const float drawSize = (dot->image && dot->image->width > 0 && dot->image->width < dot->w)
                                   ? static_cast<float>(dot->image->width)
                                   : dot->w;
        if (leftBtn && rightBtn && rightBtn->x > leftBtn->x + leftBtn->w + 32.0f) {
            const float avail = (rightBtn->x - 14.0f) - (leftBtn->x + leftBtn->w + 14.0f);
            center = (leftBtn->x + leftBtn->w + rightBtn->x) * 0.5f;
            if (pages * stride > avail)
                stride = avail / static_cast<float>(pages);
        }
        dot->w = drawSize;
        dot->h = drawSize;
        dot->y = origY + (origH - drawSize) * 0.5f;
        bool hitAny = false;
        for (int i = 0; i < pages; ++i) {
            dot->x = center + (i - (pages - 1) * 0.5f) * stride - dot->w * 0.5f;
            if (e) {
                if (!SceneGraph::hit(dot, e, 0))
                    continue;
                page = i;
                hitAny = true;
                break;
            }
            SceneGraph::layoutChildren(dot);
            scene.paintNode(gpu, res, dot, 0);
            if (i == page)
                scene.paintNode(gpu, res, scene.child(dot, "Checkmark"), 0);
        }
        dot->w = origW;
        dot->h = origH;
        dot->y = origY;
        return hitAny;
    }

    bool savePanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res, const ScriptBook &book,
                   SceneGraph &scene, ScenarioPlayer &player, ocha_event e) noexcept {
        GridView g{};
        const int count = gridLayout(scene, saves, "SaveLoadItem", g);
        Node *back = scene.child(saves, "ButtonBack");
        if (!e) {
            scene.paintNode(gpu, res, saves, 0);
            scene.paintNode(gpu, res, back, 0);
            scene.paintNode(
                gpu, res,
                scene.child(scene.child(saves, panel == Page::Save ? "Save" : "Load"), "Title"), 0);
            if (count && g.arrows) {
                const int totalPages = (Bank::kSlotCount + count - 1) / count;
                for (Node *node = g.arrows->first; node; node = node->next) {
                    if (SceneGraph::isNamed(node, "Carousels")) continue;
                    float alpha = 1.0f;
                    if (SceneGraph::isNamed(node, "ShiftLeft") && page <= 0) alpha = 0.35f;
                    if (SceneGraph::isNamed(node, "ShiftRight") && page + 1 >= totalPages) alpha = 0.35f;
                    if (alpha < 1.0f) scene.paintNode(gpu, res, node, 0, alpha);
                    else scene.paintTree(h, gpu, res, node);
                }
            }
        } else {
            if (SceneGraph::hit(back, e, 0)) {
                close(h);
                return true;
            }
            if (count && SceneGraph::hit(scene.child(g.arrows, "ShiftLeft"), e, 0)) {
                if (page > 0)
                    --page;
                return true;
            }
            if (count && SceneGraph::hit(scene.child(g.arrows, "ShiftRight"), e, 0)) {
                if ((page + 1) * count < Bank::kSlotCount)
                    ++page;
                return true;
            }
        }
        if (count && carousel(gpu, res, scene, g.arrows, (Bank::kSlotCount + count - 1) / count, e))
            return true;
        for (int i = 0; i < count; ++i) {
            const int slot = count * page + i;
            if (slot >= Bank::kSlotCount)
                break;
            placeCell(g, i);
            Node *n = g.item;
            Bookmark b = bank.slots[slot];
            bool usingLatest = false;
            if (panel == Page::Load && slot == 0 && !validBookmark(book, b)) {
                b = bank.latest;
                usingLatest = true;
            }
            if (e) {
                if (!SceneGraph::hit(n, e, 0))
                    continue;
                if (panel == Page::Load)
                    return resumeBookmark(h, book, res, player, b);
                bank.slots[slot] = bank.latest;
                const Ref *image = player.story.event ? player.story.event : player.story.background;
                bank.previews[slot] =
                    image ? Bank::Preview{image->name, image->variant} : Bank::Preview{};
                bank.timestamps[slot] = nowEpoch();
                persist(h);
                close(h);
                return true;
            }
            scene.paintNode(gpu, res, n, 0);
            Node *capture = scene.child(n, "CaptureImage");
            scene.paintNode(gpu, res, capture, 0);
            if (capture && validBookmark(book, b)) {
                const auto &key = usingLatest ? bank.latestPreview : bank.previews[slot];
                res.drawImage(gpu, res.lookup(key.name, key.variant), capture->x, capture->y, capture->w,
                              capture->h);
            }
            paintNumber(h, scene, scene.child(n, "no"), static_cast<u32>(slot + 1));
            if (validBookmark(book, b)) {
                char dateBuf[24]{};
                formatTimestamp(usingLatest ? bank.latestTime : bank.timestamps[slot], dateBuf, sizeof(dateBuf));
                if (dateBuf[0])
                    scene.paintText(h, scene.child(n, "date"), dateBuf, 0);
                char snippet[256]{};
                clipPreviewText(book.rows[b.line - 1].text, snippet, sizeof(snippet));
                scene.paintText(h, scene.child(n, "text"), snippet, 0);
            }
        }
        return true;
    }

    void logPanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res,
                  SceneGraph &scene, const ScenarioPlayer &player, ocha_event e) noexcept {
        Node *closeBtn = scene.child(backlog, "CloseButton");
        Node *list = scene.child(backlog, "ListView");
        if (e && SceneGraph::hit(closeBtn, e, 0)) {
            close(h);
            return;
        }
        if (!e) {
            scene.paintNode(gpu, res, backlog, 0);
            scene.paintNode(gpu, res, scene.child(backlog, "Filter"), 0);
            scene.paintNode(gpu, res, closeBtn, 0);
        }
        if (!list || !logItem)
            return;
        SceneGraph::place(logItem, list);
        Object *layout = SceneGraph::behaviour(scene.child(list, "Content"), 56);
        const float step = logItem->h + (layout ? real(layout->data + 40) : 0.0f);
        if (!(step > 0.0f))
            return;
        const float topPad = 30.0f;
        const float usableH = list->h > 54.0f ? (list->h - 54.0f) : list->h;
        const int count = static_cast<int>(usableH / step);
        if (count < 1 || count > ScenarioPlayer::kLogSize)
            return;
        const int total = player.historyCount < ScenarioPlayer::kLogSize
                              ? static_cast<int>(player.historyCount)
                              : ScenarioPlayer::kLogSize;
        const int end = total - historyTop;
        const int first = end > count ? end - count : 0;
        if (e) {
            if (logDragged) {
                logDragged = false;
                return;
            }
            for (int i = first; i < end; ++i) {
                const Row *row =
                    player.history[(player.historyCount - static_cast<u32>(total) + static_cast<u32>(i)) %
                                   ScenarioPlayer::kLogSize];
                if (!*row->voice || !player.audio)
                    continue;
                Node *n = logItem;
                n->x = list->x + (list->w - n->w) * 0.5f;
                n->y = list->y + topPad + (i - first) * step;
                SceneGraph::layoutChildren(n);
                Node *snd = scene.child(n, "sound");
                if (snd && SceneGraph::hit(snd, e, 0)) {
                    if (const AudioRef *clip = res.lookupAudio(row->voice))
                        player.audio->playVoice(h, clip, true, 1.0f);
                    return;
                }
            }
            if (SceneGraph::hit(list, e, 0)) {
                const int maxTop = total > count ? (total - count) : 0;
                if (e->y < list->y + list->h * 0.5f) {
                    historyTop = (historyTop + count < maxTop) ? (historyTop + count) : maxTop;
                } else {
                    historyTop = (historyTop > count) ? (historyTop - count) : 0;
                }
            }
            return;
        }
        for (int i = first; i < end; ++i) {
            const Row *row =
                player.history[(player.historyCount - static_cast<u32>(total) + static_cast<u32>(i)) %
                               ScenarioPlayer::kLogSize];
            Node *n = logItem;
            n->x = list->x + (list->w - n->w) * 0.5f;
            n->y = list->y + topPad + (i - first) * step;
            SceneGraph::layoutChildren(n);
            scene.paintNode(gpu, res, n, 0);
            if (*row->voice) {
                if (Node *snd = scene.child(n, "sound"))
                    scene.paintNode(gpu, res, snd, 0);
            }
            Node *name = scene.child(n, "NameImage");
            const char *spk = *row->a ? row->a : ((*row->b && ocha_equal(row->layer, "<Off>")) ? row->b : nullptr);
            if (spk) {
                const Ref *label = res.lookup(spk, "speaker");
                scene.paintNode(gpu, res, name, 0);
                scene.paintText(h, scene.child(name, "name"),
                                (label && label->file) ? label->file : spk, 0);
            }
            scene.paintText(h, scene.child(scene.child(n, "TextScale"), "text"), row->text, 0);
        }
        // Paint subtle scrollbar indicator when backlog has scrollable history
        if (total > count) {
            if (Node *sb = scene.child(list, "Scrollbar")) {
                const float trackX = sb->x + sb->w * 0.35f;
                const float trackW = sb->w * 0.30f;
                gpu.drawColorRect(trackX, sb->y, trackW, sb->h, 0x38ffffffu);
                const float ratio = static_cast<float>(count) / static_cast<float>(total);
                const float thumbH = (sb->h * ratio) < 36.0f ? 36.0f : (sb->h * ratio);
                const int maxTop = total - count;
                // historyTop == 0 is bottom (newest), maxTop is top (oldest)
                const float frac = maxTop > 0 ? (1.0f - static_cast<float>(historyTop) / static_cast<float>(maxTop)) : 1.0f;
                const float thumbY = sb->y + (sb->h - thumbH) * frac;
                gpu.drawColorRect(trackX - 1.0f, thumbY, trackW + 2.0f, thumbH, 0xd8ffffffu);
            }
        }
    }

    int countSeenInGroup(const ScriptBook &book, u32 group) const noexcept {
        int n = 0;
        for (int i = 0; i < book.albumCount; ++i)
            if (book.album[i].group == group && bank.seen[i])
                ++n;
        return n;
    }

    int nthSeenInGroup(const ScriptBook &book, u32 group, int nth) const noexcept {
        int n = 0;
        for (int i = 0; i < book.albumCount; ++i) {
            if (book.album[i].group == group && bank.seen[i]) {
                if (n == nth) return i;
                ++n;
            }
        }
        return -1;
    }

    void advanceViewer(ocha_session h, const ScriptBook &book) noexcept {
        const int total = countSeenInGroup(book, viewGroup);
        if (total > 1 && viewSubIndex + 1 < total) {
            ++viewSubIndex;
            const int next = nthSeenInGroup(book, viewGroup, viewSubIndex);
            if (next >= 0) {
                viewIndex = next;
                return;
            }
        }
        close(h);
    }

    void galleryPanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res, const ScriptBook &book,
                      const SceneGraph &scene, ocha_event e) noexcept {
        Node *back = scene.child(albumPanel, "ButtonBack");
        if (e && SceneGraph::hit(back, e, 0)) {
            close(h);
            return;
        }
        if (!e) {
            scene.paintNode(gpu, res, albumPanel, 0);
            scene.paintNode(gpu, res, back, 0);
        }
        Node *cg = scene.child(albumPanel, "CgGallery");
        GridView g{};
        const int count = gridLayout(scene, cg, "CgGalleryItem", g);
        if (!count)
            return;
        int groups[ScriptBook::kAlbumSize];
        int total = 0;
        for (int i = 0; i < book.albumCount; ++i) {
            int j = 0;
            while (j < total && book.album[groups[j]].group != book.album[i].group)
                ++j;
            if (j == total)
                groups[total++] = i;
            else if (bank.seen[i] && !bank.seen[groups[j]])
                groups[j] = i;
        }
        Node *list = scene.child(cg, "CategoryButtons");
        Node *category = scene.child(list, "CategoryButton");
        Object *layout = SceneGraph::behaviour(list, 56);
        if (category) {
            const float step = category->h + (layout ? real(layout->data + 40) : 0.0f);
            for (int j = 0; j * count < total; ++j) {
                if (e && SceneGraph::hit(category, e, j * step)) {
                    page = j;
                    return;
                }
                if (!e) {
                    const float tabAlpha = (j == page) ? 1.0f : 0.52f;
                    scene.paintNode(gpu, res, category, j * step, tabAlpha);
                    if (Node *label = scene.child(category, "Text")) {
                        Node copy = *label;
                        copy.y += j * step;
                        char buf[16]{};
                        scene.paintText(h, &copy, formatUint(static_cast<u32>(j + 1), buf + sizeof(buf)), 0, tabAlpha);
                    }
                }
            }
        }
        for (int i = 0; i < count && i + count * page < total; ++i) {
            const int idx = groups[i + count * page];
            placeCell(g, i);
            Node *n = g.item;
            if (e && SceneGraph::hit(n, e, 0)) {
                if (bank.seen[idx]) {
                    viewGroup = book.album[idx].group;
                    viewSubIndex = 0;
                    const int first = nthSeenInGroup(book, viewGroup, 0);
                    viewIndex = first >= 0 ? first : idx;
                    panel = Page::Viewer;
                } else {
                    ocha_notify(h, OCHA_NOTICE_MESSAGE, "尚未阅读到这张图");
                }
                return;
            }
            if (!e) {
                scene.paintNode(gpu, res, n, 0);
                if (bank.seen[idx]) {
                    const Ref *preview = book.album[idx].thumb ? book.album[idx].thumb : book.album[idx].picture;
                    res.drawImage(gpu, preview, n->x, n->y, n->w, n->h);
                }
            }
        }
    }

    void drawToolbar(ocha_session h, GpuRenderer &gpu, ResourceTable &res,
                     const SceneGraph &scene) const noexcept {
        setCheckmark(scene, autoBtn, playback == Playback::Auto);
        setCheckmark(scene, skipBtn, playback == Playback::Skip);
        scene.paintTree(h, gpu, res, toolbar);
    }
};

} // namespace ocha::unity
