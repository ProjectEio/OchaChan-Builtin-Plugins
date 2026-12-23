#pragma once
#include "shim.hpp"
#include "runtime/gpu_renderer.hpp"

namespace pvzfex {
// The host forwards physical keys but has no text editor in the game view.
// Use the unused right margin for a keyboard toggle. No guest pixels change.
struct Keyboard {
    static constexpr const char *rows[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL<", "ZXCVBNM _>"};
    static constexpr int top = 432, keyW = 96, keyH = 72;
    unsigned texture = 0;
    bool open = false, consumed = false;
    static const char *label(char c, char (&tmp)[2]) {
        switch (c) {
        case '<':
            return "DEL";
        case '>':
            return "OK";
        case ' ':
            return "SPACE";
        default:
            tmp[0] = c;
            tmp[1] = 0;
            return tmp;
        }
    }
    static void paintKey(std::vector<Word> &pixels, FT_Face face, int x, int y, char c) {
        constexpr int stride = keyW * 10;
        Word color = c == '>' ? 0xff73601c : c == '<' ? 0xff49385d : 0xff45352b;
        for (int row = y + 3; row < y + keyH - 3; ++row)
            std::fill_n(pixels.data() + stride * row + x + 3, keyW - 6, color);
        char tmp[2];
        auto text = label(c, tmp);
        FT_Set_Pixel_Sizes(face, 0, text[1] ? 18 : 29);
        int width = 0;
        for (auto p = text; *p; ++p)
            if (!FT_Load_Char(face, *p, FT_LOAD_DEFAULT))
                width += face->glyph->advance.x >> 6;
        int start = x + (keyW - width) / 2;
        int base = y + keyH / 2 + (text[1] ? 7 : 10);
        for (auto p = text; *p; ++p) {
            if (FT_Load_Char(face, *p, FT_LOAD_RENDER))
                continue;
            auto gly = face->glyph;
            auto &bmp = gly->bitmap;
            for (unsigned j = 0; j < bmp.rows; ++j)
                for (unsigned k = 0; k < bmp.width; ++k) {
                    int px = start + gly->bitmap_left + int(k), py = base - gly->bitmap_top + int(j);
                    if (px < x || py < y || px >= x + keyW || py >= y + keyH)
                        continue;
                    Word a = bmp.buffer[j * bmp.pitch + k], value = 0xff000000;
                    for (int bit : {0, 8, 16})
                        value |= ((255 * a + ((color >> bit) & 255) * (255 - a)) / 255) << bit;
                    pixels[stride * py + px] = value;
                }
            start += gly->advance.x >> 6;
        }
    }
    void draw(Shim &app, ocha::runtime::GpuRenderer &gpu) {
        gpu.drawColorRect(1150, 626, 100, 64, open ? 0xff206957 : 0xff202832);
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 6; ++i)
                gpu.drawColorRect(1166 + 12 * i, 638 + 12 * j, 8, 7, 0xffcfdae3);
        gpu.drawColorRect(1180, 665, 40, 7, 0xffcfdae3);
        if (!open)
            return;
        if (!texture && app.graphics.prepare("", 26)) {
            std::vector<Word> keys(keyW * 10 * keyH * 4, 0xff231e19);
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 10; ++i)
                    paintKey(keys, app.graphics.face, i * keyW, j * keyH, rows[j][i]);
            texture = gpu.uploadTexture(keys.data(), keyW * 10, keyH * 4);
        }
        if (texture)
            gpu.drawQuad(texture, 160, top, keyW * 10, keyH * 4, 0xffffffff, false);
    }
    bool tap(Shim &app, int x, int y) {
        if (x >= 1120 && x < 1280 && y >= 600)
            open = !open;
        else if (open && x >= 160 && x < 1120 && y >= top && y < 720) {
            char c = rows[(y - top) / keyH][(x - 160) / keyW];
            if (c == '>')
                open = false;
            else {
                Word code = c == '<' ? 8 : c == '_' ? 189 : c;
                Word ch = c == '<' ? 8 : c;
                app.key(code, ch, true);
                app.key(code, ch, false);
            }
        } else
            return false;
        app.dirty = true;
        consumed = true;
        return true;
    }
    static void physical(Shim &app, std::string code, bool press) {
        Word vk = 0, ch = 0;
        if (code.size() == 4 && code.starts_with("Key"))
            vk = ch = code.back();
        else if (code.size() == 6 && code.starts_with("Digit"))
            vk = ch = code.back();
        else if (code == "Enter")
            vk = ch = 13;
        else if (code == "Backspace")
            vk = ch = 8;
        else if (code == "Space")
            vk = ch = 32;
        else if (code == "Escape")
            vk = 27;
        else if (code == "ArrowLeft")
            vk = 37;
        else if (code == "ArrowUp")
            vk = 38;
        else if (code == "ArrowRight")
            vk = 39;
        else if (code == "ArrowDown")
            vk = 40;
        if (vk)
            app.key(vk, ch, press);
    }
};
} // namespace pvzfex
