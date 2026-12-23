#pragma once
#include "scenario.hpp"
#include "scene.hpp"

namespace ocha::unity {

enum class Page { Play, Settings, Save, Load, Gallery, Viewer, Log };

enum Slider { Opacity = 0, Speed, AutoSpeed, Master, Music, Sfx, Voice, SliderCount };

struct Bank {
    static constexpr int kSlotCount = 90;
    static constexpr u32 kMagic = 0x55474132u;

    u32 magic = 0;
    u32 version = 0;
    Bookmark latest{};
    Bookmark quick{};
    Bookmark slots[kSlotCount]{};
    u8 seen[ScriptBook::kAlbumSize]{};
    float sliders[SliderCount]{};
    u32 toggles = 0;
    struct Preview {
        u32 name = 0, variant = 0;
    } previews[kSlotCount]{};
};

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
    int historyTop = 0;
    bool automatic = false;
    bool skipping = false;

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
  bool dragMoved = false;

  void reset() noexcept {
        panel = Page::Play;
        page = viewIndex = historyTop = 0;
        draggingSlider = -1;
        dragMoved = false;
        automatic = skipping = false;
        settings = saves = albumPanel = backlog = toolbar = logItem = nullptr;
        for (int i = 0; i < SliderCount; ++i)
            sliders[i] = nullptr;
        for (int i = 0; i < 5; ++i)
            toggles[i] = nullptr;
        autoBtn = skipBtn = saveBtn = loadBtn = qsaveBtn = qloadBtn = configBtn = nullptr;
    }

    void applyDefaults() noexcept {
        for (int i = 0; i < SliderCount; ++i)
            bank.sliders[i] = 1.0f;
        bank.sliders[Speed] = bank.sliders[AutoSpeed] = 0.5f;
        bank.toggles = (1u << 2) | (1u << 3);
    }

