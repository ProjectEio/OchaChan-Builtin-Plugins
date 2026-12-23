#pragma once
#include "script.hpp"

namespace ocha::mages {
struct Letter {
    u32 kind = 0, date = 0, time = 0, attachment = 999;
    string subject, contact, body;
    vector<u32> links;
    vector<string> keywords;
    bool incoming() const { return !(kind & 1); }
};
struct Tip {
    string category, title, reading, body, sortKey;
    int group = 9;
};
struct Attachment {
    u32 kind = 0;
    vector<u32> images, tones, articles;
    bool video() const { return kind == 0 || kind == 4; }
    size_t count() const { return video() ? 1 : images.size() + tones.size() + articles.size(); }
};
struct Timeline {
    u32 clearFrom = 999;
    bool inspectUnread = false;
    vector<pair<u32, u32>> actions;
};
struct Directory {
    vector<Letter> mail;
    vector<pair<string, string>> contacts;
    vector<Attachment> attachments;
    map<u32, vector<u32>> forumStops;
    vector<string> wallpaperNames, soundNames;
    vector<u32> tones;
    vector<Tip> tips;
    array<string, 12> tipHeaders;
    vector<vector<string>> threads;
    map<u32, vector<pair<u32, u32>>> forumTips;
    map<u32, vector<u32>> deliveries;
    map<u32, Timeline> timelines;
    vector<u32> unreadCheck;
    map<u32, array<u32, 5>> seeds;

    static bool field(const Sc3 &src, u32 index, string &out, vector<string> *keys = nullptr) {
        if (index >= (src.heap - src.strings) / 4)
            return false;
        auto at = src.strings + 4 * index;
        u32 pos = le(&src.bytes[at]);
        u32 end = at + 4 == src.heap ? u32(src.bytes.size()) : le(&src.bytes[at + 4]);
        if (pos < src.heap || pos >= end || end > src.bytes.size() || end - pos > 8192)
            return false;
        size_t start = string::npos;
        while (pos < end) {
            u8 c = src.bytes[pos++];
            if (c == 255)
                return pos == end;
            if (c >= 128) {
                if (c >= 146 || pos == end)
                    return false;
                out += char(c);
                out += char(src.bytes[pos++]);
            } else if (!c) {
                out += char(0);
            } else if (c == 9) {
                start = out.size();
            } else if (c == 11 && start != string::npos) {
                if (keys && start < out.size())
                    keys->push_back(out.substr(start));
                start = string::npos;
            } else if (c == 4) {
                if (pos + 3 > end || src.bytes[pos] < 128 || src.bytes[pos] >= 160 ||
                    src.bytes[pos + 1] || src.bytes[pos + 2])
                    return false;
                pos += 3;
            } else
                return false;
        }
        return false;
    }

