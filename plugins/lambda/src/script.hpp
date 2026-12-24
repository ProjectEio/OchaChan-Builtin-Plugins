#pragma once
#include "texture.hpp"
#include <charconv>
#include <set>

namespace lambda_cls {
inline string field(Slice bytes, bool terminated) {
    auto end = find(bytes.begin(), bytes.end(), u8(0));
    if (end == bytes.begin() || (terminated && end == bytes.end()) ||
        any_of(end, bytes.end(), [](u8 c) { return c != 0; }))
        return {};
    auto text = utf8(
        string_view(reinterpret_cast<const char *>(bytes.data()), size_t(end - bytes.begin())));
    if (text.find("\xef\xbf\xbd") != text.npos)
        return {};
    return text;
}
inline bool keyName(string_view key) {
    return !key.empty() && key.size() <= 120 && key != "." && key != ".." &&
           key.find_first_of(":/\\\r\n\t") == key.npos;
}
enum class Op : u32 {
    Exit = 5,
    NewLine = 6,
    Page = 7,
    Wait = 8,
    Compact = 0x12,
    EndCompact = 0x13,
    Begin = 0x19,
    End = 0x1a,
    Window = 0x1b,
    Hide = 0x1c,
    BeginChange = 0x2b,
    Commit = 0x2c,
    Duration = 0x2e,
    ActorCount = 0x34,
    Focus = 0x37,
    Clear = 0x38,
    Show = 0x39,
    Close = 0x3a,
    Voice = 0x3b,
    Background = 0x3e,
    Actor = 0x3f,
    Name = 0x40,
    EndName = 0x41,
    SkipStart = 0x42,
    SkipEnd = 0x43,
    Music = 0x44,
    Color = 0x46,
    Alpha = 0x47,
    Overlay = 0x48,
    ClearOverlay = 0x49,
    Text = 0x10000
};
struct Code {
    Op op;
    u32 arg = 0;
    string value;
};
using Section = vector<Code>;
struct Unit {
    map<string, Section> sections;
    static bool read(Slice area, Section &commands) {
        if (area.empty() || area.size() % 2)
            return false;
        size_t pc = 0;
        bool insideName = false, exited = false;
        int compact = 0;
        while (pc < area.size()) {
            if (commands.size() > 65535 || area.size() - pc < 2)
                return false;
            auto start = pc;
            u32 op = le16(area.data() + pc);
            pc += 2;
            if (op > 255) {
                if (exited)
                    return false;
                // CP932 display strings are made of complete two-byte character
                // units. Command words have a zero high byte and stay in the stream.
                while (pc < area.size() && area[pc + 1] != 0)
                    pc += 2;
                string text = field(area.subspan(start, pc - start), false);
                if (text.empty())
                    return false;
                commands.push_back({Op::Text, 0, std::move(text)});
                continue;
            }
            Code c{Op(op), 0, {}};
            if (insideName && c.op != Op::EndName)
                return false;
            if (exited && c.op != Op::Page && c.op != Op::End)
                return false;
            auto number = [&](int bytes) {
                if (area.size() - pc < unsigned(bytes))
                    return false;
                c.arg = bytes == 2 ? le16(area.data() + pc) : le(area.data() + pc);
                pc += bytes;
                return true;
            };
            switch (c.op) {
            case Op::Begin:
            case Op::End:
            case Op::Window:
            case Op::Hide:
            case Op::NewLine:
            case Op::Page:
            case Op::Commit:
            case Op::Show:
            case Op::Close:
            case Op::SkipStart:
            case Op::SkipEnd:
            case Op::Overlay:
            case Op::ClearOverlay:
                break;
            case Op::Compact:
                if (compact)
                    return false;
                compact = 1;
                break;
            case Op::EndCompact:
                if (!compact)
                    return false;
                compact = 0;
                break;
            case Op::Exit:
                if (exited || compact)
                    return false;
                exited = true;
                break;
            case Op::Wait:
            case Op::Duration:
                if (!number(4) || c.arg > 60000)
                    return false;
                break;
            case Op::BeginChange:
                if (!number(4) || c.arg > 1)
                    return false;
                break;
            case Op::ActorCount:
                if (!number(4) || c.arg > 3)
                    return false;
                break;
            case Op::Color:
                if (!number(4) || c.arg > 0xffffff)
                    return false;
                break;
            case Op::Alpha:
                if (!number(4) || c.arg > 255)
                    return false;
                break;
            case Op::Focus:
            case Op::Clear:
                if (!number(2) || c.arg > 31)
                    return false;
                break;
            case Op::Actor:
            case Op::Background:
            case Op::Voice:
            case Op::Music: {
                if (c.op == Op::Actor && (!number(2) || c.arg > 31))
                    return false;
                if (area.size() - pc < 2)
                    return false;
                unsigned words = le16(area.data() + pc);
                pc += 2;
                // The voice instruction size includes opcode and count. Image
                // resource lengths cover the padded name alone.
                if (c.op == Op::Voice) {
                    if (words < 3)
                        return false;
                    words -= 2;
                }
                if (!words || words > 64 || words * 2 > area.size() - pc)
                    return false;
                auto name = field(area.subspan(pc, words * 2), true);
                if (!keyName(name))
                    return false;
                if (c.op == Op::Actor || c.op == Op::Background)
                    name = "CID_" + name;
                c.value = lower(std::move(name));
                pc += words * 2;
                break;
            }
            case Op::Name:
                insideName = true;
                break;
            case Op::EndName:
                if (!insideName || commands.empty() || commands.back().op != Op::Text)
                    return false;
                insideName = false;
                break;
            default:
                return false;
            }
            commands.push_back(std::move(c));
        }
        if (commands.size() < 4 || commands.front().op != Op::Begin ||
            commands.back().op != Op::End || !exited)
            return false;
        size_t end = commands.size();
        while (end && commands[end - 1].op == Op::End)
            --end;
        return end >= 2 && commands[end - 1].op == Op::Page && commands[end - 2].op == Op::Exit;
    }
    bool parse(Slice bytes) {
        if (bytes.size() < 0x40 || bytes.size() > 8u << 20)
            return false;
        auto p = bytes.data();
        if (memcmp(p, "CLS\0", 4) || le(p + 4) != 0x20040801 || le(p + 8) != 64 ||
            le(p + 12) != bytes.size())
            return false;
        u32 text = le(p + 32), code = le(p + 36), index = le(p + 44), labels = le(p + 48);
        if (text < 64 || code < text || code >= index || index >= labels ||
            labels > bytes.size() - 4 || (code | index | labels) & 1)
            return false;
        u32 count = le(p + labels);
        if (!count || count > 8192 || u64(index) + count * 4 != labels ||
            u64(labels) + 4 + count * 64 != bytes.size())
            return false;
        for (u32 i = 0; i < count; ++i) {
            u32 at = labels + 4 + i * 64;
            auto offset = le(p + index + 4 * i);
            auto next = i + 1 < count ? le(p + index + 4 * i + 4) : index - code;
            if ((!i && offset) || next > index - code || offset >= next || (offset & 1) ||
                le(p + at) != offset || le(p + at + 4) != 1)
                return false;
            auto name = lower(field(bytes.subspan(at + 16, 48), false));
            if (!keyName(name))
                return false;
            auto [it, added] = sections.try_emplace(name);
            if (!added || !read(bytes.subspan(code + offset, next - offset), it->second))
                return false;
        }
        return true;
    }
};
} // namespace lambda_cls
