#pragma once
#include "resources.hpp"

namespace ocha::unity {

struct Node {
    Object *transform = nullptr;
    Object *owner = nullptr;
    Object *graphic = nullptr;
    Node *parent = nullptr;
    Node *first = nullptr;
    Node *last = nullptr;
    Node *next = nullptr;
    Archive *source = nullptr;
    const Ref *highlight = nullptr;
    const Ref *image = nullptr;
    float x = 0, y = 0, w = 0, h = 0;
    int active = 0;
    int ready = 0;
    int isText = 0;
};

struct SceneGraph {
    Node *nodes = nullptr;
    u32 count = 0;
    Node *pressed = nullptr;
    float windowAlpha = 1.0f;

    void reset() noexcept {
        nodes = nullptr;
        count = 0;
        pressed = nullptr;
        windowAlpha = 1.0f;
    }

    static u32 componentCount(const Object *game) noexcept {
        if (!game || game->type != 1 || game->size < 15)
            return 0;
        const u32 n = le(game->data);
        return n <= (game->size - 15u) / 12u ? n : 0u;
    }

    static Object *componentAt(const Node *node, u32 i) noexcept {
        return node->source->find(le(node->owner->data + 8 + 12 * i));
    }

    static bool isNamed(const Node *n, const char *s) noexcept {
        if (!n)
            return false;
        const u32 cnt = componentCount(n->owner);
        if (!cnt)
            return false;
        const u32 p = 8 + cnt * 12u;
        const u32 len = le(n->owner->data + p);
        return len <= n->owner->size - p - 4u && equalBytes(n->owner->data + p + 4, s, len);
    }

    Node *child(Node *parent, const char *name) const noexcept {
        if (!parent)
            return nullptr;
        for (Node *c = parent->first; c; c = c->next)
            if (isNamed(c, name))
                return c;
        return nullptr;
    }

    Node *find(const char *name) const noexcept {
        for (u32 i = 0; i < count; ++i)
            if (isNamed(nodes + i, name))
                return nodes + i;
        return nullptr;
    }

    Node *button(Node *parent, const char *method) const noexcept {
        const u32 len = ocha_len(method);
        for (u32 i = 0; i < count; ++i) {
            Node *n = nodes + i;
            if (parent && n->parent != parent)
                continue;
            const u32 cc = componentCount(n->owner);
            for (u32 j = 0; j < cc; ++j) {
                Object *c = componentAt(n, j);
                if (!c || c->type != 114)
                    continue;
                for (u32 p = 44; p + 4 + len <= c->size; p += 4) {
                    if (le(c->data + p) == len && equalBytes(c->data + p + 4, method, len))
                        return n;
                }
            }
        }
        return nullptr;
    }

    Node *byId(Archive *a, u32 id) const noexcept {
        if (!id)
            return nullptr;
        for (u32 i = 0; i < count; ++i)
            if (nodes[i].source == a && nodes[i].transform->id == id)
                return nodes + i;
        return nullptr;
    }

    static Object *behaviour(Node *n, u32 size) noexcept {
        if (!n)
            return nullptr;
        const u32 cc = componentCount(n->owner);
        for (u32 i = 0; i < cc; ++i) {
            Object *c = componentAt(n, i);
            if (c && c->type == 114 && c->size == size)
                return c;
        }
        return nullptr;
    }

    static void place(Node *n, const Node *parent) noexcept {
        const u8 *t = n->transform->data;
        if (n->transform->type == 4) {
            n->w = n->h = 0;
            n->x = parent->x + parent->w * 0.5f + real(t + 28);
            n->y = parent->y + parent->h * 0.5f - real(t + 32);
            return;
        }
        const u8 *r = t + n->transform->size - 40;
        const float left = parent->x + real(r) * parent->w;
        const float top = parent->y + (1.0f - real(r + 12)) * parent->h;
        n->w = (real(r + 8) - real(r)) * parent->w + real(r + 24);
        n->h = (real(r + 12) - real(r + 4)) * parent->h + real(r + 28);
        n->x = left + real(r + 16) - real(r + 32) * real(r + 24);
        n->y = top - real(r + 20) - (1.0f - real(r + 36)) * real(r + 28);
    }

    bool resolve(Node *n, int depth) noexcept {
        if (n->ready)
            return true;
        if (depth >= 64)
            return false;
        // A zero-scale root Canvas attached to an ordinary Transform gets its size at runtime.
        bool screenCanvas = false;
        if (n->parent && n->parent->transform->type == 4 && n->transform->type == 224) {
            const u32 cc = componentCount(n->owner);
            for (u32 i = 0; i < cc; ++i) {
                Object *component = componentAt(n, i);
                if (component && component->type == 223 && real(n->transform->data + 40) == 0.0f)
                    screenCanvas = true;
            }
        }
        if (!n->parent || screenCanvas) {
            n->w = 1280.0f;
            n->h = 720.0f;
        } else {
            if (!resolve(n->parent, depth + 1))
                return false;
            place(n, n->parent);
        }
        n->ready = 1;
        return true;
    }

