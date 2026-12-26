#pragma once
#include "common.hpp"
#include <cstdint>

namespace ocha::unity {

using u16 = std::uint16_t;

struct TextMeasure {
    float endX = 0.0f;
    float endY = 0.0f;
    int lines = 1;
    float totalHeight = 0.0f;
};

// Lightweight zero-allocation TrueType horizontal metrics reader (head/hhea/cmap/hmtx)
// operating directly on the memory-mapped Font bytes inside sharedassets0.assets.
struct FontMetrics {
    const u8 *ttf = nullptr;
    u32 size = 0;
    u16 unitsPerEm = 1000;
    u16 numHMetrics = 0;
    float emLineRatio = 1.0f; // (ascent - descent) / unitsPerEm, matching Android StaticLayout
    u32 cmapSubOff = 0;
    u16 cmapFmt = 0;
    u32 hmtxOff = 0;
    u32 hmtxLen = 0;

    static u16 be16(const u8 *p) noexcept {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | p[1]);
    }
    static u32 be32(const u8 *p) noexcept {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) |
               (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    void reset() noexcept { *this = FontMetrics{}; }

    bool load(const u8 *data, u32 len) noexcept {
        reset();
        if (!data || len < 16) return false;
        const u32 tag = be32(data);
        if (tag != 0x00010000u && tag != 0x4f54544fu) return false;
        const u16 numTables = be16(data + 4);
        if (12u + static_cast<u32>(numTables) * 16u > len) return false;

        u32 headOff = 0, headLen = 0;
        u32 hheaOff = 0, hheaLen = 0;
        u32 cmapOff = 0, cmapLen = 0;
        for (u16 i = 0; i < numTables; ++i) {
            const u8 *rec = data + 12u + static_cast<u32>(i) * 16u;
            const u32 t = be32(rec);
            const u32 off = be32(rec + 8);
            const u32 tlen = be32(rec + 12);
            if (off > len || tlen > len - off) continue;
            if (t == 0x68656164u) { headOff = off; headLen = tlen; }      // 'head'
            else if (t == 0x68686561u) { hheaOff = off; hheaLen = tlen; } // 'hhea'
            else if (t == 0x636d6170u) { cmapOff = off; cmapLen = tlen; } // 'cmap'
            else if (t == 0x686d7478u) { hmtxOff = off; hmtxLen = tlen; } // 'hmtx'
        }
        if (!headOff || headLen < 54 || !hheaOff || hheaLen < 36 || !cmapOff || cmapLen < 12 ||
            !hmtxOff || hmtxLen < 4)
            return false;

        const u16 upem = be16(data + headOff + 18);
        const int asc = static_cast<int16_t>(be16(data + hheaOff + 4));
        const int desc = static_cast<int16_t>(be16(data + hheaOff + 6));
        const u16 nhm = be16(data + hheaOff + 34);
        if (!upem || !nhm) return false;

        // Pick best Unicode cmap subtable (prefer format 12 full Unicode, else format 4 BMP).
        const u16 subCount = be16(data + cmapOff + 2);
        u32 bestOff = 0;
        u16 bestFmt = 0;
        for (u16 i = 0; i < subCount && 4u + static_cast<u32>(i + 1u) * 8u <= cmapLen; ++i) {
            const u8 *e = data + cmapOff + 4u + static_cast<u32>(i) * 8u;
            const u16 pid = be16(e);
            const u16 eid = be16(e + 2);
            const u32 rel = be32(e + 4);
            if (rel + 4u > cmapLen) continue;
            const bool isUnicode = (pid == 0) || (pid == 3 && (eid == 1 || eid == 10));
            if (!isUnicode) continue;
            const u16 fmt = be16(data + cmapOff + rel);
            if (fmt == 12 && bestFmt != 12) {
                bestOff = cmapOff + rel;
                bestFmt = 12;
            } else if (fmt == 4 && bestFmt == 0) {
                bestOff = cmapOff + rel;
                bestFmt = 4;
            }
        }
        if (!bestOff) return false;

        ttf = data;
        size = len;
        unitsPerEm = upem;
        numHMetrics = nhm;
        const float r = static_cast<float>(asc - desc) / static_cast<float>(upem);
        emLineRatio = (r > 0.6f && r < 1.8f) ? r : 1.0f;
        cmapSubOff = bestOff;
        cmapFmt = bestFmt;
        return true;
    }

    u16 glyphForCodepoint(u32 cp) const noexcept {
        if (!ttf || !cmapSubOff) return 0;
        if (cmapFmt == 12) {
            if (cmapSubOff + 16u > size) return 0;
            const u32 nGroups = be32(ttf + cmapSubOff + 12);
            u32 lo = 0, hi = nGroups;
            while (lo < hi) {
                const u32 mid = lo + ((hi - lo) >> 1);
                const u32 off = cmapSubOff + 16u + mid * 12u;
                if (off + 12u > size) return 0;
                const u32 startC = be32(ttf + off);
                const u32 endC = be32(ttf + off + 4);
                if (cp < startC) hi = mid;
                else if (cp > endC) lo = mid + 1;
                else return static_cast<u16>(be32(ttf + off + 8) + (cp - startC));
            }
            return 0;
        }
        if (cmapFmt == 4 && cp <= 0xffffu) {
            if (cmapSubOff + 14u > size) return 0;
            const u16 segCount2 = be16(ttf + cmapSubOff + 6);
            const u32 segCount = segCount2 >> 1;
            const u32 endOff = cmapSubOff + 14u;
            const u32 startOff = endOff + segCount2 + 2u;
            const u32 deltaOff = startOff + segCount2;
            const u32 rangeOff = deltaOff + segCount2;
            if (rangeOff + segCount2 > size) return 0;
            u32 lo = 0, hi = segCount;
            while (lo < hi) {
                const u32 mid = lo + ((hi - lo) >> 1);
                const u16 endC = be16(ttf + endOff + mid * 2u);
                if (cp > endC) lo = mid + 1;
                else hi = mid;
            }
            if (lo >= segCount) return 0;
            const u16 startC = be16(ttf + startOff + lo * 2u);
            if (cp < startC) return 0;
            const u16 ro = be16(ttf + rangeOff + lo * 2u);
            if (ro == 0) {
                const u16 delta = be16(ttf + deltaOff + lo * 2u);
                return static_cast<u16>((cp + delta) & 0xffffu);
            }
            const u32 gIdxOff = rangeOff + lo * 2u + ro + (cp - startC) * 2u;
            if (gIdxOff + 2u > size) return 0;
            const u16 g = be16(ttf + gIdxOff);
            if (!g) return 0;
            const u16 delta = be16(ttf + deltaOff + lo * 2u);
            return static_cast<u16>((g + delta) & 0xffffu);
        }
        return 0;
    }

    float charAdvance(u32 cp, float fontSize) const noexcept {
        if (ttf && hmtxOff) {
            const u16 g = glyphForCodepoint(cp);
            const u32 idx = g < numHMetrics ? g : (numHMetrics - 1u);
            const u32 off = hmtxOff + idx * 4u;
            if (off + 2u <= size) {
                const u16 adv = be16(ttf + off);
                if (adv > 0)
                    return static_cast<float>(adv) * fontSize / static_cast<float>(unitsPerEm);
            }
        }
        // Fallback heuristic when font is unavailable
        if (cp == ' ') return fontSize * 0.33f;
        if (cp < 0x80u) return fontSize * 0.56f;
        return fontSize;
    }

    static u32 nextUtf8(const char *&p) noexcept {
        const u8 c = static_cast<u8>(*p++);
        if (c < 0x80u) return c;
        if ((c & 0xe0u) == 0xc0u && *p) {
            const u32 r = ((c & 0x1fu) << 6) | (static_cast<u8>(*p++) & 0x3fu);
            return r;
        }
        if ((c & 0xf0u) == 0xe0u && p[0] && p[1]) {
            const u32 r = ((c & 0x0fu) << 12) | ((static_cast<u8>(p[0]) & 0x3fu) << 6) |
                          (static_cast<u8>(p[1]) & 0x3fu);
            p += 2;
            return r;
        }
        if ((c & 0xf8u) == 0xf0u && p[0] && p[1] && p[2]) {
            const u32 r = ((c & 0x07u) << 18) | ((static_cast<u8>(p[0]) & 0x3fu) << 12) |
                          ((static_cast<u8>(p[1]) & 0x3fu) << 6) | (static_cast<u8>(p[2]) & 0x3fu);
            p += 3;
            return r;
        }
        return c;
    }

    TextMeasure measure(const char *utf8, float fontSize, float maxWidth,
                        float lineSpacing = 1.30f) const noexcept {
        TextMeasure out{};
        const float singleH = fontSize * emLineRatio;
        const float lineStep = singleH * lineSpacing;
        if (!utf8 || !*utf8 || fontSize <= 0.0f) {
            out.lines = 1;
            out.totalHeight = singleH;
            return out;
        }
        float curX = 0.0f;
        int line = 0;
        const char *p = utf8;
        while (*p) {
            const u32 cp = nextUtf8(p);
            if (cp == '\r') continue;
            if (cp == '\n') {
                ++line;
                curX = 0.0f;
                continue;
            }
            const float adv = charAdvance(cp, fontSize);
            if (maxWidth > fontSize && curX > 0.0f && curX + adv > maxWidth) {
                ++line;
                curX = adv;
            } else {
                curX += adv;
            }
        }
        out.endX = curX;
        out.endY = static_cast<float>(line) * lineStep;
        out.lines = line + 1;
        out.totalHeight = static_cast<float>(line) * lineStep + singleH;
        return out;
    }
};

} // namespace ocha::unity
