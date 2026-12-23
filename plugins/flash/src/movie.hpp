#pragma once
#include "shapes.hpp"
#include "inflate_zlib.hpp"
#include <set>

namespace flash {
struct Instance {
    u32 id = 0;
    Matrix transform;
    u32 flags = 0;
};
struct Action {
    int play = -1, target = -1, relative = 0;
    string label;
    bool read(Bits &r) {
        while (r.good && r.left()) {
            auto op = r.byte();
            if (!op)
                return r.good && !r.left();
            auto size = op >= 128 ? r.word() : 0;
            Bits data = r.block(size);
            switch (op) {
            case 4:
            case 5:
                relative = op == 4 ? 1 : -1;
                play = 0;
                break;
            case 6:
            case 7:
                play = op == 6;
                break;
            case 0x81:
                target = int(data.word());
                break;
            case 0x8c:
                label = data.text();
                break;
            // Debug expressions without side effects (Push, GetVariable,
            // Add2, Trace, ConstantPool). No bytecode is given to the OS.
            case 0x96:
            case 0x1c:
            case 0x47:
            case 0x26:
            case 0x88:
                continue;
            default:
                return false;
            }
            if (!data.good || data.left())
                return false;
        }
        return false;
    }
    bool changesFrame() const { return target >= 0 || relative || !label.empty(); }
};
struct Button {
    vector<Instance> layers;
    vector<std::pair<u32, Action>> triggers;
    bool read(Bits &r, bool modern) {
        size_t actions = 0;
        if (modern) {
            if (r.byte())
                return false;
            auto start = r.pos();
            auto offset = r.word();
            if (offset)
                actions = start + offset;
        }
        while (auto flags = r.byte()) {
            if (flags > 15 || layers.size() >= 128)
                return false;
            Instance item;
            item.flags = flags;
            item.id = r.word();
            r.word(); // BUTTONRECORDs are already sorted by depth.
            item.transform.read(r);
            if (modern && !r.neutral(true))
                return false;
            layers.push_back(item);
        }
        if (!r.good || layers.empty())
            return false;
        if (!modern)
            return triggers.emplace_back(8, Action{}).second.read(r);
        if (!actions)
            return !r.left();
        if (r.pos() != actions)
            return false;
        while (r.good && r.left()) {
            unsigned size = r.word();
            if (size && size < 5)
                return false;
            auto flags = r.word();
            auto body = r.block(size ? size - 4 : r.left());
            if (!triggers.emplace_back(flags, Action{}).second.read(body))
                return false;
            if (!size)
                return r.good;
        }
        return false;
    }
};
struct Frame {
    u32 background = 0xffffffff;
    std::map<u32, Instance> layers;
    Action action;
};

struct Movie {
    std::map<u32, Shape> shapes;
    std::map<u32, Button> buttons;
    std::map<string, int> labels;
    vector<Frame> frames;
    Matrix projection;
    int width = 0, height = 0, frame = 0, pressed = -1;
    double fps = 0;
    bool playing = true;

