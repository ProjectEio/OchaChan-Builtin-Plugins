#pragma once
#include "player.hpp"
namespace caramel {
struct Canvas : Compositor {
    vector<u32> frame;
    static int width(const Line::Glyphs &glyphs) {
        int w = 0;
        for (auto g : glyphs)
            w += g->width;
        return w;
    }
    void glyphs(const Line::Glyphs &glyphs, int x, int y, u32 color) {
        for (auto g : glyphs) {
            for (int j = max(0, -y); j < min(g->height, H - y); ++j) {
                for (int i = max(0, -x); i < min(g->width, W - x); ++i) {
                    unsigned alpha = g->alpha[j * g->width + i];
                    if (!alpha)
                        continue;
                    int k = (y + j) * W + x + i;
                    if (x + i + 1 < W && y + j + 1 < H)
                        frame[k + W + 1] = blend(frame[k + W + 1], 0xff000000, alpha);
                    frame[k] = blend(frame[k], color, alpha);
                }
            }
            x += g->width;
        }
    }
    void dialogue(const Typography &font, const Line &line) {
        struct Piece {
            const Line::Run *run;
            int x, row;
        };
        vector<Piece> runs;
        int x = 34, row = 0;
        for (auto &r : line.body) {
            if (r.newline || x + r.width > W - 34) {
                x = 34;
                ++row;
            }
            if (r.newline)
                continue;
            runs.push_back({&r, x, row});
            x += r.width;
        }
        int lineHeight = int(font.main.size + font.small.size + 3);
        int top = max(0, 545 - (row + 1) * lineHeight),
            y0 = max(0, top - (line.name.empty() ? 12 : int(font.name.size) + 14));
        for (int y = y0; y < 552; ++y)
            for (int i = 16; i < W - 16; ++i) {
                auto &color = frame[y * W + i];
                color = blend(color, 0xff24181b, 194);
            }
        glyphs(line.name, 38, y0 + 5, 0xffdbeaff);
        for (auto &[r, left, lineIndex] : runs) {
            int y = top + lineIndex * lineHeight;
            glyphs(r->base, left, y + int(font.small.size), 0xffffffff);
            if (!r->ruby.empty())
                glyphs(r->ruby, left + (r->width - width(r->ruby)) / 2, y, 0xfff3f4ff);
        }
    }
    bool render(const Player &vm, float ms, bool hide = false) {
        if (!vm.game || !isfinite(ms) || ms < 0)
            return false;
        erase_if(captures, [](const auto &row) { return row.first.expired(); });
        size_t budget = 64u << 20;
        if (!compose(*vm.game, vm.view, frame, min(ms, 3600000.f), budget, 0))
            return false;
        if (!hide && vm.message && vm.game->type.main.size)
            dialogue(vm.game->type, *vm.message);
        return true;
    }
};
} // namespace caramel
