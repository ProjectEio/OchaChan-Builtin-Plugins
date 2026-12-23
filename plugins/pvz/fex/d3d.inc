case DirectDrawCreateEx: {
    static const uint8_t kIidDD7[16] = {0xc0, 0x5e, 0xe6, 0x15, 0x9c, 0x3b, 0xd2, 0x11,
                                        0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b};
    bool want7 = false;
    if (a(3)) {
        if (auto p = address(a(3), 16))
            want7 = std::memcmp(p, kIidDD7, 16) == 0;
    }
    if (a(2))
        write(a(2), want7 ? dd7 : dd);
    return finish(0);
}
case Direct3DCreate8: {
    static const char *noD3d7 = std::getenv("OCHA_NO_D3D7");
    if (noD3d7 && *noD3d7)
        return finish(0);
    return finish(d3d8);
}
case DD7Query:
case DDQuery: {
    static const uint8_t kIidDD[16] = {0x80, 0xdb, 0x14, 0x6c, 0x33, 0xa7, 0xce, 0x11,
                                       0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60};
    static const uint8_t kIidDD7[16] = {0xc0, 0x5e, 0xe6, 0x15, 0x9c, 0x3b, 0xd2, 0x11,
                                        0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b};
    static const uint8_t kIidD3D7[16] = {0x77, 0x9e, 0x04, 0xf5, 0x61, 0x48, 0xd2, 0x11,
                                         0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8};
    static const char *noD3d7 = std::getenv("OCHA_NO_D3D7");
    const bool allow3d = !(noD3d7 && *noD3d7);
    if (a(3))
        write(a(3), 0);
    if (a(2) && a(3)) {
        if (auto p = address(a(2), 16)) {
            if (std::memcmp(p, kIidDD7, 16) == 0) {
                write(a(3), dd7);
                return finish(0);
            }
            if (std::memcmp(p, kIidDD, 16) == 0) {
                write(a(3), dd);
                return finish(0);
            }
            if (allow3d && std::memcmp(p, kIidD3D7, 16) == 0) {
                write(a(3), d3d7);
                return finish(0);
            }
        }
    }
    return finish(0x80004002);
}
case SurfaceQuery: {
    static const uint8_t kIidSurf[16] = {0x81, 0xdb, 0x14, 0x6c, 0x33, 0xa7, 0xce, 0x11,
                                         0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60};
    static const uint8_t kIidSurf7[16] = {0x80, 0x5a, 0x67, 0x06, 0x9b, 0x3b, 0xd2, 0x11,
                                          0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b};
    if (a(3))
        write(a(3), 0);
    if (a(2) && a(3)) {
        if (auto p = address(a(2), 16)) {
            if (std::memcmp(p, kIidSurf, 16) == 0 || std::memcmp(p, kIidSurf7, 16) == 0) {
                if (surfaces.count(a(1)))
                    ++surfaces.at(a(1)).refs;
                write(a(3), a(1));
                return finish(0);
            }
        }
    }
    return finish(0x80004002);
}
case DD7SetDisplayMode:
    return finish((a(2) == width && a(3) == height && (a(4) == 32 || a(4) == 16)) ? 0 : 0x80070057);
case DD7GetAvailableVidMem:
    if (a(3))
        write(a(3), 256u << 20);
    if (a(4))
        write(a(4), 256u << 20);
    return finish(0);
case DD7TestCooperativeLevel:
    return finish(0);
case DD7GetDeviceIdentifier: {
    // DDDEVICEIDENTIFIER2 is 1072 bytes (driver[512], desc[512], liDriverVersion(8), vendor(4), dev(4), subsys(4), rev(4), guid(16), whql(4)).
    if (auto p = static_cast<unsigned char *>(address(a(2), 1072))) {
        std::memset(p, 0, 1072);
        std::memcpy(p, "ocha_gles3.dll", 14);
        // Include "NVIDIA" so PvZ's 2009 D3DTester whitelist enables hardware 3D automatically.
        std::memcpy(p + 512, "NVIDIA Compat (Ocha D3D7 GLES3)", 31);
        uint32_t verLo = 0x00010000, verHi = 0x00070000;
        std::memcpy(p + 1024, &verLo, 4);
        std::memcpy(p + 1028, &verHi, 4);
        uint32_t vendor = 0x10de, dev = 0x0614;
        std::memcpy(p + 1032, &vendor, 4);
        std::memcpy(p + 1036, &dev, 4);
    }
    return finish(0);
}
case DD7RestoreAllSurfaces:
    return finish(0);
