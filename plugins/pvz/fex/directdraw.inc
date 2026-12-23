case DDAddRef:
case SurfaceAddRef:
if (surfaces.count(a(1)))
    return finish(++surfaces.at(a(1)).refs);
return finish(2);
case Release:
if (a(1) != surface && surfaces.count(a(1))) {
    auto &data = surfaces.at(a(1));
    if (--data.refs > 0)
        return finish(data.refs);
    Word ptr = data.ptr;
    d3d.deadTextures.push_back(a(1));
    heapFree(ptr);
    heapFree(a(1));
    surfaces.erase(a(1));
    if (back == a(1))
        back = 0;
    if (d3d.renderTarget == a(1))
        d3d.renderTarget = 0;
}
return finish(0);
case DDCaps: {
    static const char *noD3d7 = std::getenv("OCHA_NO_D3D7");
    const bool allow3d = !(noD3d7 && *noD3d7);
    for (Word k : {1u, 2u})
        if (a(k + 1)) {
            Word p = a(k + 1), n = read(p);
            if (n < 100 || n > 512)
                return finish(0x80070057);
            if (auto buf = address(p + 4, n - 4))
                std::memset(buf, 0, n - 4);
            if (k == 1 || k == 2) {
                Word caps = 0x40 | 0x4000000 | 0x400; // BLT | CANBLTSYSMEM | COLORKEY
                if (k == 1 && allow3d)
                    caps |= 0x01 | 0x02; // DDCAPS_3D | DDCAPS_ALPHA
                write(p + 4, caps);
                write(p + 60, 256u << 20);
                write(p + 64, 256u << 20);
                if (n >= 96)
                    write(p + 92, 0x1000 | 0x2000 | 0x4000 | 0x200 | 0x40 | 0x4);
            }
        }
    return finish(0);
}
case RestoreDisplayMode:
case WaitVBlank:
return finish(0);
case GetFrequency:
write(a(2), 60);
return finish(0);
case CreateSurface: {
    if ((a(1) != dd && a(1) != dd7) || !valid(a(2), 108))
        return finish(0x80070057);
    Word p = a(2), flags = read(p + 4), caps = read(p + 104);
    uint8_t fmt = FmtRGBA8, bpp = 4;
    if (flags & 0x1000) { // DDSD_PIXELFORMAT
        Word bits = read(p + 84), rmask = read(p + 88), amask = read(p + 100);
        if (bits == 32 && rmask == 0x00ff0000) {
            fmt = amask ? FmtBGRA8 : FmtBGRX8;
            bpp = 4;
        } else if (bits == 16 && rmask == 0x0f00) {
            fmt = FmtBGRA4;
            bpp = 2;
        } else if (bits == 16 && rmask == 0xf800) {
            fmt = FmtBGR565;
            bpp = 2;
        } else if (bits == 16 && rmask == 0x7c00) {
            fmt = FmtBGRA5551;
            bpp = 2;
        }
    }
    if (caps & 0x200) {
        surfaces[surface] = {pixels, width, height, caps, 0, false, false, FmtRGBA8, 4, width * 4, 1, 0, height};
        if ((caps & 0x10) && read(p + 20) && !back)
            back = newSurface(width, height, 4);
        write(a(3), surface);
    } else {
        Word handle = newSurface(read(p + 12), read(p + 8), caps, fmt, bpp);
        if (!handle)
            return finish(0x8007000e);
        if ((caps & 0x2000) && !d3d.renderTarget)
            d3d.renderTarget = handle;
        write(a(3), handle);
    }
    return finish(0);
}
case Attached: {
    if (!back)
        back = newSurface(width, height, 4);
    if (!back)
        return finish(0x8007000e);
    if (surfaces.count(back))
        ++surfaces.at(back).refs;
    write(a(3), back);
    return finish(0);
}
case PixelFormat:
case GetMode:
case SurfaceDesc:
case Lock: {
    bool lock = c == Lock;
    Word which = c == GetMode ? surface : a(1);
    if (!surfaces.count(which) && which == surface)
        surfaces[which] = {pixels, width, height, 0x200, 0, false, false, FmtRGBA8, 4, width * 4, 1, 0, height};
    if (!surfaces.count(which))
        return finish(0x80070057);
    auto &info = surfaces.at(which);
    Word pitch = info.pitch ? info.pitch : info.w * info.bpp;
    Word desc = a(lock ? 3 : 2), format = desc;
    if (c != PixelFormat) {
        if (!valid(desc, 108) || read(desc) < 108 || (lock && info.locked))
            return finish(0x80070057);
        const bool presentFence = lock && which != surface && which == d3d.renderTarget &&
                                  !d3d.inScene && !d3d.cmds.empty() && !a(2) && a(4) == 0x11 &&
                                  isPresentFence(s, a(0), which);
        if (presentFence) {
            ++d3d.presentFences;
        } else if (lock && (which == surface || which == d3d.renderTarget) &&
                   d3d.pendingReadback && d3d.readbackFn && info.bpp == 4) {
            if (auto buf = static_cast<uint32_t *>(address(info.ptr, info.w * info.h * 4))) {
                ++d3d.readbacks;
                d3d.readbackFn(buf, info.w, info.h);
                if (info.fmt == FmtBGRA8 || info.fmt == FmtBGRX8) {
                    const size_t n = size_t(info.w) * info.h;
                    for (size_t i = 0; i < n; ++i) {
                        uint32_t p = buf[i];
                        buf[i] = (p & 0xff00ff00u) | ((p & 0xffu) << 16) | ((p >> 16) & 0xffu);
                    }
                }
            }
            d3d.pendingReadback = false;
        }
        if (lock && d3d.inScene && d3d.usesTexture(which)) {
            if (const void *oldPx = address(info.ptr, size_t(pitch) * info.h))
                d3d.snapshotTexture(which, oldPx, info.w, info.h, pitch, info.fmt);
        }
        Word ptr = info.ptr;
        Word ly0 = 0, ly1 = info.h;
        if (lock && a(2)) {
            Word x = read(a(2)), y = read(a(2) + 4), b = read(a(2) + 12);
            if (x >= info.w || y >= info.h)
                return finish(0x80070057);
            ptr += y * pitch + x * info.bpp;
            ly0 = y;
            ly1 = std::min(info.h, b > y ? b : info.h);
        }
        if (lock) {
            info.lockY0 = ly0;
            info.lockY1 = ly1;
        }
        write(desc + 4, 0x100f | (lock ? 0x800 : 0));
        write(desc + 8, info.h);
        write(desc + 12, info.w);
        write(desc + 16, pitch);
        write(desc + 36, lock ? ptr : 0);
        write(desc + 104, info.caps);
        format = desc + 72;
    }
    Word masks[8]{32, 0x40, 0, 32, 255, 0xff00, 0xff0000, 0};
    switch (info.fmt) {
    case FmtBGRA8:
        masks[1] = 0x41; masks[3] = 32; masks[4] = 0x00ff0000; masks[5] = 0x0000ff00; masks[6] = 0x000000ff; masks[7] = 0xff000000;
        break;
    case FmtBGRX8:
        masks[1] = 0x40; masks[3] = 32; masks[4] = 0x00ff0000; masks[5] = 0x0000ff00; masks[6] = 0x000000ff; masks[7] = 0;
        break;
    case FmtBGRA4:
        masks[1] = 0x41; masks[3] = 16; masks[4] = 0x0f00; masks[5] = 0x00f0; masks[6] = 0x000f; masks[7] = 0xf000;
        break;
    case FmtBGR565:
        masks[1] = 0x40; masks[3] = 16; masks[4] = 0xf800; masks[5] = 0x07e0; masks[6] = 0x001f; masks[7] = 0;
        break;
    case FmtBGRA5551:
        masks[1] = 0x41; masks[3] = 16; masks[4] = 0x7c00; masks[5] = 0x03e0; masks[6] = 0x001f; masks[7] = 0x8000;
        break;
    default:
        break;
    }
    if (auto p = address(format, sizeof masks))
        std::memcpy(p, masks, sizeof masks);
    if (lock) {
        info.locked = true;
        if (which == surface)
            locked = true;
    }
    return finish(0);
}
case SurfaceCaps:
write(a(2), surfaces[a(1)].caps);
return finish(0);
case Unlock:
if (!surfaces.count(a(1)) || !surfaces.at(a(1)).locked)
    return finish(0x80070057);
{
    auto &info = surfaces.at(a(1));
    info.locked = false;
    ++info.version;
    if (a(1) == surface) {
        locked = false;
        markDirtyRows(int(info.lockY0), int(info.lockY1 ? info.lockY1 : height));
    }
}
finish(0);
if (a(1) == surface && threads.size() > 1)
    schedule(s);
