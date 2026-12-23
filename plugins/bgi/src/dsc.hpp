#pragma once
#include "archive_index.hpp"
#include "runtime/resources.hpp"
#include <algorithm>

// BGI / Ethornell compressed asset decoders:
// - "DSC FORMAT 1.00\0" (LCG-masked canonical Huffman + 12-bit LZ77)
// - "BSE 1.0\0" (64-byte LCG-shuffled header decryption with checksum check)
namespace ocha::playback::bgi {

inline u8 nextBgiKey(u32 &key) {
    u32 tmp1 = 0x4E35u * (key & 0xFFFFu);
    u32 tmp2 = 0x4E35u * (key >> 16);
    u32 tmp = 0x15Au * key + tmp2 + (tmp1 >> 16);
    key = (tmp << 16) + (tmp1 & 0xFFFFu) + 1u;
    return static_cast<u8>(tmp & 0x7FFFu);
}

inline bool decodeDsc(const Bytes &in, Bytes &out) {
    out.clear();
    if (in.size() < 32 + 512 || memcmp(in.data(), "DSC FORMAT 1.00\0", 16) != 0)
        return false;
    u32 key = pack::le(in.data() + 16);
    u32 outputSize = pack::le(in.data() + 20);
    if (!outputSize || outputSize > (64u << 20))
        return false;
    // Skip 8 reserved bytes (offsets 24..31), then read 512 masked code-length bytes.
    vector<u32> symbols;
    symbols.reserve(512);
    for (u32 n = 0; n < 512; ++n) {
        u8 len = static_cast<u8>(in[32 + n] - nextBgiKey(key));
        if (len)
            symbols.push_back((u32(len) << 16) | n);
    }
    if (symbols.empty())
        return false;
    std::sort(symbols.begin(), symbols.end());

    struct Node {
        bool hasChildren = false;
        bool lookBehind = false;
        u8 value = 0;
        u32 children[2]{0, 0};
    };
    vector<Node> nodes(1024);
    u32 arr1[1024]{};
    u32 levelBase = 0x200u, levelCount = 1u, nextNode = 1u;
    u32 *nodePtr = arr1;
    size_t pos = 0;
    for (u32 depth = 0; pos < symbols.size() && depth < 32; ++depth) {
        u32 *nextPtr = &arr1[levelBase];
        u32 *nextStart = nextPtr;
        u32 leaves = 0;
        while (pos < symbols.size() && (symbols[pos] >> 16) == depth) {
            if (size_t(nodePtr - arr1) >= 1024 || *nodePtr >= 1024)
                return false;
            auto &nd = nodes[*nodePtr];
            nd.hasChildren = false;
            nd.lookBehind = (symbols[pos] & 0x100u) != 0;
            nd.value = static_cast<u8>(symbols[pos] & 0xFFu);
            ++pos;
            ++nodePtr;
            ++leaves;
        }
        if (leaves > levelCount)
            return false;
        u32 internalCount = levelCount - leaves;
        for (u32 i = 0; i < internalCount; ++i) {
            if (size_t(nodePtr - arr1) >= 1024 || *nodePtr >= 1024 || nextNode + 2 > 1024 ||
                size_t(nextPtr - arr1) + 2 > 1024)
                return false;
            auto &nd = nodes[*nodePtr];
            nd.hasChildren = true;
            nd.children[0] = nextNode++;
            nd.children[1] = nextNode++;
            *nextPtr++ = nd.children[0];
            *nextPtr++ = nd.children[1];
            ++nodePtr;
        }
        levelCount = internalCount * 2;
        nodePtr = nextStart;
        levelBase ^= 0x200u;
    }
    if (pos != symbols.size())
        return false;

    // MSB-first bit reader starting at offset 32 + 512.
    size_t bytePos = 32 + 512;
    u32 bitBuf = 0;
    int bitLen = 0;
    auto readBits = [&](int count, u32 &val) -> bool {
        while (bitLen < count) {
            if (bytePos >= in.size())
                return false;
            bitBuf = (bitBuf << 8) | in[bytePos++];
            bitLen += 8;
        }
        bitLen -= count;
        val = (bitBuf >> bitLen) & ((1u << count) - 1u);
        return true;
    };

    out.reserve(outputSize);
    while (out.size() < outputSize) {
        u32 cur = 0;
        for (int steps = 0; nodes[cur].hasChildren; ++steps) {
            u32 bit = 0;
            if (steps > 64 || !readBits(1, bit))
                return false;
            cur = nodes[cur].children[bit];
            if (cur >= 1024)
                return false;
        }
        if (nodes[cur].lookBehind) {
            u32 offset = 0;
            if (!readBits(12, offset))
                return false;
            size_t dist = size_t(offset) + 2;
            size_t reps = size_t(nodes[cur].value) + 2;
            if (dist > out.size())
                return false;
            for (size_t i = 0; i < reps && out.size() < outputSize; ++i)
                out.push_back(out[out.size() - dist]);
        } else {
            out.push_back(nodes[cur].value);
        }
    }
    return out.size() == outputSize;
}

inline bool decodeBse(const Bytes &in, Bytes &out) {
    out.clear();
    if (in.size() < 16 + 64 || memcmp(in.data(), "BSE 1.0\0", 8) != 0)
        return false;
    u8 wantSum = in[10];
    u8 wantXor = in[11];
    int32_t seed = static_cast<int32_t>(pack::le(in.data() + 12));
    auto nextRand = [&]() -> int32_t {
        u32 tmp = static_cast<u32>(((int64_t(seed) * 257 >> 8) + int64_t(seed) * 97) + 23) ^
                  0xA6CD9B75u;
        u32 r = (tmp >> 16) | (tmp << 16);
        seed = static_cast<int32_t>(r);
        return seed & 0x7FFF;
    };
    out.assign(in.begin() + 16, in.end());
    bool used[64]{};
    for (int step = 0; step < 64; ++step) {
        int i = nextRand() % 64;
        while (used[i])
            i = (i + 1) % 64;
        u32 shift = static_cast<u32>(nextRand() % 8);
        int32_t key = nextRand();
        u8 val = static_cast<u8>(out[i] - nextRand());
        if (key & 1)
            out[i] = static_cast<u8>((val << shift) | (val >> ((8 - shift) & 7)));
        else
            out[i] = static_cast<u8>((val >> shift) | (val << ((8 - shift) & 7)));
        used[i] = true;
    }
    u8 sum = 0, x = 0;
    for (int i = 0; i < 64; ++i) {
        sum = static_cast<u8>(sum + out[i]);
        x ^= out[i];
    }
    if (sum != wantSum || x != wantXor) {
        out.clear();
        return false;
    }
    return true;
}

} // namespace ocha::playback::bgi