case D3D7Query:
case D3DDevQuery:
case D3D8Query:
    if (a(3))
        write(a(3), 0);
    return finish(0x80004002);
case D3D7AddRef:
case D3DDevAddRef:
case D3D8AddRef:
    return finish(2);
case D3DDevRelease:
    {
        static const char *tr = std::getenv("OCHA_TRACE_D3D");
        if (tr && *tr)
            std::fprintf(stderr, "D3DDevRelease calls=%llu tris=%llu\n",
                         (unsigned long long)d3d.drawCalls, (unsigned long long)d3d.triCount);
        d3d.created = false;
        d3d.inScene = false;
        d3d.frameReady = false;
        d3d.pendingReadback = false;
        d3d.cmds.clear();
        d3d.vertices.clear();
        d3d.presentCmds.clear();
        d3d.presentVertices.clear();
        d3d.releaseSnapshots();
    }
    return finish(0);
case D3D7Release:
    return finish(0);
case D3D8Release:
    return finish(0);
case D3D7CreateDevice: {
    static const char *tr = std::getenv("OCHA_TRACE_D3D");
    if (tr && *tr)
        std::fprintf(stderr, "D3D7CreateDevice target=0x%x\n", a(3));
    d3d.resetState();
    d3d.created = true;
    d3d.renderTarget = a(3) ? a(3) : surface;
    if (a(4))
        write(a(4), d3dDev7);
    return finish(0);
}
case D3D7EnumDevices:
case D3D7EnumZBufferFormats:
case D3D7EvictManagedTextures:
    return finish(0);
case D3D7CreateVertexBuffer:
    return finish(0x80004001);
case D3DDevGetCaps: {
    // D3DDEVICEDESC7 is 236 bytes (0xec); D3DPRIMCAPS is 56 bytes (14 DWORDs).
    if (auto buf = static_cast<unsigned char *>(address(a(2), 236))) {
        std::memset(buf, 0, 236);
        auto w32 = [&](size_t off, Word v) { std::memcpy(buf + off, &v, 4); };
        auto w16 = [&](size_t off, uint16_t v) { std::memcpy(buf + off, &v, 2); };
        w32(0, 0x80000 | 0x4000 | 0x2000 | 0x400); // HWRASTERIZATION|TEXVID|TEXSYS|DRAWPRIMTLVERTEX
        // dpcTriCaps at offset 60 (56 bytes: 60..115)
        w32(60, 56);
        w32(64, 0x42);             // MASKZ | CULLNONE
        w32(68, 0x1);              // DITHER
        w32(72, 0xff);             // ZCmp
        w32(76, 0x1fff);           // SrcBlend
        w32(80, 0x1fff);           // DestBlend
        w32(84, 0xff);             // AlphaCmp
        w32(88, 0x1000c);          // Shade (Gouraud + Alpha)
        w32(92, 0x1 | 0x4 | 0x8);  // TextureCaps: PERSPECTIVE | ALPHA | TRANSPARENCY (NPOT OK)
        w32(96, 0x3030700);        // TextureFilter: NEAREST + LINEAR
        w32(100, 0xff);            // TextureBlend
        w32(104, 0x3f);            // TextureAddress
        w32(116, 0x0f00);          // dwDeviceRenderBitDepth
        w32(120, 0x0f00);          // dwDeviceZBufferBitDepth
        w32(124, 1);               // dwMinTextureWidth
        w32(128, 1);               // dwMinTextureHeight
        w32(132, 4096);            // dwMaxTextureWidth
        w32(136, 4096);            // dwMaxTextureHeight
        w32(140, 8192);            // dwMaxTextureRepeat
        w32(144, 0);               // dwMaxTextureAspectRatio
        w32(148, 1);               // dwMaxAnisotropy
        w32(180, 0x3fffff);        // dwTextureOpCaps
        w16(184, 8);               // wMaxTextureBlendStages
        w16(186, 8);               // wMaxSimultaneousTextures
        w32(196, 1);               // dwVertexProcessingCaps
        static const uint8_t kHal[16] = {0xe0, 0x3d, 0xe6, 0x84, 0xaa, 0x46, 0xcf, 0x11,
                                         0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e};
        std::memcpy(buf + 204, kHal, 16);
    }
    return finish(0);
}
case D3DDevEnumTextureFormats: {
    if (d3d.enumTexStep && !s.gregs[0]) {
        d3d.enumTexStep = 0;
        return finish(0);
    }
    if (d3d.enumTexStep >= 3) {
        d3d.enumTexStep = 0;
        return finish(0);
    }
    Word fn = a(2), ctx = a(3);
    if (fn < base || fn >= gates || !valid(sp - 12, 12)) {
        d3d.enumTexStep = 0;
        return finish(0);
    }
    // Advertise A8R8G8B8 first, then X8R8G8B8, then A4R4G4B4.
    Word fmt[8]{32, 0, 0, 0, 0, 0, 0, 0};
    if (d3d.enumTexStep == 0) {
        fmt[1] = 0x41; fmt[3] = 32; fmt[4] = 0x00ff0000; fmt[5] = 0x0000ff00; fmt[6] = 0x000000ff; fmt[7] = 0xff000000;
    } else if (d3d.enumTexStep == 1) {
        fmt[1] = 0x40; fmt[3] = 32; fmt[4] = 0x00ff0000; fmt[5] = 0x0000ff00; fmt[6] = 0x000000ff; fmt[7] = 0;
    } else {
        fmt[1] = 0x41; fmt[3] = 16; fmt[4] = 0x0f00; fmt[5] = 0x00f0; fmt[6] = 0x000f; fmt[7] = 0xf000;
    }
    ++d3d.enumTexStep;
    Word tmp = teb + 0x3200;
    std::memcpy(address(tmp, sizeof fmt), fmt, sizeof fmt);
    write(sp - 4, ctx);
    write(sp - 8, tmp);
    write(sp - 12, gate(c));
    s.gregs[4] = sp - 12;
    s.callret_sp -= 16;
    std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
    s.rip = fn;
    return;
}
case D3DDevBeginScene:
    d3d.inScene = true;
    return finish(0);