    bool loadMail(const Sc3 &src) {
        if (!src.at(src.code, "\x10\x37\x04") || src.strings - src.code < 11)
            return false;
        u32 start = src.label(le16(&src.bytes[src.code + 7]));
        u32 limit = src.label(le16(&src.bytes[src.code + 3]));
        if (!start || limit < start || limit - start > 256)
            return false;
        u32 attachmentTable = src.label(le16(&src.bytes[src.code + 9]));
        if (!attachmentTable || attachmentTable + 22 * 4 > src.strings)
            return false;
        for (u32 i = 0; i < 22; ++i) {
            auto &item = attachments.emplace_back();
            auto data = &src.bytes[attachmentTable + i * 4];
            item.kind = le16(data);
            u32 table = le16(data + 2);
            // Kinds 0 and 4 are story events with no static attachment table.
            if (item.kind == 0 || item.kind == 4)
                continue;
            if (item.kind > 5)
                return false;
            u32 from = src.label(table), to = src.label(table + 1);
            const u32 stride = item.kind == 3 ? 6 : item.kind == 2 ? 2 : 4;
            if (!from || from + 2 >= to || to - from > 64 || (to - from - 2) % stride ||
                le16(&src.bytes[to - 2]) != 255)
                return false;
            for (u32 j = from; j < to - 2; j += stride) {
                u32 index = le16(&src.bytes[j]);
                if (item.kind == 2 && index < 11)
                    item.tones.push_back(index);
                else if (item.kind == 3 && index >= 10 && index <= 22)
                    item.articles.push_back(index);
                else if ((item.kind == 1 || item.kind == 5) && index < 16)
                    item.images.push_back(index);
                else
                    return false;
            }
        }
        for (u32 pos = src.label(102); pos && pos + 6 <= src.label(103); pos += 6)
            if (!field(src, le16(&src.bytes[pos + 2]), wallpaperNames.emplace_back()))
                return false;
        for (u32 pos = src.label(111); pos && pos + 8 <= src.label(112); pos += 8) {
            tones.push_back(le16(&src.bytes[pos + 2]));
            if (!field(src, le16(&src.bytes[pos + 4]), soundNames.emplace_back()))
                return false;
        }
        for (u32 pos = start + 2; pos + 4 <= limit; pos += 4) {
            auto &[name, number] = contacts.emplace_back();
            if (!field(src, le16(&src.bytes[pos]), name) ||
                !field(src, le16(&src.bytes[pos + 2]), number))
                return false;
        }
        u32 p = src.label(le16(&src.bytes[src.code + 3]));
        if (!p || src.strings - p < 2 || (src.strings - p - 2) % 30)
            return false;
        u32 count = (src.strings - p - 2) / 30;
        if (!count || count >= 999 || le16(&src.bytes[src.strings - 2]) != 255)
            return false;
        for (u32 i = 0; i < count; ++i, p += 30) {
            auto col = [&](int n) { return u32(le16(&src.bytes[p + n * 2])); };
            auto &item = mail.emplace_back();
            item.kind = col(0);
            item.date = col(1);
            item.time = col(2);
            item.attachment = col(3);
            if ((item.attachment != 999 && item.attachment >= attachments.size()) ||
                item.kind > 3 || !field(src, col(12), item.subject) ||
                !field(src, col(13), item.contact) ||
                !field(src, col(14), item.body, &item.keywords))
                return false;
            for (int k = 4; k < 12 && col(k) != 999; ++k) {
                if (col(k) >= count)
                    return false;
                item.links.push_back(col(k));
            }
        }
        return true;
    }

    bool loadTips(const Sc3 &src) {
        for (u32 i = 0; i < tipHeaders.size(); ++i)
            field(src, 20 + i, tipHeaders[i]);
        u32 p = src.label(3);
        if (!p)
            return false;
        while (p + 12 <= src.strings && le16(&src.bytes[p]) != 255) {
            auto &tip = tips.emplace_back();
            auto col = [&](int n) { return le16(&src.bytes[p + n * 2]); };
            if (!field(src, col(1), tip.category) || !field(src, col(2), tip.title) ||
                !field(src, col(3), tip.reading) || !field(src, col(5), tip.body))
                return false;
            if (field(src, col(4), tip.sortKey) && tip.sortKey.size() >= 2 && u8(tip.sortKey[0]) == 128) {
                int first = u8(tip.sortKey[1]);
                if (first >= 37 && first <= 62)
                    first -= 26;
                if (first >= 11 && first <= 36)
                    tip.group = string_view("00011122233344455556667777")[first - 11] - '0';
                else if (first >= 1 && first <= 10)
                    tip.group = 8;
            }
            p += 12;
        }
        return p + 2 <= src.strings && le16(&src.bytes[p]) == 255 && !tips.empty();
    }

