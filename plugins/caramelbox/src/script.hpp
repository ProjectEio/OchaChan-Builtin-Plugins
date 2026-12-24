#pragma once
#include "archive.hpp"
#include "runtime/scene_state.hpp"

namespace caramel {
// Offsets, string and variable indices refer to different tables. Keep
// addresses as byte offsets until the second pass has checked every target.
enum class Op : u8 {
    Message = 0,
    Choice = 1,
    Jump = 4,
    Call = 6,
    Return = 8,
    LocalCall = 9,
    LocalReturn = 10,
    If = 11,
    Set = 13,
    End = 15,
    Transfer = 17,
    Random = 18,
    Auto = 19,
    ClearText = 20,
    Screen = 0x16,
    FadeIn = 0x17,
    FadeOut = 0x18,
    Background = 0x1c,
    ClearBackground = 0x1e,
    Event = 0x1f,
    Show = 0x21,
    Actor = 0x22,
    Remove = 0x24,
    Arrange = 0x25,
    Focus = 0x26,
    Shake = 0x27,
    Flash = 0x2a,
    Pan = 0x2b,
    Zoom = 0x2c,
    WaitZoom = 0x2d,
    Transition = 0x2e,
    Image = 0x31,
    Free = 0x32,
    Alpha = 0x33,
    WaitAlpha = 0x34,
    Move = 0x35,
    BeginMotion = 0x39,
    EndMotion = 0x3a,
    WaitMotion = 0x3d,
    Animate = 0x3e,
    WaitAnimation = 0x3f,
    Voice = 0x43,
    Music = 0x48,
    FadeMusic = 0x49,
    NextMusic = 0x4a,
    Sound = 0x4c,
    FadeSound = 0x4d,
    Cue = 0x4f,
    Wait = 0x50,
    Delay = 0x51,
    Day = 0x54
};
struct Value {
    u8 kind = 2;
    int index = 0;
    bool parse(const u8 *p, size_t globals, size_t locals, bool write = false) {
        kind = p[0];
        index = int16_t(le16(p + 1));
        if (kind == 2)
            return !write;
        return kind < 2 && index >= 0 && size_t(index) < (kind ? locals : globals);
    }
};
struct Test {
    Value left, right;
    u8 comparison = 0;
};
struct Alternative {
    string label;
    Value enabled;
    u32 dest = 0;
};
struct Instruction {
    Op op{};
    u32 dest = 0;
    array<int, 6> arg{};
    array<string, 4> names;
    vector<Alternative> choices;
    vector<Test> tests;
    Value target, lhs, rhs;
};
struct Unit {
    string file;
    Bytes code;
    vector<string> variables, text, encoded;
    map<string, u32> labels;
    map<u32, Instruction> instructions;
    bool read(const string &name, const Bytes &raw) {
        if (raw.size() < 41 || memcmp(raw.data(), "_bcs", 4) || le(raw.data() + 4) != 0x85)
            return false;
        file = name;
        Cursor c{raw, 8};
        u32 length, count;
        if (!c.word(length) || !length || length > (4u << 20) || length > c.left())
            return false;
        auto start = c.take(length);
        code.assign(start, start + length);
        if (!c.word(count) || count > 32768)
            return false;
        set<string> unique;
        for (u32 i = 0; i < count; ++i) {
            string v;
            if (!c.stringZ(v) || v.empty() || !unique.insert(lower(v)).second)
                return false;
            variables.push_back(lower(std::move(v)));
        }
        if (!c.word(count) || count > 100000)
            return false;
        for (u32 i = 0; i < count; ++i) {
            u32 row, addr;
            string label;
            if (!c.word(row) || !c.word(addr) || addr >= length || !c.stringZ(label) ||
                label.empty() || !labels.emplace(lower(std::move(label)), addr).second)
                return false;
        }
        if (!c.take(16) || !c.word(count) || count > 65536 || c.left() < (count + 1) * 4)
            return false;
        auto table = c.take((count + 1) * 4);
        if (le(table) || le(table + 4 * count) != c.left())
            return false;
        for (u32 i = 0; i < count; ++i) {
            auto p = le(table + 4 * i), q = le(table + 4 * i + 4);
            if (q <= p || q > c.left() || q - p > 16384)
                return false;
            auto ptr = raw.data() + c.at + p;
            if (ptr[q - p - 1] != 0 || memchr(ptr, 0, q - p - 1))
                return false;
            auto s = utf8(string_view((const char *)ptr, q - p - 1));
            if (s.find("\xef\xbf\xbd") != string::npos)
                return false;
            encoded.emplace_back((const char *)ptr, q - p - 1);
            text.push_back(std::move(s));
        }
        return true;
    }
    static unsigned length(Op op) {
        switch (op) {
        case Op::Return:
        case Op::LocalReturn:
        case Op::End:
        case Op::ClearText:
        case Op::WaitZoom:
        case Op::WaitAlpha:
        case Op::BeginMotion:
        case Op::EndMotion:
        case Op::WaitMotion:
        case Op::WaitAnimation:
            return 1;
        case Op::Message:
        case Op::Call:
        case Op::Transfer:
        case Op::Auto:
        case Op::Transition:
        case Op::Free:
        case Op::Voice:
        case Op::FadeMusic:
        case Op::NextMusic:
        case Op::Wait:
        case Op::Delay:
        case Op::Day:
            return 3;
        case Op::Jump:
        case Op::LocalCall:
        case Op::FadeIn:
        case Op::ClearBackground:
        case Op::Show:
        case Op::Focus:
        case Op::Shake:
        case Op::FadeSound:
        case Op::Cue:
            return 5;
        case Op::Random:
        case Op::Background:
        case Op::Event:
        case Op::Remove:
        case Op::Pan:
        case Op::Music:
        case Op::Sound:
            return 7;
        case Op::FadeOut:
        case Op::Flash:
            return 8;
        case Op::Screen:
        case Op::Actor:
        case Op::Image:
        case Op::Alpha:
        case Op::Animate:
            return 9;
        case Op::Set:
            return 11;
        case Op::Move:
        case Op::Zoom:
        case Op::Arrange:
            return 13;
        default:
            return 0;
        }
    }
    bool decode(size_t globals) {
        Cursor cursor{code};
        size_t locals = variables.size();
        auto getText = [&](const u8 *p, string &out, bool empty = false) {
            auto n = le16(p);
            if (n >= text.size() || (!empty && text[n].empty()))
                return false;
            out = text[n];
            return true;
        };
        size_t stringBudget = 32u << 20;
        while (cursor.left()) {
            auto pc = u32(cursor.at);
            auto p = code.data() + pc;
            auto op = Op(*p);
            unsigned n = length(op);
            if (op == Op::Choice || op == Op::If) {
                if (cursor.left() < 2 || !p[1] || p[1] > 16)
                    return false;
                n = op == Op::If ? 6 + 7 * p[1] : 2 + 9 * p[1];
            }
            if (!n || !cursor.take(n) || instructions.size() >= 200000)
                return false;
            Instruction in;
            in.op = op;
            auto &a = in.arg;
            for (unsigned i = 0; i < 6 && i * 2 + 3 <= n; ++i)
                a[i] = int16_t(le16(p + i * 2 + 1));
            switch (op) {
            case Op::Jump:
            case Op::LocalCall:
                in.dest = le(p + 1);
                break;
            case Op::Message:
            case Op::Call:
            case Op::Transfer:
            case Op::Background:
            case Op::Event:
            case Op::Actor:
            case Op::Remove:
            case Op::Voice:
            case Op::Music:
            case Op::NextMusic:
            case Op::Sound:
            case Op::Cue:
            case Op::Day:
                if (!getText(p + 1, in.names[0]))
                    return false;
                break;
            case Op::Focus:
            case Op::Image:
            case Op::Animate:
                if (!getText(p + 3, in.names[0], op == Op::Focus))
                    return false;
                break;
            case Op::Arrange:
                for (int i = 0; i < 4; ++i)
                    if (!getText(p + 5 + 2 * i, in.names[i], true))
                        return false;
                break;
            case Op::If:
                for (u32 i = 0; i < p[1]; ++i) {
                    auto q = p + 2 + i * 7;
                    Test test;
                    if (!test.left.parse(q, globals, locals) ||
                        !test.right.parse(q + 4, globals, locals))
                        return false;
                    test.comparison = q[3];
                    if (q[3] != 2 && q[3] != 6 && q[3] != 7)
                        return false;
                    in.tests.push_back(test);
                }
                in.dest = le(p + n - 4);
                break;
            case Op::Choice:
                for (u32 i = 0; i < p[1]; ++i) {
                    auto q = p + 2 + i * 9;
                    Alternative item;
                    if (!getText(q, item.label) || item.label.size() > 512 ||
                        !item.enabled.parse(q + 2, globals, locals))
                        return false;
                    item.dest = le(q + 5);
                    in.choices.push_back(std::move(item));
                }
                break;
            case Op::Set:
            case Op::Random:
                if (!in.target.parse(p + 1, globals, locals, true) ||
                    !in.lhs.parse(p + 4, globals, locals))
                    return false;
                if (op == Op::Set && (!in.rhs.parse(p + 7, globals, locals) || p[10] != 0))
                    return false;
                break;
            case Op::FadeOut:
            case Op::Flash:
                a[1] = p[3];
                a[2] = p[4];
                a[3] = p[5];
                a[4] = le16(p + 6);
                break;
            case Op::Alpha:
                a[2] = int32_t(le(p + 5));
                break;
            case Op::Move:
                a[3] = int32_t(le(p + 7));
                break;
            default:
                break;
            }
            for (auto &s : in.names) {
                if (s.size() > stringBudget)
                    return false;
                stringBudget -= s.size();
                if (op != Op::Message)
                    s = lower(std::move(s));
            }
            instructions.emplace(pc, std::move(in));
        }
        for (auto &[key, addr] : labels)
            if (!instructions.contains(addr))
                return false;
        for (auto &[addr, in] : instructions) {
            if ((in.op == Op::Jump || in.op == Op::LocalCall || in.op == Op::If) &&
                !instructions.contains(in.dest))
                return false;
            for (auto &item : in.choices)
                if (!instructions.contains(item.dest))
                    return false;
        }
        return !instructions.empty() && instructions.rbegin()->second.op == Op::End;
    }
};
} // namespace caramel
