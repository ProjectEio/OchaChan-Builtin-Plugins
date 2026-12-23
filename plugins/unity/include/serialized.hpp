#pragma once
#include "io.hpp"
#include <LzmaDec.h>

namespace ocha::unity {

// Lazy loader for Ocha's built-in liblzma.so / lzma.dll via OchaHost's system loader.
// Uses <LzmaDec.h> only for type definitions; no DT_NEEDED link-time dependency on liblzma.so.
struct LzmaLibrary {
    using DecodeFn = SRes (*)(Byte *dest, SizeT *destLen, const Byte *src, SizeT *srcLen,
                              const Byte *propData, unsigned propSize, ELzmaFinishMode finishMode,
                              ELzmaStatus *status, ISzAllocPtr alloc);

    void *handle = nullptr;
    ocha_session owner = nullptr;
    DecodeFn decode = nullptr;

    bool loaded() const noexcept { return handle != nullptr && decode != nullptr; }

    bool loadFromHost(ocha_session h) noexcept {
        if (loaded())
            return true;
        void *mod = ocha_lib_open(h, "lzma");
        if (!mod)
            return false;
        auto fn = reinterpret_cast<DecodeFn>(ocha_lib_sym(h, mod, "LzmaDecode"));
        if (!fn) {
            ocha_lib_close(h, mod);
            return false;
        }
        handle = mod;
        owner = h;
        decode = fn;
        return true;
    }

    void unload() noexcept {
        ocha_lib_close(owner, handle);
        handle = nullptr;
        owner = nullptr;
        decode = nullptr;
    }
};

struct Buffer {
    u8 *data = nullptr;
    u32 size = 0;
    void reset() noexcept {
        data = nullptr;
        size = 0;
    }
};

struct Object {
    u32 id = 0;
    u32 type = 0;
    u32 size = 0;
    u8 *data = nullptr;
};

struct Archive {
    Buffer view{};
    Object *items = nullptr;
    u32 count = 0;

    void reset() noexcept {
        view.reset();
        items = nullptr;
        count = 0;
    }

    Object *find(u32 id) const noexcept {
        u32 lo = 0, hi = count;
        while (lo < hi) {
            const u32 mid = lo + (hi - lo) / 2;
            if (items[mid].id == id)
                return items + mid;
            if (items[mid].id < id)
                lo = mid + 1;
            else
                hi = mid;
        }
        return nullptr;
    }

