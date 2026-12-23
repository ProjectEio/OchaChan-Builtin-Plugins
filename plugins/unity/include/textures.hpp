#pragma once
#include "gpu_renderer.hpp"
#include "io.hpp"
#include <cstdlib>

namespace ocha::unity {

// Self-contained Unity texture decoder (RGB24, RGBA32, DXT1, DXT5 -> premultiplied RGBA8)
// uploading directly to GPU textures via GpuRenderer and freeing CPU staging immediately.
namespace tex_decode {

constexpr u32 rgb565(u32 word) noexcept {
    const u32 r = (word >> 11) & 31u;
    const u32 g = (word >> 5) & 63u;
    const u32 b = word & 31u;
    // OpenGL GL_RGBA little-endian byte order: R=bits 0..7, G=8..15, B=16..23, A=24..31.
    return 0xff000000u | ((b * 255u / 31u) << 16) | ((g * 255u / 63u) << 8) | (r * 255u / 31u);
}

constexpr u32 blend(u32 a, u32 b, int wa, int wb) noexcept {
    u32 v = 0xff000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int x = static_cast<int>((a >> shift) & 255u);
        const int y = static_cast<int>((b >> shift) & 255u);
        v |= static_cast<u32>((x * wa + y * wb) / (wa + wb)) << shift;
    }
    return v;
}

inline void decodeBlock(const u8 *p, bool alpha, u32 *out, int w, int h, int x, int y) noexcept {
    u8 opacity[8] = {255, 0, 0, 0, 0, 0, 0, 0};
    u64 indices = 0;
    if (alpha) {
        opacity[0] = p[0];
        opacity[1] = p[1];
        const int steps = p[0] > p[1] ? 7 : 5;
        for (int i = 1; i < steps; ++i)
            opacity[i + 1] = static_cast<u8>(((steps - i) * p[0] + i * p[1]) / steps);
        if (steps == 5) {
            opacity[6] = 0;
            opacity[7] = 255;
        }
        for (int i = 0; i < 6; ++i)
            indices |= u64(p[i + 2]) << (8 * i);
        p += 8;
    }
    const u32 a = u32(p[0]) + 256u * u32(p[1]);
    const u32 b = u32(p[2]) + 256u * u32(p[3]);
    u32 colors[4] = {rgb565(a), rgb565(b), 0u, 0u};
    if (a > b || alpha) {
        colors[2] = blend(colors[0], colors[1], 2, 1);
        colors[3] = blend(colors[0], colors[1], 1, 2);
    } else {
        colors[2] = blend(colors[0], colors[1], 1, 1);
    }
    for (int row = 0; row < 4 && y + row < h; ++row) {
        for (int col = 0; col < 4 && x + col < w; ++col) {
            u32 color = colors[(p[4 + row] >> (2 * col)) & 3u];
            if (alpha)
                color = (color & 0xffffffu) |
                        (u32(opacity[(indices >> (3 * (4 * row + col))) & 7u]) << 24);
            out[(h - 1 - y - row) * w + x + col] = color;
        }
    }
}

inline u32 rawByteSize(int w, int h, u32 format) noexcept {
    if (w < 1 || h < 1 || w > 8192 || h > 8192 || u64(w) * u64(h) > 16777216ull)
        return 0;
    if (format == 10 || format == 12) {
        const u32 step = format == 12 ? 16u : 8u;
        return static_cast<u32>(((w + 3) / 4) * ((h + 3) / 4)) * step;
    }
    if (format == 3 || format == 4)
        return static_cast<u32>(w) * static_cast<u32>(h) * format;
    return 0;
}

inline bool decodeRgba8(const u8 *raw, int w, int h, u32 format, u32 *pixels) noexcept {
    if (!raw || !pixels)
        return false;
    const bool compressed = format == 10 || format == 12;
    const u32 step = format == 12 ? 16u : 8u;
    const u8 *p = raw;
    if (compressed) {
        for (int y = 0; y < h; y += 4)
            for (int x = 0; x < w; x += 4, p += step)
                decodeBlock(p, format == 12, pixels, w, h, x, y);
    } else {
        for (int y = h - 1; y >= 0; --y) {
            for (int x = 0; x < w; ++x, p += format) {
                const u32 opacity = format == 4 ? p[3] : 255u;
                // GL_RGBA byte order: R, G, B, A.
                pixels[y * w + x] =
                    (opacity << 24) | (u32(p[2]) << 16) | (u32(p[1]) << 8) | u32(p[0]);
            }
        }
    }
    // Premultiply RGB by A for GL_ONE, GL_ONE_MINUS_SRC_ALPHA.
    if (format == 4 || format == 12) {
        const u64 total = u64(w) * u64(h);
        for (u64 i = 0; i < total; ++i) {
            const u32 v = pixels[i];
            const u32 a = v >> 24;
            if (a != 255u) {
                pixels[i] = (a << 24) | ((((v >> 16 & 255u) * a + 127u) / 255u) << 16) |
                            ((((v >> 8 & 255u) * a + 127u) / 255u) << 8) |
                            (((v & 255u) * a + 127u) / 255u);
            }
        }
    }
    return true;
}

} // namespace tex_decode

