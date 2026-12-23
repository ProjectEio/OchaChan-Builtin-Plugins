#pragma once
#include "runtime/scene_state.hpp"
#include <charconv>
extern "C" {
#include "../vendor/WjCryptLib_Md5.h"
}

namespace xuse {
using namespace ocha::playback;
// yy487/VisualNoveltools xuse: scenario.rs (CD) and xuse_scrpiler.py (SMK CD3).
// Both variants store counted CP932 strings. Addresses and instruction widths differ.
struct Script : Resources {
    struct Page {
        string text;
        vector<Choice> links;
    };
    struct Link {
        u32 line, column, count, target;
    };
    vector<Page> pages;
    size_t strings = 0;
    static string decode(const u8 *data, u32 n) {
        if (n > 4096)
            return {};
        string raw(n, '\0');
        for (u32 j = 0; j < n; ++j) {
            auto byte = data[j] ^ 0x53;
            if (byte < 32 && byte != 10 && byte != 13)
                return {};
            raw[j] = char(byte);
        }
        return utf8(raw);
    }
    static string label(const string &s, u32 first, u32 length) {
        if (!first || !length)
            return {};
        u32 col = 0;
        auto begin = s.size();
        for (size_t i = 0; i <= s.size(); ++i) {
            if (i < s.size() && (u8(s[i]) & 0xc0) == 0x80)
                continue;
            if (++col == first)
                begin = i;
            if (col == first + length && begin < i)
                return s.substr(begin, i - begin);
        }
        return {};
    }
    static bool layout(const Bytes &b) {
        if (b.size() < 332 || b.size() > 32u << 20)
            return false;
        u32 n = le(b.data() + 292), code = le(b.data() + 296), data = le(b.data() + 300);
        return n <= 65536 && code && code % 12 == 0 && code <= 12u * 262144 &&
               320ull + 12ull * n + code + data == b.size();
    }
    bool cd(const Bytes &b, string_view file) {
        if (!layout(b))
            return false;
        MD5_HASH sum{};
        Md5Calculate(b.data(), u32(b.size() - 16), &sum);
        if (memcmp(sum.bytes, b.data() + b.size() - 16, 16))
            return false;
        // A numbered CD can only resolve local hyperlinks. The first table
        // entry can refer to another scenario, so it cannot establish identity.
        file.remove_prefix(file.rfind('/') + 1);
        auto stem = file.substr(0, file.rfind('.'));
        u32 scenario = 0;
        auto result = from_chars(stem.data(), stem.data() + stem.size(), scenario);
        bool numbered = result.ec == errc{} && result.ptr == stem.data() + stem.size();
        u32 count = le(b.data() + 292), size = le(b.data() + 296), length = le(b.data() + 300);
        auto table = b.data() + 304;
        auto code = table + 12 * count, data = code + size;
        vector<int> labels(size / 12, -1);
        vector<Link> pending;
        vector<string> lines;
        size_t blockBytes = 0;
        Page page;
        auto flush = [&]() {
            if (page.text.empty() || page.text.size() > 16384 || pages.size() >= 65536)
                return false;
            for (const auto &link : pending) {
                if (link.line >= lines.size())
                    return false;
                auto caption = label(lines[link.line], link.column, link.count);
                if (caption.empty() || caption.size() > 256)
                    return false;
                page.links.push_back({std::move(caption), int(link.target)});
            }
            pages.push_back(std::move(page));
            page = {};
            lines.clear();
            pending.clear();
            blockBytes = 0;
            return true;
        };
        for (u32 pc = 0; pc < size; pc += 12) {
            u32 op = le16(code + pc), mode = le16(code + pc + 2), at = le(code + pc + 4);
            if (lines.empty())
                labels[pc / 12] = int(pages.size());
            if (op == 0x53) {
                if (!flush())
                    return false;
                continue;
            }
            if (at > length)
                return false;
            auto p = data + at;
            if (op == 0x46) {
                if (length - at < 18 || pending.size() >= 8 || mode)
                    return false;
                u32 line = le16(p), idx = le(p + 10);
                if (!line || idx >= count || le(p + 6) != 0)
                    return false;
                auto target = table + idx * 12;
                // Only links within a single scenario can be followed without its label database.
                if (!numbered || le(target) != scenario || le(p + 14) != 0)
                    return false;
                u32 dest = le(target + 8);
                if (dest >= size || dest % 12)
                    return false;
                pending.push_back(
                    {u32(lines.size()) + line - 1, le16(p + 2), le16(p + 4), dest / 12});
                continue;
            }
            if ((op != 0x40 && op != 0x41) || (mode != 0x12 && mode != 0x13) || length - at < 24)
                return false;
            u32 span = le(p + 4), parts = le(p + 12);
            if (span < 8 || span > length - at - 16 || !parts || parts > 256 ||
                parts <= unsigned(mode == 0x13))
                return false;
            // This subset requires a complete empty ruby section.
            if (le(p + 8 + span) != 4 || le(p + 12 + span) != 0)
                return false;
            u32 cur = 16;
            for (u32 i = 0; i < parts; i++) {
                if (cur > 8 + span || 8 + span - cur < 4)
                    return false;
                u32 n = le(p + cur);
                cur += 4;
                if (n > 8 + span - cur)
                    return false;
                string part = decode(p + cur, n);
                cur += n;
                if (n && part.empty())
                    return false;
                blockBytes += part.size() + 1;
                strings += part.size() + 1;
                if (blockBytes > 16384 || strings > 32u << 20)
                    return false;
                if (!page.text.empty())
                    page.text += '\n';
                if (i == 0 && mode == 0x13) {
                    if (!part.empty())
                        page.text += "【" + part + "】";
                } else {
                    page.text += part;
                    lines.push_back(std::move(part));
                }
            }
            if (cur != 8 + span)
                return false;
        }
        if ((!lines.empty() || !pending.empty()) && !flush())
            return false;
        for (auto &p : pages)
            for (auto &ch : p.links) {
                int dest = labels[ch.result];
                if (dest < 0 || size_t(dest) >= pages.size())
                    return false;
                ch.result = dest;
            }
        return !pages.empty();
    }

