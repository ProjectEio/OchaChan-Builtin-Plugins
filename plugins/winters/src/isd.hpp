#pragma once
#include "runtime/scene_state.hpp"

namespace winters {
using namespace ocha::playback;

// IAGS_ISD_02 stores the offset of the LAST 8-byte instruction at +0x0c.
// An all-ones terminator separates code from four counted CRLF tables.
struct Unit {
    struct Command {
        unsigned op, a, b, c;
        bool is(unsigned id, unsigned x, unsigned y = 0, unsigned z = 0) const {
            return op == id && a == x && b == y && c == z;
        }
    };
    vector<Command> code;
    vector<string> labels, references, voices, messages;
    map<string, size_t> locations;
    bool parse(const Bytes &data) {
        if (data.size() < 48 || data.size() > 16u << 20 || memcmp(data.data(), "IAGS_ISD_02 ", 12))
            return false;
        size_t last = le(data.data() + 12);
        if (last < 16 || last % 8 || last > data.size() - 32 || last > (4u << 20) ||
            le(data.data() + last + 8) != UINT32_MAX || le(data.data() + last + 12) != UINT32_MAX)
            return false;
        size_t pos = last + 16;
        for (auto *table : {&labels, &references, &voices, &messages}) {
            if (data.size() - pos < 4)
                return false;
            size_t length = le(data.data() + pos);
            pos += 4;
            if (length > data.size() - pos)
                return false;
            string_view text(reinterpret_cast<const char *>(data.data() + pos), length);
            pos += length;
            while (!text.empty()) {
                size_t e = text.find("\r\n");
                if (!e || e > 4096 || table->size() >= 65536)
                    return false;
                auto row = text.substr(0, e);
                if (any_of(row.begin(), row.end(),
                           [](unsigned char c) { return c < 32 || c == 127; }))
                    return false;
                auto value = utf8(row);
                if (value.find("\xef\xbf\xbd") != string::npos || value.find('\0') != string::npos)
                    return false;
                table->push_back(std::move(value));
                text.remove_prefix(e + 2);
            }
        }
        if (pos != data.size())
            return false;
        for (size_t i = 16; i <= last; i += 8) {
            auto p = data.data() + i;
            Command cmd{le16(p), le16(p + 2), le16(p + 4), le16(p + 6)};
            if (cmd.op == 0x4e) {
                if (cmd.a >= labels.size() || cmd.b || cmd.c ||
                    !locations.emplace(labels[cmd.a], code.size()).second)
                    return false;
            }
            if (cmd.op == 0x40 && (cmd.a >= references.size() || cmd.b || cmd.c))
                return false;
            if (cmd.op == 0x60 || cmd.op == 0x68) {
                if (cmd.a >= messages.size() || cmd.c ||
                    (cmd.b != 0xffff && cmd.b >= voices.size()))
                    return false;
            }
            code.push_back(cmd);
        }
        return locations.size() == labels.size();
    }
    bool jump(size_t pc, size_t &target) const {
        if (pc >= code.size() || code[pc].op != 0x40)
            return false;
        auto found = locations.find(references[code[pc].a]);
        if (found == locations.end())
            return false;
        target = found->second;
        return true;
    }
    struct Menu {
        vector<Choice> answers;
        size_t end = 0;
    };
    // The first N-1 alternatives compare the one-based answer in register 1.
    // The final alternative is an unconditional jump. 007F closes each nested
    // test in reverse order. Never use the table order as the branch order.
    bool menu(size_t pc, Menu &out) const {
        if (pc >= code.size() || code[pc].op != 0x68 || code[pc].b != 0xffff)
            return false;
        string_view row = messages[code[pc].a];
        size_t n = count(row.begin(), row.end(), ',') + 1;
        if (n < 2 || n > 4 || code.size() - pc < 2 + 4 * (n - 1))
            return false;
        size_t cursor = pc + 1;
        vector<unsigned> tests;
        for (size_t i = 1; i <= n; ++i) {
            size_t next = row.find(',');
            auto label = row.substr(0, next);
            if (label.empty() || label.size() > 512)
                return false;
            row.remove_prefix(next == string_view::npos ? row.size() : next + 1);
            if (i < n) {
                auto cmp = code[cursor++];
                if (!cmp.is(0xc70, cmp.a, 1, unsigned(i)) ||
                    std::find(tests.begin(), tests.end(), cmp.a) != tests.end())
                    return false;
                tests.push_back(cmp.a);
            }
            size_t destination;
            if (!jump(cursor++, destination))
                return false;
            out.answers.push_back({string(label), int(destination)});
            if (i < n && !code[cursor++].is(0x7e, tests.back()))
                return false;
        }
        while (!tests.empty()) {
            if (!code[cursor++].is(0x7f, tests.back()))
                return false;
            tests.pop_back();
        }
        out.end = cursor;
        return true;
    }
};

struct Program : Resources {
    Unit unit;
    size_t unsupported = 0;
    map<size_t, Unit::Menu> menus;
    map<unsigned, string> speech;
    bool voice(unsigned id) {
        if (id == 0xffff || speech.contains(id))
            return true;
        auto stem = lower(unit.voices[id]);
        if (stem.size() > 128 || stem.find_first_of("/\\:.") != string::npos)
            return false;
        auto clip = find(stem + ".ogg");
        array<u8, 36> h{};
        if (!clip || clip->size < h.size() ||
            ocha::runtime::readFileAt(clip->path.c_str(), clip->offset, h.data(), h.size()) !=
                int(h.size()) ||
            memcmp(h.data(), "OggS\0", 5) || !(h[5] & 2) || size_t(h[26]) + 34 > clip->size)
            return false;
        u8 signature[7];
        if (ocha::runtime::readFileAt(clip->path.c_str(), clip->offset + 27 + h[26], signature,
                                      7) != 7 ||
            memcmp(signature, "\1vorbis", 7))
            return false;
        speech.emplace(id, std::move(stem));
        return true;
    }
    bool parse(const Bytes &data) {
        if (!unit.parse(data))
            return false;
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        for (size_t i = 0; i < unit.code.size();) {
            auto cmd = unit.code[i];
            switch (cmd.op) {
            case 0x4e:
                break;
            case 0x40: {
                size_t target;
                if (!unit.jump(i, target))
                    return false;
                break;
            }
            case 0x60:
                if (!voice(cmd.b))
                    return false;
                break;
            case 0x68: {
                auto &m = menus[i];
                if (!unit.menu(i, m))
                    return false;
                i = m.end;
                continue;
            }
            default:
                unsupported = 16 + i * 8;
                return false;
            }
            ++i;
        }
        return validRoutes();
    }
    // Walk the control-flow graph once. Shared endings are common, so enumerating
    // every combination of choices is needlessly expensive. Refuse loops until
    // the condition/state instructions controlling them can also be executed.
    bool validRoutes() const {
        struct Depth {
            unsigned pages = 0, answers = 0;
        };
        struct Visit {
            size_t pc;
            bool leave;
        };
        const size_t end = unit.code.size();
        vector<u8> status(end + 1);
        vector<Depth> depth(end + 1);
        vector<Visit> pending{{0, false}};
        status[end] = 2;
        while (!pending.empty()) {
            auto [pc, leave] = pending.back();
            pending.pop_back();
            if (status[pc] == 2)
                continue;
            if (!leave && status[pc] == 1)
                return false;
            auto cmd = unit.code[pc];
            if (!leave) {
                status[pc] = 1;
                pending.push_back({pc, true});
            }
            auto edge = [&](size_t to) {
                if (!leave)
                    pending.push_back({to, false});
                else {
                    depth[pc].answers = max(depth[pc].answers, depth[to].answers);
                    depth[pc].pages = max(depth[pc].pages, depth[to].pages);
                }
            };
            if (cmd.op == 0x68) {
                for (auto &answer : menus.at(pc).answers)
                    edge(size_t(answer.result));
            } else if (cmd.op == 0x40) {
                size_t target;
                if (!unit.jump(pc, target))
                    return false;
                edge(target);
            } else
                edge(pc + 1);
            if (leave) {
                if (cmd.op == 0x68)
                    ++depth[pc].answers;
                if (cmd.op == 0x60 || cmd.op == 0x68)
                    ++depth[pc].pages;
                status[pc] = 2;
            }
        }
        return depth[0].pages && depth[0].pages <= 131072 &&
               depth[0].answers <= Bookmark{}.answers.size();
    }
};

struct Player {
    static constexpr int width = 800, height = 600;
    const Program *program = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    size_t pc = 0;
    bool ended = false;
    bool step(int answer = -1) {
        if (!program || ended)
            return false;
        if (!choices.empty()) {
            if (size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            pc = size_t(choices[answer].result);
            choices.clear();
        } else if (answer != -1)
            return false;
        text.clear();
        scene.voice.clear();
        auto &unit = program->unit;
        for (size_t steps = 0; steps <= unit.code.size(); ++steps) {
            if (pc == unit.code.size()) {
                ended = true;
                return false;
            }
            if (pc > unit.code.size())
                return false;
            auto cmd = unit.code[pc];
            switch (cmd.op) {
            case 0x4e:
                ++pc;
                break;
            case 0x40:
                if (!unit.jump(pc, pc))
                    return false;
                break;
            case 0x60:
                text = unit.messages[cmd.a];
                if (cmd.b != 0xffff)
                    scene.voice = program->speech.at(cmd.b);
                ++mark.page;
                ++pc;
                return true;
            case 0x68:
                choices = program->menus.at(pc).answers;
                ++mark.page;
                return true;
            default:
                return false;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &save) {
        if (!save.page || save.page > 131072 || save.count > save.answers.size())
            return false;
        program = &p;
        while (mark.page < save.page) {
            if (!choices.empty() && mark.count >= save.count)
                return false;
            if (!step(choices.empty() ? -1 : save.answers[mark.count]))
                return false;
        }
        return mark.count == save.count;
    }
};
} // namespace winters