    bool loadThreads(const Sc3 &src) {
        u32 p = src.label(1), end = src.label(2);
        if (!p || p >= end)
            return false;
        for (; p + 2 <= end; p += 2) {
            auto &lines = threads.emplace_back();
            u32 id = le16(&src.bytes[p]), start = src.label(id), finish = src.label(id + 1);
            if (!finish)
                finish = src.strings;
            if (!start || start >= finish)
                return false;
            for (u32 pos = start; pos + 2 <= finish; pos += 2) {
                u32 index = le16(&src.bytes[pos]);
                if (index == 65535)
                    break;
                if (!field(src, index, lines.emplace_back()))
                    return false;
            }
        }
        return !threads.empty();
    }

    // MACROSYS2 selects one pending reply from a list of allowed message IDs.
    bool loadDeliveries(const Sc3 &macro) {
        // MACROSYS2 calls 297 to inspect unread mail, then 289 or 291
        // to erase ranges before applying the worldline-specific changes.
        u32 start = macro.label(302), endTable = macro.label(303);
        if (!start || endTable <= start || (endTable - start) % 4 ||
            le(&macro.bytes[endTable - 4]) != UINT32_MAX)
            return false;
        for (u32 i = start; i + 4 < endTable; i += 4) {
            u32 id = le(&macro.bytes[i]);
            if (id >= mail.size())
                return false;
            unreadCheck.push_back(id);
        }
        // Helper 293 clears the three fixed letters listed by label 296.
        vector<u32> removed;
        auto fixed = macro.label(296), endFixed = macro.label(297);
        if (!fixed || endFixed <= fixed || (endFixed - fixed) % 4 ||
            le(&macro.bytes[endFixed - 4]) != UINT32_MAX)
            return false;
        for (auto i = fixed; i + 4 < endFixed; i += 4) {
            u32 id = le(&macro.bytes[i]);
            if (id >= mail.size())
                return false;
            removed.push_back(id);
        }
        for (u32 label = 241; label <= 286; ++label) {
            if (label == 266)
                continue; // loop body of the full reset
            u32 pos = macro.label(label), end = macro.label(label + 1);
            if (!pos || end < pos)
                return false;
            auto &rule = timelines[label];
            if (label == 265) {
                if (!macro.at(pos, "\x10\x37\x11\x10\x37\x0f\x89\0\0"))
                    return false;
                pos += 9;
                rule.clearFrom = 0;
            }
            while (pos < end) {
                if (macro.at(pos, "\0\x0e")) {
                    pos += 2;
                    continue;
                }
                if (macro.at(pos, "\0\x0b") && end - pos >= 6) {
                    auto called = le16(&macro.bytes[pos + 2]);
                    if (called == 289)
                        rule.clearFrom = min(rule.clearFrom, 297u);
                    else if (called == 291) {
                        rule.clearFrom = 1;
                        rule.actions.emplace_back(0, 0);
                    } else if (called == 293) {
                        for (u32 id : removed)
                            rule.actions.emplace_back(id, 8);
                    } else if (called == 297)
                        rule.inspectUnread = true;
                    else
                        return false;
                    pos += 6;
                    continue;
                }
                if (macro.at(pos, "\x10\x37") && end - pos >= 7 && macro.bytes[pos + 2] <= 1 &&
                    macro.bytes[pos + 3] <= 1) {
                    u32 mode = macro.bytes[pos + 2] * 8 + macro.bytes[pos + 3], id;
                    pos += 4;
                    if (!macro.number(pos, id) || pos > end || id >= mail.size())
                        return false;
                    rule.actions.emplace_back(id, mode);
                    continue;
                }
                if (label == 265 && macro.at(pos, "\xfe\x2d\x0a\xa0\x3f\x14\x14\0\x80\0\0")) {
                    pos += 11;
                    continue;
                }
                return false;
            }
        }
        // Scrolling destinations for regular threads and the John Titor boards.
        for (u32 i = 0; i < 14; ++i) {
            u32 label = i < 10 ? 194 + i : 206 + i - 10;
            u32 thread = i < 10 ? i : 23 + i - 10;
            u32 pos = macro.label(label), end = macro.label(label + 1);
            if (!pos || end < pos + 8 || (end - pos) % 4 || le(&macro.bytes[end - 4]) != UINT32_MAX)
                return false;
            auto &rows = forumStops[thread];
            for (; pos + 4 < end; pos += 4) {
                u32 row = le(&macro.bytes[pos]);
                if (row >= 1024 || (!rows.empty() && row <= rows.back()))
                    return false;
                rows.push_back(row);
            }
        }
        // The forum update routine uses triples of first row, last row and
        // TIPS index. In particular TIPS 31 has no literal event in SG*.SCX.
        for (auto [thread, label] : {pair{2u, 189u}, {1023u, 190u}, {1024u, 191u}, {9u, 192u}}) {
            u32 pos = macro.label(label), end = macro.label(label + 1);
            if (!pos || end <= pos || (end - pos) % 12)
                return false;
            for (; pos + 12 <= end; pos += 12) {
                u32 from = le(&macro.bytes[pos]), tip = le(&macro.bytes[pos + 8]);
                if (from == UINT32_MAX)
                    break;
                if (tip >= 224)
                    return false;
                forumTips[thread].push_back({from, tip});
            }
        }
        for (u32 id = 303; id <= 323; ++id) {
            u32 p = macro.label(id), table;
            if (!p || !macro.at(p, "\xfe\x2d\x0a\xa0\x3f\x14\x14\0\x2b\x0a"))
                return false;
            p += 10;
            if (p + 3 > macro.strings || macro.bytes[p] >> 5 != 5)
                return false;
            table = (macro.bytes[p] & 31) * 256 + macro.bytes[p + 1];
            u32 from = macro.label(table), to = macro.label(table + 1);
            if (!from || from + 8 > to || to - from > 256 || (to - from) % 4 ||
                le(&macro.bytes[to - 4]) != UINT32_MAX)
                return false;
            for (; from + 4 < to; from += 4) {
                u32 letter = le(&macro.bytes[from]);
                if (letter >= mail.size())
                    return false;
                deliveries[id].push_back(letter);
            }
        }
        return true;
    }