    static uint16_t crc(uint16_t n, u8 value) {
        n ^= uint16_t(value << 8);
        for (unsigned i = 0; i < 8; ++i)
            n = uint16_t((n << 1) ^ ((n & 0x8000) ? 0x1021 : 0));
        return n;
    }
    static bool valid(const u8 *p, u32 n) {
        uint16_t check = 0;
        while (n--)
            check = crc(check, *p++);
        return !check;
    }
    bool cd3(const Bytes &b) {
        if (b.size() < 60 || b.size() > 32u << 20 || memcmp(b.data(), "SMK ", 4) ||
            le(b.data() + 4) != 0x10000 || !valid(b.data(), 42))
            return false;
        // The three symbol blocks have independent CRCs. Offsets are raw, lengths
        // and payloads are in the same byte representation as CD3 strings.
        u32 cursor = 42;
        for (unsigned i = 0; i < 3; i++) {
            u32 count = le(b.data() + 8 + i * 8), n = le(b.data() + 12 + i * 8);
            if (cursor + 2 > b.size() || n > b.size() - cursor - 2 || count > 65536)
                return false;
            auto limit = cursor + n;
            uint16_t check = 0;
            for (u32 j = 0; j < count; ++j) {
                if (limit - cursor < 8)
                    return false;
                auto len = le(b.data() + cursor + 4) ^ 0x53535353u;
                if (len > limit - cursor - 8)
                    return false;
                for (u32 a = 0; a < 8 + len; ++a)
                    check = crc(check, b[cursor++] ^ (a < 4 ? 0 : 0x53));
            }
            if (cursor != limit || crc(crc(check, b[cursor]), b[cursor + 1]))
                return false;
            cursor += 2;
        }
        auto size = le(b.data() + 32), length = le(b.data() + 36);
        if (!size || size % 8 || size / 8 > 65536 || u64(cursor) + size + 4 + length != b.size())
            return false;
        auto code = b.data() + cursor, data = code + size + 2;
        if (!valid(code, size + 2) || !valid(data, length + 2))
            return false;
        u32 consumed = 0, pc = 0;
        while (pc < size) {
            // A 05 literal alone is not dialogue. Only 01 (narration) and 3C
            // (speaker and body) give it display semantics. Both begin with 03.
            u32 op = le16(code + pc), total = le16(code + pc + 2), lines = le16(code + pc + 4),
                extra = le16(code + pc + 6);
            pc += 8;
            if ((op != 1 && op != 0x3c) || lines <= unsigned(op == 0x3c) || lines > 128 ||
                total != lines + extra + 1 || total > (size - pc) / 8 || extra)
                return false;
            if (le16(code + pc) != 3 || le(code + pc + 4) != consumed || length - consumed < 8)
                return false;
            consumed += 8;
            pc += 8;
            Page page;
            for (u32 i = 0; i < lines; ++i, pc += 8) {
                auto n = le16(code + pc + 2);
                u32 at = le(code + pc + 4);
                if (le16(code + pc) != 5 || at != consumed || n > length - consumed)
                    return false;
                auto part = decode(data + at, n);
                if (part.empty() || page.text.size() + part.size() > 16384)
                    return false;
                if (i)
                    page.text += '\n';
                if (!i && op == 0x3c)
                    page.text += "【" + part + "】";
                else
                    page.text += part;
                consumed += n;
            }
            pages.push_back(std::move(page));
        }
        return consumed == length;
    }
};

struct Player {
    static constexpr int width = 1280, height = 720;
    const Script *script = nullptr;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    bool ended = false;
    bool visit(u32 pc, bool menu = false) {
        if (!script || pc >= script->pages.size())
            return false;
        const auto &page = script->pages[pc];
        if (menu && page.links.empty())
            return false;
        // The reader uses separate dialogue and selection views. Save the view as well as the page.
        mark.page = pc * 2 + (menu ? 2 : 1);
        text = menu ? string{} : page.text;
        choices = menu ? page.links : vector<Choice>{};
        return true;
    }
    bool step(int choice = -1) {
        if (ended || !script)
            return false;
        if (!choices.empty())
            return size_t(choice) < choices.size() && visit(choices[choice].result);
        if (choice != -1)
            return false;
        if (mark.page && !script->pages[(mark.page - 1) / 2].links.empty())
            return visit((mark.page - 1) / 2, true);
        if ((mark.page + 1) / 2 >= script->pages.size()) {
            ended = true;
            return false;
        }
        return visit((mark.page + 1) / 2);
    }
    bool restore(const Script &s, const string &, const Bookmark &save) {
        script = &s;
        return save.page && !save.count && visit((save.page - 1) / 2, (save.page & 1) == 0);
    }
};
} // namespace xuse