return;
case IsLost:
case Restore:
case GetFlipStatus:
case GetBltStatus:
case SetClipper:
return finish(0);
case SetColorKey: {
    auto &info = surfaces[a(1)];
    info.key = a(3) ? read(a(3)) : 0;
    info.keyed = a(3) != 0;
    return finish(0);
}
case SurfaceDC: {
    if (!surfaces.count(a(1)))
        return finish(0x80070057);
    auto &info = surfaces[a(1)];
    if (a(1) == surface)
        write(a(2), screenDC);
    else {
        graphics.bitmaps[a(1)] = {info.ptr, info.w, info.h, info.w * 4, 32, true};
        graphics.dc[a(1)].bitmap = a(1);
        write(a(2), a(1));
    }
    return finish(0);
}
case ReleaseDC2:
graphics.dc.erase(a(2));
if (a(1) == surface)
    markDirtyRows(0, height);
return finish(0);
case Flip:
case FastBlt:
case Blt: {
    Word dest = a(1), src = c == Flip ? (a(2) ? a(2) : back) : c == FastBlt ? a(4) : a(3);
    bool fill = c == Blt && (a(5) & 0x400) && a(6);
    if (!surfaces.count(dest) || (!fill && !surfaces.count(src)))
        return finish(0x80070057);
    // D3D7 hardware fast-present: skip 800x600 CPU memcpy when presenting the D3D render target.
    if (!fill && dest == surface && d3d.created && (d3d.frameReady || !d3d.cmds.empty()) &&
        (c == Flip || src == d3d.renderTarget || src == back)) {
        if (!d3d.cmds.empty())
            d3d.snapshotForPresent();
        dirty = true;
        finish(0);
        if (threads.size() > 1)
            schedule(s);
        return;
    }
    auto &d = surfaces.at(dest);
    auto &v = fill ? d : surfaces.at(src);
    int dx = 0, dy = 0, dw = d.w, dh = d.h, sx = 0, sy = 0, sw = v.w, sh = v.h;
    auto region = [&](Word p, int &left, int &top, int &w, int &h) {
        if (p) {
            left = int(read(p));
            top = int(read(p + 4));
            w = int(read(p + 8) - Word(left));
            h = int(read(p + 12) - Word(top));
        }
    };
    if (c == Blt) {
        region(a(2), dx, dy, dw, dh);
        region(a(4), sx, sy, sw, sh);
    }
    if (c == FastBlt) {
        dx = int(a(2));
        dy = int(a(3));
        region(a(5), sx, sy, sw, sh);
        dw = sw;
        dh = sh;
    }
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 || std::max({dw, dh, sw, sh}) > 16384)
        return finish(0x80070057);
    if (d.bpp != 4 || v.bpp != 4) {
        const size_t dpitch = d.pitch ? d.pitch : size_t(d.w) * d.bpp;
        const size_t spitch = v.pitch ? v.pitch : size_t(v.w) * v.bpp;
        auto outB = static_cast<uint8_t *>(address(d.ptr, dpitch * d.h));
        auto inB = static_cast<const uint8_t *>(address(v.ptr, spitch * v.h));
        if (!outB || !inB)
            return;
        if (d.bpp == v.bpp && dw == sw && dh == sh) {
            int cx0 = std::max({0, -dx, -sx}), cy0 = std::max({0, -dy, -sy});
            int cx1 = std::min({dw, int(d.w) - dx, int(v.w) - sx});
            int cy1 = std::min({dh, int(d.h) - dy, int(v.h) - sy});
            for (int j = cy0; j < cy1; ++j)
                std::memmove(outB + size_t(dy + j) * dpitch + size_t(dx + cx0) * d.bpp,
                             inB + size_t(sy + j) * spitch + size_t(sx + cx0) * v.bpp,
                             size_t(cx1 - cx0) * d.bpp);
        }
        ++d.version;
        finish(0);
        if (threads.size() > 1)
            schedule(s);
        return;
    }
    auto out = static_cast<Word *>(address(d.ptr, d.w * d.h * 4));
    auto in = static_cast<const Word *>(address(v.ptr, v.w * v.h * 4));
    if (!out || !in)
        return;
    Word color = fill ? read(a(6) + 80) | 0xff000000 : 0;
    int touchY0 = 0, touchY1 = int(d.h);
    if (fill) {
        int x0 = std::max(0, dx), y0 = std::max(0, dy);
        int x1 = std::min(int(d.w), dx + dw), y1 = std::min(int(d.h), dy + dh);
        touchY0 = y0;
        touchY1 = y1;
        if (x1 > x0 && y1 > y0) {
            const size_t span = size_t(x1 - x0);
            for (int row = y0; row < y1; ++row)
                std::fill_n(out + size_t(row) * d.w + x0, span, color);
        }
    } else if (dw == sw && dh == sh) {
        int cx0 = std::max({0, -dx, -sx}), cy0 = std::max({0, -dy, -sy});
        int cx1 = std::min({dw, int(d.w) - dx, int(v.w) - sx});
        int cy1 = std::min({dh, int(d.h) - dy, int(v.h) - sy});
        touchY0 = dy + cy0;
        touchY1 = dy + cy1;
        if (cx1 > cx0 && cy1 > cy0) {
            const int span = cx1 - cx0;
            const bool reverse = (dest == src && dy > sy);
            if (!v.keyed) {
                const size_t bytesRow = size_t(span) * 4;
                for (int k = 0; k < cy1 - cy0; ++k) {
                    const int j = reverse ? (cy1 - 1 - k) : (cy0 + k);
                    std::memmove(out + size_t(dy + j) * d.w + (dx + cx0),
                                 in + size_t(sy + j) * v.w + (sx + cx0), bytesRow);
                }
            } else {
                const Word key = v.key;
                for (int k = 0; k < cy1 - cy0; ++k) {
                    const int j = reverse ? (cy1 - 1 - k) : (cy0 + k);
                    Word *dstRow = out + size_t(dy + j) * d.w + (dx + cx0);
                    const Word *srcRow = in + size_t(sy + j) * v.w + (sx + cx0);
                    for (int i = 0; i < span; ++i) {
                        const Word pixel = srcRow[i];
                        if (pixel != key)
                            dstRow[i] = pixel;
                    }
                }
            }
        }
    } else {
        touchY0 = dy;
        touchY1 = dy + dh;
        for (int j = 0; j < dh; ++j) {
            Word row = Word(dy) + j, from = Word(sy) + j * sh / dh;
            if (row >= d.h || from >= v.h)
                continue;
            for (int i = 0; i < dw; ++i) {
                Word col = Word(dx) + i, ix = Word(sx) + i * sw / dw;
                if (col >= d.w || ix >= v.w)
                    continue;
                Word pixel = in[from * v.w + ix];
                if (!v.keyed || pixel != v.key)
                    out[row * d.w + col] = pixel;
            }
        }
    }
    ++d.version;
    if (dest == surface)
        markDirtyRows(touchY0, touchY1);
    finish(0);
    if (threads.size() > 1)
        schedule(s);
    return;
}
case CreateClipper:
write(a(3), gates + 0x9800);
return finish(0);
case ClipHwnd:
clipWindow = a(3);
return finish(0);
case ClipGetHwnd:
write(a(2), clipWindow);
return finish(0);
case VBlankStatus:
write(a(2), ((micros() * 60) % 1000000) > 950000);
return finish(0);
case ScanLine:
write(a(2), ((micros() * 60) % 1000000) * height / 1000000);
return finish(0);