    // SerializedFile v22, little-endian, stripped type trees.
    bool open(Arena &arena, const char *absPath) noexcept {
        view.data = loadFileIntoArena(arena, absPath, view.size);
        if (!view.data)
            return false;
        u8 *data = view.data;
        const u32 length = view.size;
        if (length < 64 || be(data + 8) != 22 || data[16] != 0 || be(data + 32) != 0)
            return false;
        const u32 base = be(data + 36);
        u32 p = 48;
        if (base > length || base < 64)
            return false;
        while (p < base && data[p])
            ++p;
        if (p + 10 > base || data[p + 5] != 0)
            return false;
        const u32 typeCount = le(data + p + 6);
        p += 10;
        if (typeCount > 4096)
            return false;
        auto *types = static_cast<u32 *>(arena.alloc(typeCount * sizeof(u32)));
        if (!types)
            return false;
        for (u32 i = 0; i < typeCount; ++i) {
            if (p + 23 > base)
                return false;
            types[i] = le(data + p);
            p += 23 + (types[i] == 114 ? 16u : 0u);
        }
        if (p + 4 > base)
            return false;
        count = le(data + p);
        p = aligned4(p + 4);
        if (p > base || count > (base - p) / 24u)
            return false;
        items = static_cast<Object *>(arena.alloc(count * sizeof(Object)));
        if (!items)
            return false;
        for (u32 i = 0; i < count; ++i, p += 24) {
            Object &o = items[i];
            const u32 offset = le(data + p + 8);
            const u32 size = le(data + p + 16);
            const u32 ti = le(data + p + 20);
            if (ti >= typeCount || le(data + p + 12) != 0 || offset > length - base ||
                size > length - base - offset)
                return false;
            o.id = le(data + p);
            o.size = size;
            o.type = types[ti];
            o.data = data + base + offset;
        }
        return true;
    }
};

inline bool expandLz4(const u8 *src, u32 n, u8 *dst, u32 size) noexcept {
    u32 in = 0, out = 0;
    while (in < n) {
        const u32 t = src[in++];
        u32 len = t >> 4;
        if (len == 15) {
            u32 more = 0;
            do {
                if (in >= n || len > size)
                    return false;
                more = src[in++];
                len += more;
            } while (more == 255);
        }
        if (len > n - in || len > size - out)
            return false;
        while (len--)
            dst[out++] = src[in++];
        if (in == n)
            break;
        if (in + 2 > n)
            return false;
        const u32 distance = le16(src + in);
        in += 2;
        if (!distance || distance > out)
            return false;
        len = t & 15u;
        if (len == 15) {
            u32 more = 0;
            do {
                if (in >= n || len > size)
                    return false;
                more = src[in++];
                len += more;
            } while (more == 255);
        }
        len += 4;
        if (len > size - out)
            return false;
        while (len--) {
            dst[out] = dst[out - distance];
            ++out;
        }
    }
    return out == size;
}

inline bool unpackLzma(LzmaLibrary &lzma, ocha_session h, const u8 *bytes, u32 n, u8 *out,
                       u32 capacity) noexcept {
    static const ISzAlloc kAlloc = {
        [](ISzAllocPtr, size_t size) -> void * { return std::malloc(size); },
        [](ISzAllocPtr, void *mem) { std::free(mem); }};
    if (n < 5 || !bytes || !out)
        return false;
    if (!lzma.loadFromHost(h))
        return false;
    SizeT src = n - 5, dst = capacity;
    ELzmaStatus status;
    return lzma.decode(static_cast<Byte *>(out), &dst, bytes + 5, &src, bytes, 5, LZMA_FINISH_ANY,
                       &status, &kAlloc) == SZ_OK &&
           dst == capacity;
}

inline bool expandBlock(u32 fmt, u8 *src, u32 n, u8 *out, u32 size, LzmaLibrary &lzma,
                        ocha_session h) noexcept {
    if (fmt == 1)
        return unpackLzma(lzma, h, src, n, out, size);
    if (fmt == 2 || fmt == 3)
        return expandLz4(src, n, out, size);
    if (fmt != 0 || n != size)
        return false;
    std::memcpy(out, src, n);
    return true;
}

inline bool unpackUnityFs(Arena &arena, const char *absFile, Buffer &result, LzmaLibrary &lzma,
                          ocha_session h) noexcept {
    Buffer input{};
    input.data = loadFileIntoArena(arena, absFile, input.size);
    if (!input.data || input.size < 48)
        return false;
    u8 *s = input.data;
    if (s[7] != 0 || !ocha_equal(reinterpret_cast<char *>(s), "UnityFS"))
        return false;
    u32 p = 12;
    for (int i = 0; i < 2; ++i) {
        while (p < input.size && s[p])
            ++p;
        ++p;
    }
    if (p + 20 > input.size)
        return false;
    const u32 compressed = be(s + p + 8);
    const u32 raw = be(s + p + 12);
    const u32 flags = be(s + p + 16);
    p += 20;
    if (be(s + 8) >= 7)
        p = (p + 15u) & ~15u;
    if (p > input.size || compressed > input.size - p || raw < 20 || raw > 4u * 1024u * 1024u)
        return false;
    auto *info = static_cast<u8 *>(arena.alloc(raw));
    const u32 meta = (flags & 128u) ? input.size - compressed : p;
    if (!info || !expandBlock(flags & 63u, s + meta, compressed, info, raw, lzma, h))
        return false;
    if (!(flags & 128u))
        p += compressed;
    if (flags & 512u)
        p = (p + 15u) & ~15u;
    const u32 blocks = be(info + 16);
    u32 total = 0;
    if (blocks > (raw - 20u) / 10u)
        return false;
    for (u32 i = 0; i < blocks; ++i) {
        const u32 size = be(info + 20 + 10 * i);
        if (size > (64u << 20) - total)
            return false;
        total += size;
    }
    result.size = total;
    result.data = static_cast<u8 *>(arena.alloc(total));
    if (!result.data)
        return false;
    u32 out = 0;
    for (u32 i = 0; i < blocks; ++i) {
        u8 *b = info + 20 + 10 * i;
        const u32 size = be(b);
        const u32 n = be(b + 4);
        if (p > input.size || n > input.size - p ||
            !expandBlock(b[9] & 63u, s + p, n, result.data + out, size, lzma, h))
            return false;
        p += n;
        out += size;
    }
    return true;
}

} // namespace ocha::unity