    static void layoutChildren(Node *n) noexcept {
        for (Node *c = n->first; c; c = c->next) {
            place(c, n);
            layoutChildren(c);
        }
    }

    void scanArchive(const ResourceTable &res, Archive &a) noexcept {
        for (u32 i = 0; i < a.count; ++i) {
            Object *t = a.items + i;
            if (!((t->type == 224 && t->size >= 108) || (t->type == 4 && t->size >= 68)))
                continue;
            Object *g = a.find(le(t->data + 4));
            const u32 cc = componentCount(g);
            if (!cc)
                continue;
            Node &n = nodes[count++];
            n = Node{};
            n.source = &a;
            n.transform = t;
            n.owner = g;
            n.active = g->data[g->size - 1] != 0;
            for (u32 j = 0; j < cc; ++j) {
                Object *c = componentAt(&n, j);
                if (!c || c->type != 114 || c->size < 104 || !c->data[12])
                    continue;
                if (c->size >= 316 && le(c->data + 180) == 2)
                    n.highlight = res.sprite(le(c->data + 184));
                if (c->size == 136) {
                    Object *s = res.shared.find(le(c->data + 92));
                    if (s && s->type == 213) {
                        n.graphic = c;
                        n.image = res.sprite(s->id);
                    }
                } else if (c->size >= 148 && le(c->data + 144) <= c->size - 148 &&
                           aligned4(le(c->data + 144)) + 148 == c->size && le(c->data + 100) > 0 &&
                           le(c->data + 100) <= 256 && le(c->data + 120) < 9) {
                    n.graphic = c;
                    n.isText = 1;
                }
            }
        }
    }

    bool load(Arena &arena, ResourceTable &res) noexcept {
        count = 0;
        nodes = static_cast<Node *>(arena.alloc((res.level.count + res.shared.count) * sizeof(Node)));
        if (!nodes)
            return false;
        scanArchive(res, res.level);
        scanArchive(res, res.shared);
        for (u32 i = 0; i < count; ++i) {
            Node *p = nodes + i;
            Object *t = p->transform;
            const u32 childCount = le(t->data + 52);
            if (childCount > (t->size - 68u) / 12u)
                return false;
            for (u32 j = 0; j < childCount; ++j) {
                Node *n = byId(p->source, le(t->data + 60 + 12 * j));
                if (!n)
                    continue;
                if (n->parent)
                    return false;
                n->parent = p;
                if (p->last)
                    p->last->next = n;
                else
                    p->first = n;
                p->last = n;
            }
        }
        for (u32 i = 0; i < count; ++i)
            if (!resolve(nodes + i, 0))
                return false;
        return count > 0;
    }

    static void useFont(ocha_session h, const ResourceTable &res, Node *node) noexcept {
        if (!h || !node || !node->graphic)
            return;
        Object *font = res.shared.find(le(node->graphic->data + 92));
        if (!font || font->type != 128 || font->size < 16)
            return;
        for (u32 p = 0; p + 8 <= font->size && p < 4096; p += 4) {
            const u32 n = le(font->data + p);
            const u32 tag = be(font->data + p + 4);
            if (n > 1024 && n <= font->size - p - 4 &&
                (tag == 0x10000u || tag == 0x4f54544fu || tag == 0x74746366u)) {
                ocha_set_font(h, res.sharedPath,
                            static_cast<u64>(font->data - res.shared.view.data) + p + 4, n);
                return;
            }
        }
    }

    static u32 graphicColor(const Node *n) noexcept {
        if (!n->graphic)
            return 0xffffffffu;
        u32 color = 0;
        for (int i = 0; i < 4; ++i) {
            const float f = real(n->graphic->data + 44 + 4 * i);
            const u32 ch = f >= 1.0f ? 255u : (f > 0.0f ? static_cast<u32>(f * 255.0f + 0.5f) : 0u);
            color |= ch << (i == 3 ? 24 : 16 - 8 * i);
        }
        return color;
    }