    bool place(Bits &r, Frame &state, bool modern) {
        u32 flags = modern ? r.byte() : 6;
        if (flags & 0xc0)
            return false;
        u32 id = modern ? 0 : r.word(), depth = r.word();
        if (!(flags & 1))
            state.layers[depth] = Instance{};
        auto p = state.layers.find(depth);
        if (p == state.layers.end())
            return false;
        auto &item = p->second;
        if (flags & 2)
            item.id = modern ? r.word() : id;
        if (flags & 4)
            item.transform.read(r);
        if ((flags & 8 || (!modern && r.left())) && !r.neutral(modern))
            return false;
        if (flags & 16)
            r.word();
        if (flags & 32)
            r.text();
        return item.id && r.good && !r.left();
    }
    bool valid(const Action &a) const {
        return a.target < int(frames.size()) && (a.label.empty() || labels.count(a.label));
    }
    bool load(const vector<u8> &file) {
        if (file.size() < 16 || file.size() > (32u << 20) || file[1] != 'W' || file[2] != 'S' ||
            !file[3])
            return false;
        const auto len = le(file.data() + 4);
        if (len < 16 || len > (32u << 20))
            return false;
        vector<u8> bytes;
        Bits r{std::span<const u8>(file).subspan(8)};
        if (file[0] == 'C') {
            if (!ocha::codec::inflateZlib(file.data() + 8, file.size() - 8, bytes, len - 8))
                return false;
            r = Bits{bytes};
        } else if (file[0] != 'F' || len != file.size())
            return false;
        auto rect = r.rect();
        double w = double(rect.x1) - rect.x0, h = double(rect.y1) - rect.y0;
        fps = r.word() / 256.;
        const u32 total = r.word();
        if (w <= 0 || h <= 0 || w > 40960 || h > 40960 || !total || total > 2048 || fps <= 0 ||
            fps > 120)
            return false;
        width = int(std::ceil(w / 20));
        height = int(std::ceil(h / 20));
        projection = {width / w, 0, 0, height / h, -rect.x0 * width / w, -rect.y0 * height / h};
        Frame state;
        unsigned edgeBudget = 100000, placements = 0, tags = 0;
        bool complete = false;
        while (r.good && r.left() && ++tags < 100000) {
            auto head = r.word(), tag = head >> 6, n = head & 63;
            if (n == 63)
                n = r.dword();
            auto t = r.block(n);
            if (!r.good)
                return false;
            if (!tag) {
                complete = !n;
                break;
            }
            switch (tag) {
            case 1:
                placements += unsigned(state.layers.size());
                if (placements > 100000 || frames.size() >= total || n)
                    return false;
                frames.push_back(state);
                state.action = {};
                break;
            case 2:
            case 22:
            case 32:
            case 83: {
                u32 id = t.word();
                if (!id || shapes.count(id) || buttons.count(id) ||
                    !shapes[id].read(t,
                                     tag == 2    ? 1
                                     : tag == 22 ? 2
                                     : tag == 32 ? 3
                                                 : 4,
                                     edgeBudget))
                    return false;
                break;
            }
            case 4:
            case 26:
                if (!place(t, state, tag == 26))
                    return false;
                break;
            case 5:
                t.word();
                [[fallthrough]];
            case 28:
                state.layers.erase(t.word());
                break;
            case 7:
            case 34: {
                auto id = t.word();
                if (!id || shapes.count(id) || buttons.count(id) || !buttons[id].read(t, tag == 34))
                    return false;
                break;
            }
            case 9:
                state.background = t.color(false);
                break;
            case 12:
                if (!state.action.read(t))
                    return false;
                break;
            case 43: {
                string name = t.text();
                if (frames.size() >= total || !labels.emplace(name, int(frames.size())).second)
                    return false;
                break;
            }
            case 69:
                if (t.dword() & 8)
                    return false;
                break; // ActionScript 3
            case 24:
            case 41:
            case 63:
            case 64:
            case 65:
            case 77:
            case 86:
                break;
            default:
                return false;
            }
            if (!t.good)
                return false;
        }
        if (!complete || frames.size() != total || shapes.empty() || buttons.empty())
            return false;
        std::set<u32> displayed;
        for (auto &entry : frames) {
            if (!valid(entry.action))
                return false;
            for (auto &[depth, item] : entry.layers) {
                if (!shapes.count(item.id) && !buttons.count(item.id))
                    return false;
                if (buttons.count(item.id))
                    displayed.insert(item.id);
            }
        }
        bool input = false;
        for (auto &[id, button] : buttons) {
            bool hasHitRegion = false;
            for (auto &layer : button.layers) {
                if (!buttons.count(layer.id) && !shapes.count(layer.id))
                    return false;
                if (layer.flags & 8)
                    hasHitRegion = true;
            }
            for (auto &[flags, action] : button.triggers) {
                if (!valid(action))
                    return false;
                if (!displayed.count(id))
                    continue;
                const bool bound = ((flags & 12) && hasHitRegion) || (flags >> 9) == 13;
                if (bound && (action.changesFrame() || action.play != -1))
                    input = true;
            }
        }
        return input && go(0);
    }
    int destination(const Action &a) const {
        if (!a.label.empty())
            return labels.at(a.label);
        if (a.target >= 0)
            return a.target;
        return std::clamp(frame + a.relative, 0, int(frames.size()) - 1);
    }
    bool go(int target) {
        for (int limit = 0; limit < 128; ++limit) {
            frame = target;
            const auto &a = frames[frame].action;
            if (a.play >= 0)
                playing = a.play;
            if (!a.changesFrame())
                return true;
            target = destination(a);
            if (frame == target)
                return true;
        }
        return false;
    }
    bool paints(Canvas &c, const Instance &item, Matrix parent, u32 state, int level = 0) const {
        if (level > 12 || (c.budget -= 64) <= 0)
            return false;
        auto m = parent.then(item.transform);
        if (auto it = shapes.find(item.id); it != shapes.end())
            return c.draw(it->second, m);
        auto button = buttons.find(item.id);
        if (button == buttons.end())
            return false;
        for (auto &layer : button->second.layers)
            if (layer.flags & state && !paints(c, layer, m, state, level + 1))
                return false;
        return true;
    }
    bool render(u32 *pixels) const {
        const auto &current = frames[frame];
        std::fill_n(pixels, size_t(width) * height, current.background);
        Canvas c{width, height, pixels};
        for (auto &[depth, item] : current.layers)
            if (!paints(c, item, projection, pressed == int(depth) ? 4 : 1))
                return false;
        return true;
    }
    int hit(int x, int y) const {
        Canvas c{width, height, nullptr, x, y};
        const auto &layers = frames[frame].layers;
        for (auto p = layers.rbegin(); p != layers.rend(); ++p) {
            if (!buttons.count(p->second.id))
                continue;
            if (!paints(c, p->second, projection, 8))
                return -1;
            if (c.hit)
                return int(p->first);
        }
        return -1;
    }
    bool fire(int depth, unsigned event) {
        const auto &display = frames[frame].layers;
        for (auto &[slot, item] : display) {
            if (depth >= 0 && slot != unsigned(depth))
                continue;
            const auto it = buttons.find(item.id);
            if (it == buttons.end())
                continue;
            for (auto &[flags, action] : it->second.triggers) {
                if (event == 13 ? (flags >> 9) != 13 : !(flags & event))
                    continue;
                if (action.play >= 0)
                    playing = action.play;
                return !action.changesFrame() || go(destination(action));
            }
        }
        return true;
    }
};
} // namespace flash