    void loadSeeds(const Sc3 &main) {
        for (u32 i = main.code; i + 15 < main.strings; ++i) {
            if (!main.at(i, "\0\x0b") || !main.at(i + 6, "\xfe\x28\x0a\xa4\0\x14\x14\0"))
                continue;
            u32 p = i + 14, script;
            if (!main.number(p, script))
                continue;
            u32 label = le16(&main.bytes[i + 2]);
            u32 start = main.label(label), end = main.label(label + 1);
            if (!start || start >= end)
                continue;
            auto &row = seeds[script];
            row.fill(999);
            for (u32 j = start; j + 9 < end; ++j) {
                if (!main.at(j, "\xfe\x28\x0a\xc0") || !main.at(j + 6, "\x14\x14\0"))
                    continue;
                u32 k = le16(&main.bytes[j + 4]) - 6825, value, pos = j + 9;
                if (k < row.size() && main.number(pos, value))
                    row[k] = value;
            }
        }
    }
};

struct Phone {
    static constexpr u32 none = 999;
    array<u32, 5> pending{none, none, none, none, none};
    array<u8, 999> state{};
    vector<u32> log;
    u32 contact = none, delay = 0, current = none, draft = none, last = none;
    u32 caller = none, selected = none;
    array<u32, 2> numbers{UINT32_MAX, UINT32_MAX};
    bool has(u32 id, u32 flag) const { return id < state.size() && (state[id] & (1u << flag)); }
    void set(u32 id, u32 flag, bool yes) {
        if (id >= state.size() || flag > 4)
            return;
        if (flag == 0 && yes && !has(id, 0))
            log.push_back(id);
        if (!flag && !yes) {
            erase(log, id);
            state[id] = 0;
        } else if (yes)
            state[id] |= u8(1u << flag);
        else
            state[id] &= u8(~(1u << flag));
    }
    void receive(u32 id) {
        set(id, 0, true);
        last = id;
    }
    void read(u32 id) { set(id, 1, true); }
};
} // namespace ocha::mages
