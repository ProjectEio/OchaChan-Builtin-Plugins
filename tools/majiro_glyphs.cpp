// Rasterize Majiro fontout operations in the private plugin library.
// The game owns the immutable bytes. No system font search or registration.
#include "media_api.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include <algorithm>
#include <new>

namespace {
struct Typeface {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    ~Typeface() {
        if (face)
            FT_Done_Face(face);
        if (library)
            FT_Done_FreeType(library);
    }
};
} // namespace

OCHA_MEDIA_EXPORT void *ocha_majiro_font_open(const uint8_t *data, unsigned length) {
    if (!data || length < 12 || length > (64u << 20))
        return nullptr;
    auto font = new (std::nothrow) Typeface();
    if (!font)
        return nullptr;
    if (FT_Init_FreeType(&font->library) ||
        FT_New_Memory_Face(font->library, data, length, 0, &font->face) ||
        FT_Select_Charmap(font->face, FT_ENCODING_UNICODE)) {
        delete font;
        return nullptr;
    }
    return font;
}

OCHA_MEDIA_EXPORT void ocha_majiro_font_close(void *font) { delete static_cast<Typeface *>(font); }

// Output is a white premultiplied texture. The page compositor supplies the
// separate ink and shadow colors. The pen advances by one or two half-cells.
OCHA_MEDIA_EXPORT int ocha_majiro_font_draw(void *font, const uint32_t *codepoints, unsigned count,
                                            uint32_t *out, int width, int height, int half,
                                            int bold) {
    if (!font || !codepoints || !out || !count || count > 4096 || width <= 0 || width > 16384 ||
        height <= 0 || height > 256 || half <= 0 || half > 256)
        return 0;
    auto face = static_cast<Typeface *>(font)->face;
    if (FT_Set_Pixel_Sizes(face, unsigned(half * 2), unsigned(height)))
        return 0;
    const auto &m = face->size->metrics;
    int baseline =
        int((height * int64_t(m.ascender)) / std::max<int64_t>(1, m.ascender - m.descender));
    int pen = 0;
    for (unsigned i = 0; i < count; ++i) {
        auto cp = codepoints[i];
        int advance = cp < 128 || (cp >= 0xff61 && cp <= 0xff9f) ? half : 2 * half;
        if (pen + advance > width)
            break;
        if (FT_Load_Char(face, cp, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING))
            return 0;
        auto glyph = face->glyph;
        if (bold)
            FT_GlyphSlot_Embolden(glyph);
        if (FT_Render_Glyph(glyph, FT_RENDER_MODE_NORMAL))
            return 0;
        auto &bitmap = glyph->bitmap;
        if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
            return 0;
        int left = pen + glyph->bitmap_left + (advance - int(glyph->advance.x / 64)) / 2;
        int top = baseline - glyph->bitmap_top;
        for (unsigned row = 0; row < bitmap.rows; ++row) {
            int y = top + int(row);
            if (y < 0 || y >= height)
                continue;
            const auto *src = bitmap.buffer + int64_t(row) * bitmap.pitch;
            for (unsigned col = 0; col < bitmap.width; ++col) {
                int x = left + int(col);
                if (x < 0 || x >= width)
                    continue;
                auto &pixel = out[y * width + x];
                pixel = std::max(pixel, uint32_t(src[col]) * 0x01010101u);
            }
        }
        pen += advance;
    }
    return pen;
}
