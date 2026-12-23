#pragma once
#include "archive_index.hpp"
#include "runtime/scene_state.hpp"
#include "inflate_zlib.hpp"

namespace giga {
using namespace ocha::playback;
using ocha::pack::be32;
using ocha::pack::be64;

// AVGEngine V2 moacode.mwb. GxpBinaryReader describes the typed lists,
// vm_analysis.md (SuQiandYing/MyVisualNovelTransTools/Astronauts) their command ids.
struct Stream {
    const Bytes &data;
    size_t pos = 0;
    bool tag(u8 expected) {
        if (pos == data.size() || data[pos] != expected)
            return false;
        ++pos;
        return true;
    }
    bool value(u8 kind, u32 &v) {
        if (!tag(kind) || data.size() - pos < 4)
            return false;
        v = be32(data.data() + pos);
        pos += 4;
        return true;
    }
    bool number(u8 kind, u32 expected) {
        u32 v;
        return value(kind, v) && v == expected;
    }
    bool list(u32 &count) { return value(0x20, count) && count <= 65536; }
    bool stringValue(string &s) {
        u32 n;
        if (!value(0x1a, n) || n > 16384 || n >= data.size() - pos || data[pos + n])
            return false;
        const auto *p = data.data() + pos;
        for (u32 i = 0; i < n;) {
            u8 lead = p[i++];
            if (!lead)
                return false;
            if (lead < 128)
                continue;
            if (lead < 0xc2 || lead > 0xf4)
                return false;
            unsigned len = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
            if (n - i < len || (lead == 0xe0 && p[i] < 0xa0) || (lead == 0xed && p[i] >= 0xa0) ||
                (lead == 0xf0 && p[i] < 0x90) || (lead == 0xf4 && p[i] >= 0x90))
                return false;
            while (len--)
                if ((p[i++] & 0xc0) != 0x80)
                    return false;
        }
        s.assign(reinterpret_cast<const char *>(p), n);
        pos += n + 1;
        return true;
    }
    bool declarations(bool variables) {
        u32 n, v;
        if (!list(n))
            return false;
        for (u32 i = 0; i < n; ++i) {
            string name, file;
            if (!stringValue(name) || !value(5, v) || !value(5, v) || (variables && !value(5, v)) ||
                !stringValue(file) || !value(5, v))
                return false;
        }
        return tag(0x21);
    }
};

struct Script : Resources {
    vector<string> pages;
    unordered_map<u32, string> functions;
    bool command(Stream &s, u32 flags, u32 &commandId) {
        if ((flags != 1 && flags != 5) || !s.number(6, 1) || !s.tag(7) || s.data.size() - s.pos < 8)
            return false;
        const auto id = be64(s.data.data() + s.pos);
        s.pos += 8;
        if (id != 910 && id != 911)
            return false;
        commandId = u32(id);
        auto fn = functions.find(commandId);
        if (fn == functions.end() || fn->second != (id == 910 ? "text" : "endtext"))
            return false;
        if (flags & 4) {
            string literal;
            if (!s.stringValue(literal) || literal != fn->second)
                return false;
        }
        return true;
    }
    bool program(Stream &s) {
        if (!s.declarations(false) || !s.declarations(true))
            return false;
        u32 count;
        if (!s.list(count))
            return false;
        for (u32 i = 0; i < count; ++i) {
            string name;
            u32 id;
            if (!s.stringValue(name) || !s.value(5, id) || !s.number(5, UINT32_MAX) ||
                !s.number(5, 1) || !functions.emplace(id, std::move(name)).second)
                return false;
        }
        string file;
        if (!s.tag(0x21) || !s.number(0x20, 1) || !s.stringValue(file) || file.empty() ||
            !s.declarations(false) || !s.declarations(true) || !s.list(count))
            return false;
        bool displaying = false;
        size_t first = 0, outputBytes = 0;
        string speaker;
        for (u32 i = 0; i < count; ++i) {
            u32 tokens, flags;
            if (!s.list(tokens) || !tokens || !s.value(0x15, flags))
                return false;
            if (tokens == 1 && flags == 4) {
                // A body page is P15(4) P06(8) STR inside an active text block.
                string text;
                if (!displaying || !s.number(6, 8) || !s.stringValue(text) || text.empty())
                    return false;
                if (!speaker.empty())
                    text = "【" + speaker + "】\n" + text;
                outputBytes += text.size();
                if (outputBytes > 32u << 20 || text.size() > 16384)
                    return false;
                pages.push_back(std::move(text));
            } else {
                // Optional command marker (#). No other prefix has display semantics.
                if (!flags) {
                    if (tokens < 2 || !s.number(6, 0x23) || !s.value(0x15, flags))
                        return false;
                    --tokens;
                }
                u32 commandId;
                if (!command(s, flags, commandId))
                    return false;
                if (commandId == 910) {
                    if (displaying)
                        return false;
                    speaker.clear();
                    if (tokens != 1 &&
                        (tokens != 4 || !s.number(0x15, 0) || !s.number(6, 0x28) ||
                         !s.number(0x15, 4) || !s.number(6, 5) || !s.stringValue(speaker) ||
                         !s.number(0x15, 0) || !s.number(6, 0x29)))
                        return false;
                    first = pages.size();
                    displaying = true;
                } else {
                    if (tokens != 1 || !displaying || first == pages.size())
                        return false;
                    displaying = false;
                }
            }
            if (!s.tag(0x21))
                return false;
        }
        return !displaying && !pages.empty() && s.tag(0x21) && s.tag(0x21) &&
               s.pos == s.data.size();
    }
    bool parse(const Bytes &bytes) {
        auto *h = bytes.data();
        if (bytes.size() < 34 || memcmp(h, "ZMOA", 4) || le(h + 4) || le(h + 8) || le(h + 12) ||
            le(h + 16) != 100 || !le(h + 20) || le(h + 24) != bytes.size() - 28)
            return false;
        Bytes payload;
        if (!ocha::codec::inflateZlib(h + 28, bytes.size() - 28, payload, le(h + 20), 32u << 20,
                                      true))
            return false;
        Stream s{payload};
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return program(s);
    }
};
struct Player {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    const Script *script = nullptr;
    vector<Choice> choices;
    string text;
    bool ended = false;
    bool step(int choice = -1) {
        if (!script || ended || choice != -1)
            return false;
        if (mark.page == script->pages.size()) {
            ended = true;
            return false;
        }
        text = script->pages[mark.page++];
        return true;
    }
    bool restore(const Script &s, const string &, const Bookmark &m) {
        if (!m.page || m.count || m.page > s.pages.size())
            return false;
        script = &s;
        mark.page = m.page - 1;
        return step();
    }
};
} // namespace giga
