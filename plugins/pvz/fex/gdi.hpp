#pragma once
#include <ft2build.h>
#include FT_FREETYPE_H
#include <map>
#include <array>
#include <string>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <vector>

namespace pvzfex {
struct Graphics {
    using U = uint32_t;
    struct DC {
        U font = 0, bitmap = 0, brush = 0, color = 0, bkMode = 2;
        int l = 0, t = 0, r = 8192, b = 8192;
    };
    struct Bitmap {
        U addr = 0, w = 0, h = 0, pitch = 0, depth = 0;
        bool top = false;
    };
    struct Font {
        int size = 14;
        std::array<unsigned char, 60> info{};
    };
    std::map<U, DC> dc;
    std::map<U, Font> fonts;
    std::map<U, Bitmap> bitmaps;
    std::map<U, U> brushes;
    U next = 0x32000000;
    FT_Library lib = nullptr;
    FT_Face face = nullptr;
    // One face per session. Cache coverage, never the destination colour,
    // background or clip. Bound storage even when a game cycles font sizes.
    struct Glyph {
        U ch = 0, width = 0, rows = 0;
        int size = 0, step = 0, left = 0, top = 0;
        std::vector<unsigned char> coverage;
    };
    std::array<Glyph, 512> glyphs;
    ~Graphics() {
        if (face)
            FT_Done_Face(face);
        if (lib)
            FT_Done_FreeType(lib);
    }
    bool prepare(const std::string &font, int size) {
        if (!lib && FT_Init_FreeType(&lib))
            return false;
        if (!face) {
            for (const char *path : {font.c_str(), "/system/fonts/NotoSansCJK-Regular.ttc",
                                     "/system/fonts/Roboto-Regular.ttf"}) {
                if (*path && !FT_New_Face(lib, path, 0, &face))
                    break;
            }
        }
        // The on-screen keyboard can also change this face's pixel size.
        return face && (face->size->metrics.y_ppem == size || !FT_Set_Pixel_Sizes(face, 0, size));
    }
    const Glyph *rasterize(U ch, int size, Glyph &scratch) {
        auto &slot = glyphs[(ch * 31u + U(size)) % glyphs.size()];
        if (slot.ch == ch && slot.size == size)
            return &slot;
        if (FT_Load_Char(face, ch, FT_LOAD_RENDER))
            return nullptr;
        const auto *g = face->glyph;
        const auto &bmp = g->bitmap;
        const size_t pixels = size_t(bmp.width) * bmp.rows;
        if (pixels && bmp.pixel_mode != FT_PIXEL_MODE_GRAY && bmp.pixel_mode != FT_PIXEL_MODE_MONO)
            return nullptr;
        auto &out = pixels <= 4096 ? slot : scratch;
        out.ch = ch;
        out.size = size;
        out.step = g->advance.x >> 6;
        out.left = g->bitmap_left;
        out.top = g->bitmap_top;
        out.width = bmp.width;
        out.rows = bmp.rows;
        out.coverage.resize(pixels);
        if (pixels) {
            for (U y = 0; y < bmp.rows; ++y) {
                const auto *row = bmp.buffer + ptrdiff_t(y) * bmp.pitch;
                auto *dst = out.coverage.data() + size_t(y) * bmp.width;
                if (bmp.pixel_mode == FT_PIXEL_MODE_MONO) {
                    for (U x = 0; x < bmp.width; ++x)
                        dst[x] = (row[x / 8] & (0x80 >> (x % 8))) ? 255 : 0;
                } else {
                    std::memcpy(dst, row, bmp.width);
                }
            }
        }
        return &out;
    }
    template <class Host>
    static bool plotFast(Host &host, const DC &ctx, const Bitmap &bmp, bool screen, int x, int y, U color,
                         unsigned coverage = 255) {
        if (x < ctx.l || y < ctx.t || x >= ctx.r || y >= ctx.b || x < 0 || y < 0 || U(x) >= bmp.w ||
            U(y) >= bmp.h || !bmp.addr)
            return false;
        U stride = bmp.depth / 8;
        U offset = (bmp.top ? U(y) : bmp.h - 1 - y) * bmp.pitch + x * stride;
        auto p = static_cast<unsigned char *>(host.address(bmp.addr + offset, stride));
        if (!p)
            return false;
        if (coverage == 255) {
            for (int i = 0; i < 3; i++)
                p[i] = static_cast<unsigned char>(color >> (8 * (screen ? i : 2 - i)));
        } else {
            for (int i = 0; i < 3; i++) {
                auto ch = static_cast<unsigned char>(color >> (8 * (screen ? i : 2 - i)));
                p[i] = (coverage * ch + (255 - coverage) * p[i] + 127) / 255;
            }
        }
        if (stride == 4)
            p[3] = 255;
        if (screen)
            host.dirty = true;
        return true;
    }
    template <class Host> bool plot(Host &host, U id, int x, int y, U color, unsigned coverage = 255) {
        auto &ctx = dc[id];
        bool screen = id == Host::screenDC;
        Bitmap bmp = screen ? Bitmap{host.pixels, host.width, host.height, host.width * 4, 32, true}
                            : bitmaps[ctx.bitmap];
        return plotFast(host, ctx, bmp, screen, x, y, color, coverage);
    }
    template <class Host> int draw(Host &host, U id, int x, int y, U ptr, U n, bool wide, bool render) {
        auto &ctx = dc[id];
        bool screen = id == Host::screenDC;
        Bitmap target = screen ? Bitmap{host.pixels, host.width, host.height, host.width * 4, 32, true}
                               : bitmaps[ctx.bitmap];
        auto size = fonts[ctx.font].size;
        if (n > 65536 || !host.valid(ptr, n * (wide ? 2 : 1)))
            return -1;
        auto in = static_cast<const unsigned char *>(host.address(ptr, n * (wide ? 2 : 1)));
        bool ready = prepare(face ? std::string{} : host.data + "/fzse_gbk.ttf", size);
        int advance = 0, baseline = ready ? face->size->metrics.ascender >> 6 : size;
        Glyph scratch;
        for (U i = 0; i < n; ++i) {
            U ch = in[i * (wide ? 2 : 1)];
            if (wide)
                ch |= U(in[2 * i + 1]) << 8;
            else if (ch >= 129 && ch <= 254 && i + 1 < n && in[i + 1] >= 64 && in[i + 1] < 255) {
                ch = Host::gbk[(ch - 129) * 191 + in[i + 1] - 64];
                ++i;
            }
            if (!render) {
                if (ready && !FT_Load_Char(face, ch, FT_LOAD_DEFAULT))
                    advance += face->glyph->advance.x >> 6;
                else
                    advance += ch > 255 ? size : (size + 1) / 2;
                continue;
            }
            const auto *g = ready ? rasterize(ch, size, scratch) : nullptr;
            if (!g)
                return -1;
            if (ctx.bkMode == 2)
                for (int j = 0; j < size; ++j)
                    for (int k = 0; k < g->step; ++k)
                        plotFast(host, ctx, target, screen, x + advance + k, y + j, 0xffffff);
            for (U j = 0; j < g->rows; ++j)
                for (U k = 0; k < g->width; ++k) {
                    auto alpha = g->coverage[j * g->width + k];
                    if (alpha)
                        plotFast(host, ctx, target, screen, x + advance + g->left + int(k),
                                 y + baseline - g->top + int(j), ctx.color, alpha);
                }
            advance += g->step;
        }
        return advance;
    }
};
} // namespace pvzfex