    void persist(ocha_session h, const ScriptBook &book, const ScenarioPlayer &player) noexcept {
        for (int i = 0; i < book.albumCount; ++i)
            bank.seen[i] = player.unlocked[i];
        if (!writeSaveFile(ocha_save_dir(h), "unity", &bank, sizeof(bank)))
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "无法保存进度");
    }

    void init(ocha_session h, const ResourceTable &res, const ScriptBook &book, SceneGraph &scene,
              ScenarioPlayer &player, Node *title, Node *messages) noexcept {
        reset();
        scene.pressed = nullptr;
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
        bank = {};
        if (!loadSaveFile(ocha_save_dir(h), "unity", &bank, sizeof(bank)) || bank.magic != Bank::kMagic ||
            bank.version != book.checksum) {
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
        for (int i = 0; i < book.albumCount; ++i)
            player.unlocked[i] = bank.seen[i];
        scene.windowAlpha = bank.sliders[Opacity];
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

    void show(ocha_session h, Page next, Node *root) noexcept {
        if (!root) {
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "场景缺少对应面板");
            return;
        }
        panel = next;
        page = historyTop = 0;
        draggingSlider = -1;
        dragMoved = false;
        automatic = skipping = false;
        root->active = 1;
    }

    void close(ocha_session h, const ScriptBook &book, const ScenarioPlayer &player) noexcept {
        draggingSlider = -1;
        dragMoved = false;
        if (panel == Page::Settings)
            persist(h, book, player);
        panel = (panel == Page::Viewer) ? Page::Gallery : Page::Play;
    }

    bool resumeBookmark(ocha_session h, const ScriptBook &book, const ResourceTable &res,
                        ScenarioPlayer &player, Bookmark b, int &atTitle, int &hidden) noexcept {
        if (!validBookmark(book, b)) {
            ocha_notify(h, OCHA_NOTICE_MESSAGE, "没有可读取的进度");
            return true;
        }
        player.save = b;
        if (!player.begin(book, res, true))
            return false;
        atTitle = 0;
        hidden = 0;
        automatic = skipping = false;
        panel = Page::Play;
        bank.latest = player.save;
        persist(h, book, player);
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
        if (idx < 0 || idx >= SliderCount || !sliders[idx])
            return;
        Node *n = sliders[idx];
        Node *handleArea = scene.child(n, "Handle Area");
        const float left = (handleArea && handleArea->w > 0) ? handleArea->x : n->x;
        const float width = (handleArea && handleArea->w > 0) ? handleArea->w : n->w;
        if (width <= 0.0f)
            return;
        bank.sliders[idx] = clamp01((ex - left) / width);
        scene.windowAlpha = bank.sliders[Opacity];
    }

    bool beginSliderDrag(SceneGraph &scene, ocha_event e) noexcept {
        draggingSlider = -1;
        dragMoved = false;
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
        if (panel != Page::Settings || draggingSlider < 0)
            return false;
        dragMoved = true;
        updateSlider(draggingSlider, e->x, scene);
        return true;
    }

    void endSliderDrag() noexcept {
        draggingSlider = -1;
        dragMoved = false;
    }

    void drawSettings(ocha_session h, GpuRenderer &gpu, ResourceTable &res,
                      SceneGraph &scene) const noexcept {
        for (int i = 0; i < SliderCount; ++i) {
            Node *n = sliders[i];
            if (!n)
                continue;
            const float v = clamp01(bank.sliders[i]);
            SceneGraph::layoutChildren(n);
            if (Node *fill = scene.child(scene.child(n, "Fill Area"), "Fill")) {
                fill->w *= v;
            }
            if (Node *handle = scene.child(scene.child(n, "Handle Area"), "handle")) {
                const float areaX = handle->parent->x;
                const float areaW = handle->parent->w;
                handle->x = areaX + v * areaW - handle->w * 0.5f;
            }
        }
        for (int i = 0; i < 5; ++i)
            setCheckmark(scene, toggles[i], (bank.toggles & (1u << i)) != 0);
        scene.paintTree(h, gpu, res, settings);
    }

    void handleSettings(ocha_session h, const ScriptBook &book, SceneGraph &scene,
                        const ScenarioPlayer &player, ocha_event e, int &atTitle,
                        int &hidden) noexcept {
        if (draggingSlider >= 0) {
            updateSlider(draggingSlider, e->x, scene);
            endSliderDrag();
            return;
        }
        Node *buttons = scene.child(settings, "Buttons");
        if (SceneGraph::hit(scene.child(buttons, "Button-Back"), e, 0)) {
            close(h, book, player);
        } else if (SceneGraph::hit(scene.child(buttons, "Button-BackTitle"), e, 0)) {
            close(h, book, player);
            atTitle = 1;
            hidden = 0;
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
        scene.windowAlpha = bank.sliders[Opacity];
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

    static void paintNumber(ocha_session h, Node *label, u32 value) noexcept {
        char buf[16]{};
        SceneGraph::paintText(h, label, formatUint(value, buf + sizeof(buf)), 0);
    }

    bool carousel(GpuRenderer &gpu, ResourceTable &res, const SceneGraph &scene, Node *arrows, int pages,
                  ocha_event e) noexcept {
        Node *group = scene.child(arrows, "Carousels");
        Node *dot = scene.child(group, "CarouselButton");
        if (!dot || !group->active || pages < 1)
            return false;
        Object *layout = SceneGraph::behaviour(group, 56);
        const float stride = dot->w + (layout ? real(layout->data + 40) : 0.0f);
        const float center = group->x + group->w * 0.5f;
        for (int i = 0; i < pages; ++i) {
            dot->x = center + (i - (pages - 1) * 0.5f) * stride - dot->w * 0.5f;
            if (e) {
                if (!SceneGraph::hit(dot, e, 0))
                    continue;
                page = i;
                return true;
            }
            SceneGraph::layoutChildren(dot);
            scene.paintNode(gpu, res, dot, 0);
            if (i == page)
                scene.paintNode(gpu, res, scene.child(dot, "Checkmark"), 0);
        }
        return false;
    }

    bool savePanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res, const ScriptBook &book,
                   SceneGraph &scene, ScenarioPlayer &player, ocha_event e, int &atTitle,
                   int &hidden) noexcept {
        GridView g{};
        const int count = gridLayout(scene, saves, "SaveLoadItem", g);
        Node *back = scene.child(saves, "ButtonBack");
        if (!e) {
            scene.paintNode(gpu, res, saves, 0);
            scene.paintNode(gpu, res, back, 0);
            scene.paintNode(
                gpu, res,
                scene.child(scene.child(saves, panel == Page::Save ? "Save" : "Load"), "Title"), 0);
            if (count && g.arrows)
                for (Node *node = g.arrows->first; node; node = node->next)
                    if (!SceneGraph::isNamed(node, "Carousels"))
                        scene.paintTree(h, gpu, res, node);
        } else {
            if (SceneGraph::hit(back, e, 0)) {
                close(h, book, player);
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
            if (panel == Page::Load && slot == 0 && !validBookmark(book, b))
                b = bank.latest;
            if (e) {
                if (!SceneGraph::hit(n, e, 0))
                    continue;
                if (panel == Page::Load)
                    return resumeBookmark(h, book, res, player, b, atTitle, hidden);
                bank.slots[slot] = player.save;
                const Ref *image = player.story.event ? player.story.event : player.story.background;
                bank.previews[slot] =
                    image ? Bank::Preview{image->name, image->variant} : Bank::Preview{};
                persist(h, book, player);
                close(h, book, player);
                return true;
            }
            scene.paintNode(gpu, res, n, 0);
            Node *capture = scene.child(n, "CaptureImage");
            scene.paintNode(gpu, res, capture, 0);
            if (capture && validBookmark(book, b)) {
                const auto &key = bank.previews[slot];
                res.drawImage(gpu, res.lookup(key.name, key.variant), capture->x, capture->y, capture->w,
                              capture->h);
            }
            paintNumber(h, scene.child(n, "no"), static_cast<u32>(slot + 1));
            if (validBookmark(book, b))
                SceneGraph::paintText(h, scene.child(n, "text"), book.rows[b.line - 1].text, 0);
        }
        return true;
    }

    void logPanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res, const ScriptBook &book,
                  SceneGraph &scene, const ScenarioPlayer &player, ocha_event e) noexcept {
        Node *closeBtn = scene.child(backlog, "CloseButton");
        Node *list = scene.child(backlog, "ListView");
        if (e && SceneGraph::hit(closeBtn, e, 0)) {
            close(h, book, player);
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
        const int count = static_cast<int>(list->h / step);
        if (count < 1 || count > ScenarioPlayer::kLogSize)
            return;
        const int total = player.historyCount < ScenarioPlayer::kLogSize
                              ? static_cast<int>(player.historyCount)
                              : ScenarioPlayer::kLogSize;
        if (e) {
            if (SceneGraph::hit(list, e, 0)) {
                if (e->y < list->y + list->h * 0.5f && historyTop + count < total)
                    historyTop += count;
                else if (historyTop > 0)
                    historyTop -= count;
            }
            return;
        }
        const int end = total - historyTop;
        const int first = end > count ? end - count : 0;
        for (int i = first; i < end; ++i) {
            const Row *row =
                player.history[(player.historyCount - static_cast<u32>(total) + static_cast<u32>(i)) %
                               ScenarioPlayer::kLogSize];
            Node *n = logItem;
            n->x = list->x + (list->w - n->w) * 0.5f;
            n->y = list->y + (i - first) * step;
            SceneGraph::layoutChildren(n);
            scene.paintNode(gpu, res, n, 0);
            Node *name = scene.child(n, "NameImage");
            if (*row->a) {
                const Ref *label = res.lookup(row->a, "speaker");
                scene.paintNode(gpu, res, name, 0);
                SceneGraph::paintText(h, scene.child(name, "name"),
                                      (label && label->file) ? label->file : row->a, 0);
            }
            SceneGraph::paintText(h, scene.child(scene.child(n, "TextScale"), "text"), row->text, 0);
        }
    }

    void galleryPanel(ocha_session h, GpuRenderer &gpu, ResourceTable &res, const ScriptBook &book,
                      const SceneGraph &scene, const ScenarioPlayer &player,
                      ocha_event e) noexcept {
        Node *back = scene.child(albumPanel, "ButtonBack");
        if (e && SceneGraph::hit(back, e, 0)) {
            close(h, book, player);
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
            else if (player.unlocked[i] && !player.unlocked[groups[j]])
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
                    scene.paintNode(gpu, res, category, j * step);
                    if (Node *label = scene.child(category, "Text")) {
                        Node copy = *label;
                        copy.y += j * step;
                        paintNumber(h, &copy, static_cast<u32>(j + 1));
                    }
                }
            }
        }
        for (int i = 0; i < count && i + count * page < total; ++i) {
            const int idx = groups[i + count * page];
            placeCell(g, i);
            Node *n = g.item;
            if (e && SceneGraph::hit(n, e, 0)) {
                if (player.unlocked[idx]) {
                    panel = Page::Viewer;
                    viewIndex = idx;
                } else {
                    ocha_notify(h, OCHA_NOTICE_MESSAGE, "尚未阅读到这张图");
                }
                return;
            }
            if (!e) {
                scene.paintNode(gpu, res, n, 0);
                if (player.unlocked[idx])
                    res.drawImage(gpu, book.album[idx].picture, n->x, n->y, n->w, n->h);
            }
        }
    }

    void drawToolbar(ocha_session h, GpuRenderer &gpu, ResourceTable &res,
                     const SceneGraph &scene) const noexcept {
        setCheckmark(scene, autoBtn, automatic);
        setCheckmark(scene, skipBtn, skipping);
        scene.paintTree(h, gpu, res, toolbar);
    }
};

} // namespace ocha::unity