// Plugin-owned GPU VRAM LRU texture cache (CPU staging is freed immediately after upload).
struct TextureCache {
    static constexpr int kMaxEntries = 256;
    static constexpr u64 kMaxVramBytes = 128ull << 20;

    struct Entry {
        const char *file = nullptr;
        u64 offset = 0;
        u32 width = 0;
        u32 height = 0;
        u32 format = 0;
        u32 bytes = 0;
        u64 lastFrame = 0;
        GpuTextureId tex = 0;
    };

    Entry entries[kMaxEntries]{};
    u64 usedBytes = 0;
    u64 frame = 0;

    void beginFrame() noexcept { ++frame; }

    void evictEntry(GpuRenderer &gpu, Entry &e) noexcept {
        if (!e.tex)
            return;
        gpu.deleteTexture(e.tex);
        usedBytes = (usedBytes >= e.bytes) ? (usedBytes - e.bytes) : 0;
        e = Entry{};
    }

    void reset(GpuRenderer &gpu) noexcept {
        for (int i = 0; i < kMaxEntries; ++i)
            evictEntry(gpu, entries[i]);
        usedBytes = 0;
        frame = 0;
    }

    void evictUnused(GpuRenderer &gpu) noexcept {
        while (usedBytes > kMaxVramBytes) {
            int victim = -1;
            u64 oldest = ~0ull;
            for (int i = 0; i < kMaxEntries; ++i) {
                const Entry &e = entries[i];
                if (e.tex && e.lastFrame < frame && e.lastFrame < oldest) {
                    oldest = e.lastFrame;
                    victim = i;
                }
            }
            if (victim < 0)
                break;
            evictEntry(gpu, entries[victim]);
        }
    }

    int findSlot(const char *file, u64 offset, u32 w, u32 h, u32 fmt) const noexcept {
        for (int i = 0; i < kMaxEntries; ++i) {
            const Entry &e = entries[i];
            if (e.tex && e.offset == offset && e.width == w && e.height == h && e.format == fmt &&
                ocha_equal(e.file, file))
                return i;
        }
        return -1;
    }

    int allocSlot(GpuRenderer &gpu) noexcept {
        for (int i = 0; i < kMaxEntries; ++i)
            if (!entries[i].tex)
                return i;
        int victim = -1;
        u64 oldest = ~0ull;
        for (int i = 0; i < kMaxEntries; ++i) {
            if (entries[i].lastFrame < frame && entries[i].lastFrame < oldest) {
                oldest = entries[i].lastFrame;
                victim = i;
            }
        }
        if (victim < 0)
            victim = 0;
        evictEntry(gpu, entries[victim]);
        return victim;
    }

    GpuTextureId fetch(GpuRenderer &gpu, const char *absFile, u64 offset, u32 w, u32 h,
                       u32 format) noexcept {
        if (!absFile || !w || !h || !gpu.ready)
            return 0;
        int idx = findSlot(absFile, offset, w, h, format);
        if (idx >= 0) {
            entries[idx].lastFrame = frame;
            return entries[idx].tex;
        }
        const u32 rawSize = tex_decode::rawByteSize(static_cast<int>(w), static_cast<int>(h), format);
        if (!rawSize)
            return 0;
        auto *raw = static_cast<u8 *>(std::malloc(rawSize));
        if (!raw)
            return 0;
        if (readFileAt(absFile, offset, raw, rawSize) != static_cast<int>(rawSize)) {
            std::free(raw);
            return 0;
        }
        const u32 outBytes = w * h * 4u;
        auto *rgba = static_cast<u32 *>(std::malloc(outBytes));
        if (!rgba) {
            std::free(raw);
            return 0;
        }
        const bool ok =
            tex_decode::decodeRgba8(raw, static_cast<int>(w), static_cast<int>(h), format, rgba);
        std::free(raw);
        if (!ok) {
            std::free(rgba);
            return 0;
        }
        // Upload straight to GPU VRAM and free CPU staging buffer immediately!
        const GpuTextureId tex = gpu.uploadTexture(rgba, w, h);
        std::free(rgba);
        if (!tex)
            return 0;

        const int slot = allocSlot(gpu);
        Entry &e = entries[slot];
        e.file = absFile;
        e.offset = offset;
        e.width = w;
        e.height = h;
        e.format = format;
        e.bytes = outBytes;
        e.lastFrame = frame;
        e.tex = tex;
        usedBytes += outBytes;
        return tex;
    }

    void drawTo(GpuRenderer &gpu, const char *absFile, u64 offset, u32 w, u32 h, u32 format,
                float dstX, float dstY, float dstW, float dstH, u32 tint = 0xffffffffu,
                bool flipX = false) noexcept {
        if (GpuTextureId tex = fetch(gpu, absFile, offset, w, h, format))
            gpu.drawQuad(tex, dstX, dstY, dstW, dstH, tint, flipX);
    }
};

} // namespace ocha::unity
