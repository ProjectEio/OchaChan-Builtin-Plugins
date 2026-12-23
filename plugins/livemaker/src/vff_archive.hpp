#pragma once
#include "archive_index.hpp"
#include "archive_resources.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"

// LiveMaker VFF (.dat / game.dat) archive reader.
// - TpRandom(0x75D6EE39u) filename & 64-bit offset decryption
// - TpScramble chunk unscrambling (seed ^ 0xF8EAu)
// - zlib decompression via unmodified Mark Adler puff (RFC 1951 inflate)
// Verified against morkt/GARbro ArcFormats/LiveMaker/ArcVF.cs.
namespace ocha::playback::livemaker {

struct TpScramble {
    u32 state[5]{};
    explicit TpScramble(u32 seed) {
        u32 hash = seed ? seed : 0xFFFFFFFFu;
        for (int i = 0; i < 5; ++i) {
            hash ^= hash << 13;
            hash ^= hash >> 17;
            hash ^= hash << 5;
            state[i] = hash;
        }
        for (int i = 0; i < 19; ++i)
            nextU32();
    }
    u32 nextU32() {
        u64 v = 2111111111ull * state[3] + 1492ull * state[2] + 1776ull * state[1] +
                5115ull * state[0] + state[4];
        state[3] = state[2];
        state[2] = state[1];
        state[1] = state[0];
        state[4] = u32(v >> 32);
        return state[0] = u32(v);
    }
    int nextInt(int first, int last) {
        double num = double(nextU32()) / 4294967296.0;
        return first + static_cast<int>(num * double(last - first + 1));
    }
};

inline bool unscramble(const Bytes &in, Bytes &out) {
    out.clear();
    if (in.size() <= 8)
        return false;
    u32 chunkSize = pack::le(in.data());
    u32 seed = pack::le(in.data() + 4) ^ 0xF8EAu;
    size_t bodyLen = in.size() - 8;
    if (!chunkSize || chunkSize > (32u << 20))
        return false;
    size_t count = (bodyLen - 1) / chunkSize + 1;
    if (count > 200000)
        return false;
    vector<int> order(count);
    for (size_t i = 0; i < count; ++i)
        order[i] = static_cast<int>(i);
    vector<int> seq(count);
    TpScramble tp(seed);
    for (int i = 0; order.size() > 1; ++i) {
        int n = tp.nextInt(0, static_cast<int>(order.size()) - 2);
        seq[order[n]] = i;
        order.erase(order.begin() + n);
    }
    seq[order[0]] = static_cast<int>(count) - 1;
    out.resize(bodyLen);
    size_t dst = 0;
    for (int idx : seq) {
        size_t pos = size_t(idx) * chunkSize;
        size_t len = (std::min)(size_t(chunkSize), bodyLen - pos);
        memcpy(out.data() + dst, in.data() + 8 + pos, len);
        dst += len;
    }
    return true;
}

inline bool inflateZlib(const Bytes &comp, Bytes &out) {
    return codec::inflateZlib(comp, out);
}

inline bool mountVffIntoResources(Resources &arc, const string &path, const string &prefix = "") {
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    u8 h[10];
    if (fileSize < 18 || !runtime::seekOffset(f, 0, SEEK_SET) || fread(h, 1, 10, f) != 10 ||
        memcmp(h, "vff\0", 4) != 0) {
        fclose(f);
        return false;
    }
    u32 count = pack::le(h + 6);
    if (!count || count > 200000) {
        fclose(f);
        return false;
    }
    u32 cur = 0;
    auto nextRand = [&]() -> u32 {
        cur += cur << 2;
        cur += 0x75D6EE39u;
        return cur;
    };
    u64 pos = 10;
    vector<string> names;
    names.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u8 nl[4];
        if (pos + 4 > fileSize || !runtime::seekOffset(f, pos, SEEK_SET) ||
            fread(nl, 1, 4, f) != 4) {
            fclose(f);
            return false;
        }
        pos += 4;
        u32 nameLen = pack::le(nl);
        if (!nameLen || nameLen > 256 || pos + nameLen > fileSize) {
            fclose(f);
            return false;
        }
        string name(nameLen, '\0');
        if (fread(name.data(), 1, nameLen, f) != nameLen) {
            fclose(f);
            return false;
        }
        pos += nameLen;
        for (u32 k = 0; k < nameLen; ++k)
            name[k] = static_cast<char>(u8(name[k]) ^ u8(nextRand()));
        names.push_back(std::move(name));
    }
    cur = 0;
    u64 offBytes = u64(count + 1) * 8ull;
    if (pos + offBytes + count > fileSize || offBytes > (64ull << 20)) {
        fclose(f);
        return false;
    }
    vector<u8> offBuf(static_cast<size_t>(offBytes));
    vector<u8> flags(count);
    bool ok = runtime::seekOffset(f, pos, SEEK_SET) &&
              fread(offBuf.data(), 1, offBuf.size(), f) == offBuf.size() &&
              fread(flags.data(), 1, flags.size(), f) == flags.size();
    fclose(f);
    if (!ok)
        return false;
    auto readOff = [&](size_t idx) -> int64_t {
        int64_t raw = static_cast<int64_t>(pack::le64(offBuf.data() + idx * 8));
        return raw ^ static_cast<int64_t>(static_cast<int32_t>(nextRand()));
    };
    int64_t prev = readOff(0);
    size_t added = 0;
    for (u32 i = 0; i < count; ++i) {
        int64_t next = readOff(size_t(i) + 1);
        if (prev < 0 || next < prev || u64(next) > fileSize)
            return false;
        u64 off = u64(prev), sz = u64(next - prev);
        prev = next;
        u8 fl = flags[i];
        bool isPacked = (fl == 0 || fl == 3);
        bool isScrambled = (fl == 2 || fl == 3);
        std::function<Bytes()> unpack;
        if (isPacked || isScrambled) {
            unpack = [path, off, sz, isPacked, isScrambled] {
                Bytes data(static_cast<size_t>(sz));
                if (sz && runtime::readFileAt(path.c_str(), off, data.data(), u32(sz)) != int(sz))
                    return Bytes{};
                if (isScrambled) {
                    Bytes tmp;
                    if (!unscramble(data, tmp))
                        return Bytes{};
                    data = std::move(tmp);
                }
                if (isPacked) {
                    Bytes tmp;
                    if (!inflateZlib(data, tmp))
                        return Bytes{};
                    data = std::move(tmp);
                }
                return data;
            };
        }
        if (addArchiveEntry(arc, prefix, names[i], path, off, sz, std::move(unpack)))
            ++added;
    }
    return added > 0;
}

} // namespace ocha::playback::livemaker
