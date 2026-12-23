case GetDeviceCaps:
switch (a(2)) {
case 2:
case 14:
    return finish(1);
case 8:
case 118:
    return finish(width);
case 10:
case 117:
    return finish(height);
case 12:
    return finish(32);
case 88:
case 90:
    return finish(96);
case 116:
    return finish(60);
default:
    return finish(0);
}
case CreateCompatibleDC:
graphics.dc.try_emplace(graphics.next);
return finish(graphics.next++);
case DeleteDC:
return finish(a(1) != screenDC && graphics.dc.erase(a(1)));
case GetStockObject: {
    Word handle = 0x33000000 + a(1);
    if (a(1) < 6)
        graphics.brushes[handle] = a(1) == 0 ? 0xffffff : 0;
    else
        graphics.fonts.try_emplace(handle);
    return finish(handle);
}
case CreateFontA:
case CreateFontIndirectA: {
    auto &font = graphics.fonts[graphics.next];
    if (c == CreateFontIndirectA) {
        if (auto p = address(a(1), 60))
            std::memcpy(font.info.data(), p, 60);
    } else {
        for (Word i = 0; i < 5; ++i) {
            Word v = a(i + 1);
            std::memcpy(font.info.data() + 4 * i, &v, 4);
        }
        for (Word i = 0; i < 8; ++i)
            font.info[20 + i] = a(6 + i);
        if (a(14))
            std::strncpy(reinterpret_cast<char *>(font.info.data() + 28), text(a(14)), 31);
    }
    int size;
    std::memcpy(&size, font.info.data(), 4);
    font.size = size ? std::clamp<int64_t>(std::abs(int64_t(size)), 1, 512) : 14;
    return finish(graphics.next++);
}
case CreateSolidBrush:
graphics.brushes[graphics.next] = a(1);
return finish(graphics.next++);
case GetObjectA: {
    auto it = graphics.fonts.find(a(1));
    if (it == graphics.fonts.end())
        return finish(0);
    if (!a(3))
        return finish(60);
    Word n = std::min(60u, a(2));
    if (auto p = address(a(3), n))
        std::memcpy(p, it->second.info.data(), n);
    return finish(n);
}
case SelectObject: {
    auto &dc = graphics.dc[a(1)];
    Word *dest = graphics.fonts.count(a(2))     ? &dc.font
                 : graphics.bitmaps.count(a(2)) ? &dc.bitmap
                 : graphics.brushes.count(a(2)) ? &dc.brush
                                                : nullptr;
    if (!dest)
        return finish(0);
    Word prev = *dest;
    *dest = a(2);
    return finish(prev);
}
case SetBkMode:
case SetTextColor: {
    auto &dc = graphics.dc[a(1)];
    auto &target = c == SetBkMode ? dc.bkMode : dc.color;
    auto prev = target;
    target = a(2);
    return finish(prev);
}
case GetTextMetricsA: {
    int size = graphics.fonts[graphics.dc[a(1)].font].size;
    auto p = static_cast<unsigned char *>(address(a(2), 56));
    if (!p)
        return;
    std::memset(p, 0, 56);
    write(a(2), size);
    write(a(2) + 4, size * 4 / 5);
    write(a(2) + 8, size - size * 4 / 5);
    write(a(2) + 20, (size + 1) / 2);
    write(a(2) + 24, size);
    write(a(2) + 28, 400);
    write(a(2) + 36, 96);
    write(a(2) + 40, 96);
    p[44] = 32;
    p[45] = 255;
    p[46] = '?';
    p[47] = 32;
    p[51] = 1;
    p[52] = 134;
    return finish(1);
}
case GetTextExtentPoint32A:
case GetTextExtentPoint32W:
case TextOutA:
case TextOutW: {
    bool draw = c == TextOutA || c == TextOutW;
    int w = graphics.draw(*this, a(1), draw ? int(a(2)) : 0, draw ? int(a(3)) : 0, a(draw ? 4 : 2),
                          a(draw ? 5 : 3), c == TextOutW || c == GetTextExtentPoint32W, draw);
    if (!draw && w >= 0) {
        write(a(4), w);
        write(a(4) + 4, graphics.fonts[graphics.dc[a(1)].font].size);
    }
    return finish(w >= 0);
}
case GetCharABCWidthsW: {
    if (a(3) < a(2) || a(3) > 65535)
        return finish(0);
    int size = graphics.fonts[graphics.dc[a(1)].font].size;
    if (!graphics.prepare(data + "/fzse_gbk.ttf", size))
        return finish(0);
    for (Word i = a(2); i <= a(3); ++i) {
        if (FT_Load_Char(graphics.face, i, FT_LOAD_DEFAULT))
            return finish(0);
        auto &m = graphics.face->glyph->metrics;
        Word p = a(4) + (i - a(2)) * 12;
        write(p, m.horiBearingX >> 6);
        write(p + 4, m.width >> 6);
        write(p + 8, (m.horiAdvance - m.width - m.horiBearingX) >> 6);
    }
    return finish(1);
}
case CreateDIBSection: {
    Word info = a(2), w = read(info + 4), bits = read(info + 12) >> 16;
    int h = int32_t(read(info + 8));
    if (read(info) < 40 || !w || w > 8192 || !h || h > 8192 || h < -8192 || (bits != 24 && bits != 32))
        return finish(0);
    Word pitch = ((w * bits + 31) / 32) * 4, ptr = heapAlloc(pitch * std::abs(h), true);
    if (!ptr)
        return finish(0);
    graphics.bitmaps[graphics.next] = {ptr, w, Word(std::abs(h)), pitch, bits, h < 0};
    write(a(4), ptr);
    return finish(graphics.next++);
}
case DeleteObject: {
    auto i = graphics.bitmaps.find(a(1));
    if (i != graphics.bitmaps.end()) {
        heapFree(i->second.addr);
        graphics.bitmaps.erase(i);
        return finish(1);
    }
    return finish(graphics.fonts.erase(a(1)) || graphics.brushes.erase(a(1)));
}
case IntersectClipRect: {
    auto &d = graphics.dc[a(1)];
    d.l = std::max(d.l, int(a(2)));
    d.t = std::max(d.t, int(a(3)));
    d.r = std::min(d.r, int(a(4)));
    d.b = std::min(d.b, int(a(5)));
    return finish(d.r > d.l && d.b > d.t ? 2 : 1);
}
case FillRect: {
    auto color = graphics.brushes[a(3)];
    const auto &dc = graphics.dc[a(1)];
    const bool screen = a(1) == screenDC;
    const Graphics::Bitmap bmp =
        screen ? Graphics::Bitmap{pixels, width, height, width * 4, 32, true} : graphics.bitmaps[dc.bitmap];
    int y0 = std::max({0, dc.t, int(read(a(2) + 4))}),
        y1 = std::min({int(bmp.h), dc.b, int(read(a(2) + 12))});
    int x0 = std::max({0, dc.l, int(read(a(2)))}), x1 = std::min({int(bmp.w), dc.r, int(read(a(2) + 8))});
    for (int row = y0; row < y1; ++row)
        for (int col = x0; col < x1; ++col)
            graphics.plotFast(*this, dc, bmp, screen, col, row, color);
    return finish(1);
}
case BitBlt:
case StretchBlt: {
    auto b = graphics.bitmaps[graphics.dc[a(6)].bitmap];
    if (!b.addr || a(4) > 8192 || a(5) > 8192 || a(c == BitBlt ? 9 : 11) != 0xcc0020)
        return finish(0);
    const auto &dc = graphics.dc[a(1)];
    const bool screen = a(1) == screenDC;
    const Graphics::Bitmap dst =
        screen ? Graphics::Bitmap{pixels, width, height, width * 4, 32, true} : graphics.bitmaps[dc.bitmap];
    Word sw = c == BitBlt ? a(4) : a(9), sh = c == BitBlt ? a(5) : a(10);
    for (Word j = 0; j < a(5); ++j)
        for (Word i = 0; i < a(4); ++i) {
            Word sx = a(7) + i * sw / a(4), sy = a(8) + j * sh / a(5);
            if (sx >= b.w || sy >= b.h)
                continue;
            auto p = static_cast<unsigned char *>(
                address(b.addr + (b.top ? sy : b.h - 1 - sy) * b.pitch + sx * (b.depth / 8), 3));
            if (!p)
                return;
            graphics.plotFast(*this, dc, dst, screen, int(a(2) + i), int(a(3) + j),
                              p[2] | (p[1] << 8) | (p[0] << 16));
        }
    return finish(1);
}
