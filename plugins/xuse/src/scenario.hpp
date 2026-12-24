#pragma once
#include "smk.hpp"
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
        bool terminal = false;
    };
    struct Link {
        u32 line, column, count, target;
    };
    vector<Page> pages;
    // Code offsets in a CD hyperlink refer to the destination scenario's
    // instruction stream. Resolve only after all scenario bounds are known.
    map<u32, vector<int>> entries;
    vector<pair<u32, u32>> targets;
    size_t strings = 0;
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
    bool cd(const Bytes &b, u32 scenario) {
        if (!layout(b))
            return false;
        MD5_HASH sum{};
        Md5Calculate(b.data(), u32(b.size() - 16), &sum);
        if (memcmp(sum.bytes, b.data() + b.size() - 16, 16))
            return false;
        if (entries.contains(scenario))
            return false;
        auto base = pages.size();
        u32 count = le(b.data() + 292), size = le(b.data() + 296), length = le(b.data() + 300);
        auto table = b.data() + 304;
        auto code = table + 12 * count, data = code + size;
        auto &labels = entries[scenario];
        labels.assign(size / 12, -1);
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
            if (lines.empty() && pending.empty())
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
                u32 dest = le(target + 8);
                if (scenario == UINT32_MAX || le(p + 14) != 0 || dest % 12 ||
                    targets.size() >= 524288)
                    return false;
                pending.push_back(
                    {u32(lines.size()) + line - 1, le16(p + 2), le16(p + 4), u32(targets.size())});
                targets.emplace_back(le(target), dest / 12);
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
        if (pages.size() == base)
            return false;
        pages.back().terminal = true;
        return true;
    }
    bool resolve() {
        for (auto &p : pages) {
            for (auto &link : p.links) {
                auto [id, pc] = targets.at(size_t(link.result));
                auto it = entries.find(id);
                if (it == entries.end() || pc >= it->second.size())
                    return false;
                int dest = it->second[pc];
                if (dest < 0 || size_t(dest) >= pages.size())
                    return false;
                link.result = dest;
            }
        }
        entries.clear();
        vector<pair<u32, u32>>().swap(targets);
        return !pages.empty();
    }
};
} // namespace xuse
