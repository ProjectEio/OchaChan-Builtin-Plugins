#pragma once
#include "runtime/resources.hpp"

namespace srpgstudio {
using namespace ocha::playback;

// The editor stores this section after variable-length database records.
// Field order and version gates: CrySirror, crates/crysirror-srpgstudio/src/project.rs.
// Accept a single complete section. Projects without one cannot call ConfigInfo.
struct Config {
    array<string, 3> titles;
    string voice;
    array<u32, 31> values;
    array<u32, 40> extension;
    static constexpr unsigned options[] = {1,  2,  4,  7,  10, 11, 12, 13, 14, 15, 16, 20, 21, 22,
                                           23, 25, 26, 27, 30, 31, 32, 33, 34, 36, 37, 24, 39};
    bool present = false;
    u32 startMap = 0;
    size_t sectionOffset = 0;

    struct Cursor {
        const u8 *p, *end;
        bool skip(size_t n) {
            if (n > size_t(end - p))
                return false;
            p += n;
            return true;
        }
        bool word(u32 &v) {
            if (!skip(4))
                return false;
            v = le(p - 4);
            return true;
        }
        bool count(u32 &v) { return word(v) && v <= 4096; }
        bool text(string *dest) {
            u32 n;
            if (!word(n) || n > 16384 || (n & 1) || !skip(n))
                return false;
            if (!n)
                return true;
            if (le16(p - 2) != 0)
                return false;
            if (!dest)
                return true;
            // Duktape strings use CESU-8, one encoded unit per UTF-16 word.
            for (auto q = p - n; q < p - 2; q += 2) {
                unsigned c = le16(q);
                if (!c)
                    return false;
                if (c < 128)
                    dest->push_back(char(c));
                else {
                    if (c < 2048)
                        dest->push_back(char(0xc0 | (c >> 6)));
                    else {
                        dest->push_back(char(0xe0 | (c >> 12)));
                        dest->push_back(char(0x80 | ((c >> 6) & 63)));
                    }
                    dest->push_back(char(0x80 | (c & 63)));
                }
            }
            return true;
        }
    };
    bool section(Cursor cur, u32 version) {
        Cursor header = cur;
        for (int i = 0; i < 6; ++i)
            if (!cur.text(nullptr))
                return false;
        for (unsigned i = 0; i < values.size(); ++i) {
            u32 &v = values[i];
            if (!cur.word(v))
                return false;
            if (i < 8 ? v > 1
                      : i<26 ? !v || v > (i < 15 ? 10000000u : 1000000u) : v>(i == 26 ? 63u
                                                                                      : 1000000u))
                return false;
        }
        if (!cur.skip(8) || !cur.word(startMap) || !cur.skip(8))
            return false;
        u32 units, entries, skips;
        if (!cur.count(units))
            return false;
        for (u32 i = 0; i < units; ++i) {
            if (!cur.skip(12))
                return false;
            if (version >= 0x4f3 && (!cur.count(entries) || !cur.skip(entries * 56)))
                return false;
        }
        // The 1.313 and 1.316 editor records examined include two words
        // in the skip list. The published data section has a different layout.
        if (!cur.count(skips) || !cur.skip(skips * (version >= 1313 ? 8u : 4u)) ||
            !cur.text(&voice))
            return false;
        for (auto &v : extension)
            if (!cur.word(v))
                return false;
        for (unsigned i : options)
            if (extension[i] > 1)
                return false;
        for (auto &s : titles)
            if (!header.text(&s))
                return false;
        return !titles.front().empty();
    }
    void read(string_view bytes, u32 version) {
        if (!((version >= 1214 && version <= 1216) || (version >= 1313 && version <= 1316)))
            return;
        auto p = reinterpret_cast<const u8 *>(bytes.data());
        const auto end = p + bytes.size();
        unsigned attempts = 0;
        for (p += 32; end - p >= 332; ++p) {
            auto length = le(p);
            if (length < 4 || (length & 1) || length > 16384 || length > size_t(end - p) - 4 ||
                le16(p + 4) < 32 || le16(p + length + 2) != 0)
                continue;
            if (++attempts > 65536) {
                present = false;
                return;
            }
            Config candidate{};
            if (!candidate.section({p, end}, version))
                continue;
            if (present) {
                present = false;
                return;
            }
            candidate.sectionOffset = size_t(p - reinterpret_cast<const u8 *>(bytes.data()));
            *this = std::move(candidate);
            present = true;
        }
    }
};
} // namespace srpgstudio