case D3DDevEndScene:
    d3d.inScene = false;
    return finish(0);
case D3DDevGetDirect3D:
    if (a(2))
        write(a(2), d3d7);
    return finish(0);
case D3DDevSetRenderTarget:
    if (a(2))
        d3d.renderTarget = a(2);
    return finish(0);
case D3DDevGetRenderTarget:
    if (a(2))
        write(a(2), d3d.renderTarget ? d3d.renderTarget : surface);
    return finish(0);
case D3DDevClear: {
    // (this, dwCount, lpRects, dwFlags, dwColor, dvZ, dwStencil)
    if (a(4) & 1)
        d3d.pushClear(a(5));
    return finish(0);
}
case D3DDevSetViewport:
    if (auto p = address(a(2), 24)) {
        uint32_t vp[4];
        std::memcpy(vp, p, 16);
        d3d.vpX = vp[0];
        d3d.vpY = vp[1];
        d3d.vpW = vp[2] ? vp[2] : width;
        d3d.vpH = vp[3] ? vp[3] : height;
    }
    return finish(0);
case D3DDevGetViewport:
    if (auto p = address(a(2), 24)) {
        uint32_t vp[4] = {d3d.vpX, d3d.vpY, d3d.vpW, d3d.vpH};
        std::memcpy(p, vp, 16);
        float z[2] = {d3d.vpMinZ, d3d.vpMaxZ};
        std::memcpy(static_cast<char *>(p) + 16, z, 8);
    }
    return finish(0);
case D3DDevGetRenderState:
    if (a(3))
        write(a(3), a(2) < 256 ? d3d.rs[a(2)] : 0);
    return finish(0);
case D3DDevGetTexture:
    if (a(3))
        write(a(3), a(2) < 8 ? d3d.boundTex[a(2)] : 0);
    return finish(0);
case D3DDevGetTextureStageState:
    if (a(4))
        write(a(4), (a(2) < 8 && a(3) < 32) ? d3d.tss[a(2)][a(3)] : 0);
    return finish(0);
