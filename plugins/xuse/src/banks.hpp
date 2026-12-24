#pragma once
#include "package.hpp"
#include "runtime/ms_adpcm.hpp"
#include <charconv>
#include <memory>

namespace xuse {
using namespace ocha::playback;
// The first data offset fixes the XS2 bank width. An unused slot inside
// the bank retains the current data offset. Unused tail slots may be zero.
// KOTORI contains CRC-protected offsets to KOTORi sound descriptors.
// Durations are available without treating these streams as Vorbis.
struct Kotori {
    struct Entry {
        u32 offset, length, samples;
    };
    vector<Entry> items;
    bool read(const string &path) {
        auto size = fileSize(path);
        if (size < 50 || size > UINT32_MAX)
            return false;
        auto data = [&](u8 *p, u32 at, u32 len) {
            return at <= size && len <= size - at &&
                   ocha::runtime::readFileAt(path.c_str(), at, p, len) == int(len);
        };
        u8 head[50];
        if (!data(head, 0, sizeof head))
            return false;
        vector<u32> offsets;
        if (!memcmp(head, "KOTORI\0\x1a", 8)) {
            if (!ocha::pack::xuseValid(head, 24))
                return false;
            u32 n = le16(head + 20), start = 24 + 6 * n;
            if (!n || start > size)
                return false;
            Bytes index(n * 6);
            if (!data(index.data(), 24, u32(index.size())))
                return false;
            for (u32 i = 0; i < n; ++i) {
                auto p = index.data() + 6 * i;
                auto pos = le(p);
                if (!ocha::pack::xuseValid(p, 6) || pos < start || pos > size - 50)
                    return false;
                if (i ? pos - offsets.back() < 50 || pos <= offsets.back() : pos != start)
                    return false;
                offsets.push_back(pos);
            }
        } else if (!memcmp(head, "KOTORi\0\x1a", 8))
            offsets.push_back(0);
        else
            return false;
        offsets.push_back(u32(size));
        for (size_t i = 1; i < offsets.size(); ++i) {
            auto pos = offsets[i - 1];
            if (!data(head, pos, sizeof head) || memcmp(head, "KOTORi\0\x1a", 8) ||
                !ocha::pack::xuseValid(head, 50))
                return false;
            items.push_back({pos, offsets[i] - pos, le(head + 20)});
        }
        return true;
    }
};
struct Banks {
    map<string, u32> width;
    map<string, string> records;
    size_t clips = 0;
    map<string, Kotori> indexed;
    map<string, u32> sampleCounts;
    static string key(const string &kind, u32 number) { return kind + to_string(number); }
    // Early K sound banks omit the WAVE wrapper and use mono MS ADPCM
    // with 1024-byte blocks and the seven standard predictor pairs.
    static Bytes effects(const Bytes &source) {
        constexpr static pair<int, int> predictors[] = {
            {256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
        return decodeMsAdpcm(source.data(), u32(source.size()), 1, 44100, 1024, 0,
                             u32(size(predictors)), [](unsigned i) { return predictors[i]; });
    }
    bool mountEffects(Resources &game, const string &path, u32 number) {
        auto length = fileSize(path);
        if (length < 15 || length > UINT32_MAX)
            return false;
        array<u8, 4096> table;
        auto n = u32(min<u64>(length, table.size()));
        if (ocha::runtime::readFileAt(path.c_str(), 0, table.data(), n) != int(n))
            return false;
        u32 start = le(table.data() + 4);
        if (start < 8 || start % 8 || start > n)
            return false;
        const u32 slots = start / 8;
        if (width.contains("k") && width.at("k") != slots)
            return false;
        if (records.size() + slots > 262144)
            return false;
        width["k"] = slots;
        u32 offset = start;
        for (u32 i = 0; i < slots; ++i) {
            auto p = table.data() + i * 8;
            u32 bytes = le(p), at = le(p + 4);
            if (at != offset || bytes > length - at || bytes > 16u << 20)
                return false;
            offset += bytes;
            auto id = key("k", number * slots + i);
            auto [it, added] = records.emplace(id, string{});
            if (!added)
                return false;
            if (!bytes)
                continue;
            if ((bytes % 1024 && bytes % 1024 < 7) || game.files.contains(id + ".wav"))
                return false;
            Entry member{path, at, bytes};
            auto data = member.read();
            if (data.size() != bytes)
                return false;
            for (u32 j = 0; j < bytes; j += 1024) {
                if (data[j] > 6 || le16(data.data() + j + 1) < 16 ||
                    le16(data.data() + j + 1) > 32767)
                    return false;
            }
            member.unpack = [source = member] { return effects(source.read()); };
            game.put(id + ".wav", member);
            sampleCounts[id] = bytes * 2 - 12 * ((bytes + 1023) / 1024);
            it->second = id;
            ++clips;
        }
        return offset == length && offset > start;
    }
    bool mount(Resources &game, const string &file, const string &path) {
        auto base = lower(file.substr(file.rfind('/') + 1));
        bool bare = !base.ends_with(".xs2") && !base.ends_with(".bin");
        if (!bare)
            base.resize(base.size() - 4);
        else if (!base.starts_with("bv") && !base.starts_with("k"))
            return false;
        u32 number = 0;
        if (base != "silent") {
            if (base.size() < 5)
                return false;
            auto end = base.data() + base.size();
            auto [ptr, ec] = from_chars(end - 4, end, number);
            if (ec != errc{} || ptr != end)
                return false;
            base.resize(base.size() - 4);
            if (base != "bv" && base != "bm" && base != "k")
                return false;
        }
        if (bare && base == "k")
            return mountEffects(game, path, number);
        auto size = fileSize(path);
        if (size < 20 || size > UINT32_MAX)
            return false;
        array<u8, 8004> header{};
        auto n = u32(min<u64>(header.size(), size));
        if (ocha::runtime::readFileAt(path.c_str(), 0, header.data(), n) != int(n) ||
            le(header.data()) != 1)
            return false;
        u32 start = le(header.data() + 8);
        if (start < 20 || start > header.size() || (start - 4) % 16)
            return false;
        if (start > n)
            return false;
        u32 slots = (start - 4) / 16;
        if (width.contains(base) && width.at(base) != slots)
            return false;
        width[base] = slots;
        if (records.size() + slots > 262144)
            return false;
        u32 offset = start;
        bool tail = false;
        unique_ptr<FILE, decltype(&fclose)> stream(ocha::runtime::openBinary(path.c_str(), "rb"),
                                                   &fclose);
        if (!stream)
            return false;
        for (u32 i = 0; i < slots; ++i) {
            // A short final bank can have non-zero reserved bytes after
            // the last occupied descriptor. Its last clip ends at EOF.
            auto p = header.data() + 4 + i * 16;
            u32 length = le(p), at = le(p + 4);
            if (offset == size && offset != start && (at != offset || length))
                break;
            if (le(p + 8) || (!length && le(p + 12)))
                return false;
            if (!at && !length) {
                tail = true;
                continue;
            }
            if (tail || at != offset || length > size - at || length > (32u << 20))
                return false;
            offset += length;
            auto id = key(base, number * slots + i);
            auto [it, added] = records.emplace(id, string());
            if (!added)
                return false;
            if (!length)
                continue;
            u8 ogg[6];
            if (length < 27 || game.files.contains(id + ".ogg") ||
                !ocha::runtime::seekOffset(stream.get(), at, SEEK_SET) ||
                fread(ogg, 1, sizeof ogg, stream.get()) != sizeof ogg || memcmp(ogg, "OggS", 4) ||
                ogg[4] || !(ogg[5] & 2))
                return false;
            game.put(id + ".ogg", Entry{path, at, length});
            if (le(p + 12))
                sampleCounts[id] = le(p + 12);
            it->second = std::move(id);
            ++clips;
        }
        return offset == size;
    }
    const string *find(const string &kind, u32 id) const {
        auto it = records.find(key(kind, id));
        return it == records.end() ? nullptr : &it->second;
    }
};
} // namespace xuse