    void paintNode(GpuRenderer &gpu, ResourceTable &res, Node *n, float dy,
                   float alphaMul = 1.0f) const noexcept {
        if (!n || !n->active || !n->image || n->w <= 0 || n->h <= 0 || alphaMul <= 0.0f)
            return;
        const Ref *img = n->image;
        if (pressed && (pressed == n || pressed == n->parent) && pressed->highlight)
            img = pressed->highlight;
        u32 tint = graphicColor(n);
        if (isNamed(n->parent, "MessageWindowCanvas"))
            tint = (tint & 0xffffffu) | (static_cast<u32>((tint >> 24) * windowAlpha) << 24);
        if (alphaMul < 1.0f)
            tint = (tint & 0xffffffu) | (static_cast<u32>((tint >> 24) * alphaMul) << 24);
        const bool flipX = real(n->transform->data + 40) < 0.0f;
        float w = n->w, height = n->h;
        // Unity Image.m_PreserveAspect uses the RectTransform pivot for alignment.
        if (n->graphic->size == 136 && n->graphic->data[104] && img->width && img->height &&
            n->transform->type == 224) {
            const float ratio = static_cast<float>(img->width) / img->height;
            if (w > height * ratio)
                w = height * ratio;
            else
                height = w / ratio;
        }
        const u8 *pivot = n->transform->data + n->transform->size - 8;
        res.drawImage(gpu, img, n->x + (n->w - w) * real(pivot),
                      n->y + dy + (n->h - height) * (1.0f - real(pivot + 4)), w, height, tint, flipX);
    }

    static bool hit(const Node *n, ocha_event e, float dy) noexcept {
        return n && n->active && e->x >= n->x && e->x <= n->x + n->w && e->y >= n->y + dy &&
               e->y <= n->y + n->h + dy;
    }

    static const char *plainText(const char *text, char *out, u32 limit) noexcept {
        u32 i = 0;
        for (const char *p = text; *p;) {
            if (i + 8 >= limit)
                return text;
            if (p[0] == '<' && p[1] == 'd' && p[2] == 'a' && p[3] == 's' && p[4] == 'h' &&
                p[5] == '=' && p[6] >= '1' && p[6] <= '9' && p[7] == '>') {
                int count = p[6] - '0';
                if (i + static_cast<u32>(count) * 3u >= limit)
                    return text;
                while (count--) {
                    out[i++] = static_cast<char>(0xe2);
                    out[i++] = static_cast<char>(0x80);
                    out[i++] = static_cast<char>(0x94);
                }
                p += 8;
            } else {
                out[i++] = *p++;
            }
        }
        out[i] = 0;
        return out;
    }

    static void paintText(ocha_session h, Node *node, const char *text, float dy) noexcept {
        if (!h || !node || !node->graphic || !node->isText || !text || !*text ||
            !(node->w > 0 && node->w <= 16384.0f))
            return;
        const u8 *g = node->graphic->data;
        const u32 size = le(g + 100);
        if (!size || size > 256)
            return;
        const u32 color = graphicColor(node);
        const bool centered = node->graphic->size >= 124 && le(g + 120) == 4;
        char buffer[2048];
        ocha_draw_text(h, centered ? 1 : 0, node->x,
                     node->y + dy + (centered ? (node->h - static_cast<float>(size)) * 0.5f : 0.0f),
                     static_cast<float>(size), node->w, color, plainText(text, buffer, sizeof(buffer)));
    }

    void paintLabel(ocha_session h, const ResourceTable &res, Node *n) const noexcept {
        if (!n->isText)
            return;
        char text[512];
        const u32 cc = componentCount(n->owner);
        for (u32 i = 0; i < cc; ++i) {
            Object *c = componentAt(n, i);
            if (!c || c->type != 114 || c->size <= 36 || c->size > 160)
                continue;
            const u32 len = le(c->data + 32);
            if (!len || len > c->size - 36u || aligned4(len) + 36u != c->size)
                continue;
            for (u32 j = 0; j < len; ++j)
                text[j] = static_cast<char>(c->data[36 + j]);
            text[len] = 0;
            const Ref *r = res.lookup(text, "speaker");
            if (r && r->file) {
                paintText(h, n, r->file, 0);
                return;
            }
        }
        const u32 len = le(n->graphic->data + 144);
        if (!len || len >= sizeof(text))
            return;
        for (u32 i = 0; i < len; ++i)
            text[i] = static_cast<char>(n->graphic->data[148 + i]);
        text[len] = 0;
        paintText(h, n, text, 0);
    }

    void paintTree(ocha_session h, GpuRenderer &gpu, ResourceTable &res, Node *n) const noexcept {
        if (!n || !n->active)
            return;
        paintNode(gpu, res, n, 0);
        paintLabel(h, res, n);
        for (Node *c = n->first; c; c = c->next)
            paintTree(h, gpu, res, c);
    }

    Node *findPressed(Node *n, ocha_event e) const noexcept {
        if (!n || !n->active)
            return nullptr;
        Node *result = nullptr;
        Node *bg = child(n, "Background");
        if (n->highlight && hit(bg ? bg : n, e, 0))
            result = n;
        for (Node *c = n->first; c; c = c->next) {
            if (Node *t = findPressed(c, e))
                result = t;
        }
        return result;
    }
};

} // namespace ocha::unity