case D3DDevDrawPrimitive:
case D3DDevDrawIndexedPrimitive: {
    const bool indexed = (c == D3DDevDrawIndexedPrimitive);
    const Word pt = a(2), fvf = a(3), vptr = a(4);
    const Word vcount = a(5);
    if (!vptr || !vcount || vcount > 65536)
        return finish(0);
    if (!indexed && fvf == 0x1c4) {
        const auto *raw = static_cast<const uint8_t *>(address(vptr, size_t(vcount) * 32));
        if (!raw)
            return finish(0x80070057);
        d3d.appendBatch(pt, vcount, [raw](Word i) {
            return D3d7State::decodeTL(raw + size_t(i) * 32);
        });
        return finish(0);
    }
    // Compute vertex stride and field offsets from DX7 FVF flags.
    size_t stride = 0;
    const Word posType = fvf & 0x0e;
    if (posType == 0x04) stride += 16;      // XYZRHW
    else if (posType == 0x02) stride += 12; // XYZ
    else stride += 16;
    if (fvf & 0x10) stride += 12;           // NORMAL
    const size_t diffOff = (fvf & 0x40) ? stride : SIZE_MAX;
    if (fvf & 0x40) stride += 4;            // DIFFUSE
    if (fvf & 0x80) stride += 4;            // SPECULAR
    const Word texCount = (fvf >> 8) & 0x0f;
    const size_t uvOff = texCount ? stride : SIZE_MAX;
    stride += size_t(texCount) * 8;
    const auto *raw = static_cast<const uint8_t *>(address(vptr, stride * vcount));
    if (!raw)
        return finish(0x80070057);
    auto decode = [&](Word idx) {
        const uint8_t *p = raw + size_t(idx) * stride;
        D3d7State::Vertex out{};
        std::memcpy(&out.x, p, 4);
        std::memcpy(&out.y, p + 4, 4);
        if (diffOff != SIZE_MAX)
            std::memcpy(&out.color, p + diffOff, 4);
        else
            out.color = 0xffffffffu;
        if (uvOff != SIZE_MAX) {
            std::memcpy(&out.u, p + uvOff, 4);
            std::memcpy(&out.v, p + uvOff + 4, 4);
        }
        return out;
    };
    if (!indexed) {
        d3d.appendBatch(pt, vcount, decode);
    } else {
        const Word iptr = a(6), icount = a(7);
        if (!iptr || !icount || icount > 196608)
            return finish(0);
        const auto *indices = static_cast<const uint8_t *>(address(iptr, size_t(icount) * 2));
        if (!indices)
            return finish(0x80070057);
        // Preserve the original handling of out-of-range indices.
        thread_local std::vector<D3d7State::Vertex> tmp;
        tmp.clear();
        tmp.reserve(icount);
        for (Word i = 0; i < icount; ++i) {
            uint16_t index;
            std::memcpy(&index, indices + 2 * i, 2);
            if (index < vcount)
                tmp.push_back(decode(index));
        }
        d3d.appendBatch(pt, uint32_t(tmp.size()), [](Word i) { return tmp[i]; });
    }
    return finish(0);
}
case D3DDevValidateDevice:
    if (a(2))
        write(a(2), 1);
    return finish(0);
case D3DDevSetTransform:
case D3DDevGetTransform:
case D3DDevSetClipStatus:
case D3DDevGetClipStatus:
case D3DDevSetMaterial:
case D3DDevSetLight:
case D3DDevLightEnable:
case D3DDevLoad:
case D3DDevPreLoad:
    return finish(0);
case D3D8GetAdapterCount:
    return finish(1);
case D3D8GetAdapterIdentifier: {
    // D3DADAPTER_IDENTIFIER8 is 1072 bytes (Driver[512], Description[512], DriverVersion(8), VendorId, DeviceId, SubSysId, Revision, GUID, WHQLLevel).
    if (auto p = static_cast<unsigned char *>(address(a(4), 1072))) {
        std::memset(p, 0, 1072);
        std::memcpy(p, "ocha_gles3.dll", 14);
        std::memcpy(p + 512, "NVIDIA Compat (Ocha D3D7 GLES3)", 31);
        uint32_t verLo = 0x00010000, verHi = 0x00080000;
        std::memcpy(p + 1024, &verLo, 4);
        std::memcpy(p + 1028, &verHi, 4);
        uint32_t vendor = 0x10de, dev = 0x0614;
        std::memcpy(p + 1032, &vendor, 4);
        std::memcpy(p + 1036, &dev, 4);
    }
    return finish(0);
}
case D3D8Stub:
    return finish(0);
