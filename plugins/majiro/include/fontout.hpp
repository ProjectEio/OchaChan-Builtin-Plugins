#pragma once
#include "pages.hpp"

namespace ocha::majiro {
struct TextStamp {
    vector<u32> letters;
    int half = 10, height = 20, bold = 0, shadow = -1;
    u32 color = 0xffffff;
};

// fontout is a paint operation on a named page. It advances a thread-local
// pen and remains in that page's display list after the pen has moved.
struct FontOut {
    struct Pen {
        int page = Pages::front, x = 0, y = 0;
        int half = 10, height = 20, step = 25, bold = 0;
        u32 color = 0xffffff;
        int shadow = -1;
        string face;
    };
    Pen pen;
    vector<Pen> saved;

    template <class Args>
    bool run(u32 id, const Args &args, Pages &pages, Picture &scene, bool &failed) {
        size_t n = args.size();
        auto number = [&](size_t i, int def = 0) { return i < n ? args[i].i : def; };
        auto bad = [&]() { return failed = true; };
        switch (id) {
        case 0xb75c3b5f: // fontout_push
            if (n || saved.size() >= 64)
                return bad();
            saved.push_back(pen);
            break;
        case 0x9a661709:
            if (n || saved.empty())
                return bad();
            pen = std::move(saved.back());
            saved.pop_back();
            break;
        case 0xe186d19a: // fontout_font
            if (n < 1 || n > 5 || args[0].s.size() > 1024)
                return bad();
            pen.face = args[0].s;
            pen.height = number(1, 20);
            pen.half = number(2, pen.height / 2);
            if (pen.height <= 0 || pen.height > 256 || pen.half <= 0 || pen.half > 256)
                return bad();
            pen.step = number(3, pen.height * 5 / 4);
            pen.bold = number(4);
            break;
        case 0x57f6310d: // fontout_locate
            if (n != 3 || (number(0) != Pages::front && !pages.get(number(0))))
                return bad();
            pen.page = number(0);
            pen.x = number(1);
            pen.y = number(2);
            break;
        case 0x90816c6e:
            if (n != 1 && n != 2)
                return bad();
            pen.color = u32(number(0));
            pen.shadow = number(1, -1);
            break;
        case 0x35a89417: { // fontout
            if (n != 1 && n != 3 && n != 4)
                return bad();
            if (args[0].s.empty())
                break;
            if (pen.x < -65536 || pen.x > 65536 || pen.y < -65536 || pen.y > 65536 ||
                number(1) < 0 || number(1) > 65536 || number(2) < 0 || number(2) > 65536)
                return bad();
            auto text = make_shared<TextStamp>();
            auto &s = args[0].s;
            int w = 0;
            for (size_t j = 0; j < s.size();) {
                u32 c = u8(s[j++]);
                if (c >= 128) {
                    unsigned more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
                    if (c < 0xc2 || s.size() - j < more)
                        return bad();
                    c &= (0x7f >> (more + 1));
                    while (more--) {
                        u8 b = u8(s[j++]);
                        if ((b & 0xc0) != 0x80)
                            return bad();
                        c = (c << 6) | (b & 63);
                    }
                }
                text->letters.push_back(c);
                w += pen.half * (c < 128 || (c >= 0xff61 && c <= 0xff9f) ? 1 : 2);
                if (w > 16384 || text->letters.size() > 4096)
                    return bad();
            }
            text->height = pen.height;
            text->half = pen.half;
            text->color = pen.color;
            text->shadow = pen.shadow;
            text->bold = pen.bold;
            int x = pen.x, y = pen.y;
            if (number(1) > 0) {
                if (!number(3))
                    x += (number(1) - w) / 2;
                else if (number(3) == -2)
                    x += number(1) - w;
            }
            if (number(2) > 0)
                y += (number(2) - pen.height) / 2;
            Blit op;
            op.dest = {x, y, w, pen.height};
            op.caption = std::move(text);
            if (!pages.write(scene, pen.page, std::move(op)))
                return bad();
            pen.x += w;
            break;
        }
        default:
            return false;
        }
        return true;
    }
};
} // namespace ocha::majiro
