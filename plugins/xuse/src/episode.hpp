#pragma once
#include "smk.hpp"
#include <charconv>
namespace xuse {
// Early Xuse scenarios use local byte offsets in a 4-byte label table,
// followed by fixed 8-byte commands and a separate counted data region.
struct Episode {
    struct Cmd {
        u32 op = 0, mode = 0, value = 0;
        int lo() const { return int16_t(value); }
        int hi() const { return int16_t(value >> 16); }
    };
    vector<u32> labels;
    vector<Cmd> code;
    map<u32, string> pages, captions;
    map<u32, u32> voices;
    map<u32, array<int, 5>> effects;
    map<u32, vector<string>> menus;
    u32 number = 0;
    bool extended = false;
    string issue;
    static bool layout(const Bytes &b) {
        if (b.size() < 12 || b.size() > 32u << 20)
            return false;
        auto n = le(b.data()), instructions = le(b.data() + 4), data = le(b.data() + 8);
        return !(n % 4) && !(instructions % 8) && n / 4 <= 65536 && instructions / 8 <= 262144 &&
               12ull + n + instructions + data == b.size();
    }
    bool fail(u32 pc, string why) {
        if (issue.empty())
            issue = "CD " + to_string(number) + "+" + to_string(pc * 8) + " " + why;
        return false;
    }
    static bool plain(string &out, const u8 *bytes, u32 n) {
        for (u32 i = 0; i < n; ++i) {
            u8 c = bytes[i];
            if (c < 32 && c != 10 && c != 13 && c != 9)
                return false;
            if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc)) {
                if (++i >= n || bytes[i] < 0x40 || bytes[i] > 0xfc || bytes[i] == 0x7f)
                    return false;
            } else if (c >= 0x80 && (c < 0xa1 || c > 0xdf))
                return false;
        }
        out = utf8(string_view(reinterpret_cast<const char *>(bytes), n));
        return !n || !out.empty();
    }
    bool parse(const Bytes &b, u32 id, bool cd) {
        extended = cd;
        number = id;
        if (!layout(b))
            return fail(0, "文件长度不符");
        auto n = le(b.data()), length = le(b.data() + 4), size = le(b.data() + 8);
        auto table = b.data() + 12, cmd = table + n, raw = cmd + length;
        for (u32 i = 0; i < n; i += 4) {
            auto target = le(table + i);
            if (target % 8 || target >= length)
                return fail(0, "标签位置无效");
            labels.push_back(target / 8);
        }
        size_t budget = 0;
        for (u32 i = 0; i < length; i += 8) {
            u32 op = le16(cmd + i), mode = le16(cmd + i + 2), v = le(cmd + i + 4), pc = i / 8;
            code.push_back({op, mode, v});
            if ((op == 0x31 || op == 0x32 || (op >= 0x34 && op <= 0x37)) && mode >= labels.size())
                return fail(pc, "分支标签越界");
            if (!cd && op == 0x1c) {
                if (v > 1000000)
                    return fail(pc, "语音编号无效");
                voices[pc] = v;
            }
            if (cd && op == 9) {
                if (v > size || size - v < 12)
                    return fail(pc, "转场参数越界");
                for (int j = 0; j < 3; ++j)
                    effects[pc][j] = int32_t(le(raw + v + 4 * j));
            }
            if (cd && op == 0x6c) {
                if (v > size || size - v < 20)
                    return fail(pc, "背景操作越界");
                for (int j = 0; j < 5; ++j)
                    effects[pc][j] = int32_t(le(raw + v + 4 * j));
            }
            bool menu = op == 0x1e || op == 0x1f;
            bool dialogue = op == 1 || (cd && op == 0x6f);
            if (!dialogue && !menu && op != 0x24)
                continue;
            if (v > size)
                return fail(pc, "数据偏移越界");
            u32 pos = v;
            if (op == 0x24) {
                if (!mode || mode > 1024)
                    return fail(pc, "标题长度无效");
                u32 span = cd ? mode : mode - 1;
                if (size - pos < span)
                    return fail(pc, "标题越界");
                string title;
                while (span && (raw[pos + span - 1] == ' ' || !raw[pos + span - 1]))
                    --span;
                if (span && plain(title, raw + pos, span))
                    captions.emplace(pc, std::move(title));
                continue;
            }
            u32 count = mode;
            bool named = false;
            if (dialogue) {
                if (size - pos < (cd ? 12 : 4))
                    return fail(pc, "对话头越界");
                if (cd) {
                    if (mode > 1)
                        return fail(pc, "角色模式无效");
                    if (op == 0x6f) {
                        auto voice = le(raw + pos);
                        if (!voice || voice > 1000000)
                            return fail(pc, "语音编号无效");
                        voices[pc] = voice - 1;
                    }
                    named = mode == 1;
                    pos += 8;
                }
                count = le(raw + pos);
                pos += 4;
                if (!cd && count >= 100) {
                    named = true;
                    count -= 100;
                }
            }
            if (!count || count > 128 || (menu && count > 16))
                return fail(pc, "文本段数量无效");
            string page;
            for (u32 j = 0; j < count; ++j) {
                if (size - pos < 4)
                    return fail(pc, "文本长度越界");
                auto bytes = le(raw + pos);
                pos += 4;
                if (bytes > 4096 || bytes > size - pos)
                    return fail(pc, "文本数据越界");
                string s;
                if (cd)
                    s = decode(raw + pos, bytes);
                else if (!plain(s, raw + pos, bytes))
                    return fail(pc, "CP932 文本无效");
                if (bytes && s.empty())
                    return fail(pc, "文本编码不支持");
                pos += bytes;
                if ((budget += s.size()) > 32u << 20)
                    return fail(pc, "文本总量超限");
                if (menu) {
                    if (s.empty() || s.size() > 1024)
                        return fail(pc, "菜单选项无效");
                    menus[pc].push_back(std::move(s));
                } else {
                    if (!page.empty())
                        page += '\n';
                    if (!j && named && !s.empty())
                        page += "【" + s + "】";
                    else
                        page += s;
                }
            }
            if (dialogue) {
                if (page.empty() || page.size() > 16384)
                    return fail(pc, "空对话或对话过长");
                pages.emplace(pc, std::move(page));
            }
        }
        return true;
    }
};
} // namespace xuse
