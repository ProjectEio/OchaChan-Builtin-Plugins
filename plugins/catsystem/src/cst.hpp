#pragma once
#include "archive_index.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"

// CatSystem2 CatScene (.cst) binary script decoder.
// Layout verified against kokseen1/FelineSystem2 (include/cstformat.h, src/scene.cpp).
// Uses unmodified Mark Adler puff (RFC 1951 inflate) for zlib-compressed bodies.
namespace ocha::playback::cst {

struct Entry {
    u8 type = 0; // 0x02/0x03 break, 0x20 text, 0x21 speaker, 0x30 command, 0xF0/0xF1 debug
    string text;
};

inline bool decompress(const Bytes &raw, Bytes &out) {
    if (raw.size() < 16 || memcmp(raw.data(), "CatScene", 8) != 0)
        return false;
    u32 compSize = pack::le(raw.data() + 8);
    u32 rawSize = pack::le(raw.data() + 12);
    if (!rawSize || rawSize > (32u << 20))
        return false;
    if (compSize == 0) {
        if (16ull + rawSize > raw.size())
            return false;
        out.assign(raw.begin() + 16, raw.begin() + 16 + rawSize);
        return true;
    }
    if (16ull + compSize > raw.size())
        return false;
    return codec::inflateZlib(raw.data() + 16, compSize, out, rawSize);
}

inline bool parse(const Bytes &raw, vector<Entry> &entries) {
    entries.clear();
    Bytes body;
    if (!decompress(raw, body) || body.size() < 16)
        return false;
    // ScriptDataHeader: scriptLength, inputCount, stringOffsetTableOffset, stringTableOffset
    u32 strOffTblRel = pack::le(body.data() + 8);
    u32 strTblRel = pack::le(body.data() + 12);
    u64 tablesStart = 16;
    u64 offTblPos = tablesStart + strOffTblRel;
    u64 strTblPos = tablesStart + strTblRel;
    if (offTblPos > strTblPos || strTblPos > body.size())
        return false;
    u64 count = (strTblPos - offTblPos) / 4;
    if (count > 200000)
        return false;
    entries.reserve(static_cast<size_t>(count));
    for (u64 i = 0; i < count; ++i) {
        u32 rel = pack::le(body.data() + offTblPos + i * 4);
        u64 pos = strTblPos + rel;
        if (pos + 2 > body.size())
            return false;
        u8 type = body[pos + 1];
        const char *s = reinterpret_cast<const char *>(body.data() + pos + 2);
        size_t maxLen = static_cast<size_t>(body.size() - (pos + 2));
        const void *nul = memchr(s, 0, maxLen);
        if (!nul)
            return false;
        size_t len = static_cast<size_t>(static_cast<const char *>(nul) - s);
        entries.push_back({type, string(s, len)});
    }
    return !entries.empty();
}

} // namespace ocha::playback::cst
