#pragma once
#include <GLES3/gl3.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <vector>

namespace pvzfex {

// Surface pixel format tags shared between DirectDraw7 and D3D7 GLES3 backend.
enum SurfaceFmt : uint8_t {
    FmtRGBA8 = 0,    // Primary / software DirectDraw (R,G,B,X bytes in memory)
    FmtBGRA8 = 1,    // D3D7 A8R8G8B8 (B,G,R,A bytes in memory -> GPU swizzle R<->B)
    FmtBGRX8 = 2,    // D3D7 X8R8G8B8 (B,G,R,X bytes in memory -> GPU swizzle R<->B, A=1)
    FmtBGRA4 = 3,    // D3D7 A4R4G4B4 (16-bit -> expanded into PBO as BGRA8)
    FmtBGR565 = 4,   // D3D7 R5G6B5 (16-bit -> expanded into PBO as BGRX8)
    FmtBGRA5551 = 5, // D3D7 A1R5G5B5 (16-bit -> expanded into PBO as BGRA8)
};

// CPU-side D3D7 state & command recorder (safe with or without an EGL context).
struct D3d7State {
    // The 2D shader consumes only screen XY, diffuse BGRA and the first UV.
    struct Vertex {
        float x, y;
        uint32_t color;
        float u, v;
    };
    static_assert(sizeof(Vertex) == 20);
    static Vertex decodeTL(const uint8_t *p) {
        // D3DFVF_TLVERTEX (0x1c4), 32-byte stride. Guest pointers can be unaligned.
        Vertex v;
        std::memcpy(&v, p, 8);
        std::memcpy(&v.color, p + 16, 4);
        std::memcpy(&v.u, p + 24, 4);
        std::memcpy(&v.v, p + 28, 4);
        return v;
    }
    struct DrawCmd {
        uint32_t type = 0; // D3DPT_*, or 0 for Clear
        uint32_t tex = 0;  // guest IDirectDrawSurface7 handle (0 = untextured)
        uint32_t first = 0;
        uint32_t count = 0;
        uint32_t clearColor = 0;
        int16_t vpX = 0, vpY = 0, vpW = 800, vpH = 600;
        uint8_t srcBlend = 5;   // D3DBLEND_SRCALPHA
        uint8_t dstBlend = 6;   // D3DBLEND_INVSRCALPHA
        uint8_t alphaBlend = 0; // boolean
        uint8_t alphaTest = 0;  // boolean
        uint8_t alphaRef = 0;
        uint8_t magFilter = 2; // D3DTFG_LINEAR
        uint8_t minFilter = 2; // D3DTFN_LINEAR
        uint8_t addrU = 3;     // D3DTADDRESS_CLAMP
        uint8_t addrV = 3;     // D3DTADDRESS_CLAMP
        uint8_t colorOp = 4;   // D3DTOP_MODULATE
        uint8_t alphaOp = 4;   // D3DTOP_MODULATE
        uint8_t colorArg1 = 2; // D3DTA_TEXTURE
        uint8_t colorArg2 = 0; // D3DTA_DIFFUSE
        uint8_t alphaArg1 = 2; // D3DTA_TEXTURE
        uint8_t alphaArg2 = 0; // D3DTA_DIFFUSE
        uint8_t cullMode = 1;  // D3DCULL_NONE
        uint8_t texEnable = 0; // 1 if tex != 0 && colorOp != DISABLE
        uint8_t alphaFunc = 8; // D3DCMP_ALWAYS
    };

    bool created = false;
    bool inScene = false;
    bool frameReady = false;     // true when D3D commands should be presented instead of SW surface
    bool pendingReadback = false; // true if D3DTester/app might Lock render target
    uint32_t renderTarget = 0;
    uint32_t boundTex[8]{};
    uint32_t rs[256]{};
    uint32_t tss[8][32]{};
    uint32_t vpX = 0, vpY = 0, vpW = 800, vpH = 600;
    float vpMinZ = 0.0f, vpMaxZ = 1.0f;
    uint32_t enumTexStep = 0;
    uint32_t enumDevDone = 0;
    uint32_t enumZDone = 0;
    uint64_t drawCalls = 0;
    uint64_t triCount = 0;
    uint64_t presentFences = 0, readbacks = 0;
    std::vector<Vertex> vertices;
    std::vector<DrawCmd> cmds;
    // Snapshot of the last frame's commands for presenting on eglSwapBuffers.
    std::vector<Vertex> presentVertices;
    std::vector<DrawCmd> presentCmds;
    std::vector<uint32_t> deadTextures;
    struct TexSnap {
        uint32_t w = 0, h = 0, pitch = 0;
        uint8_t fmt = FmtBGRA8;
        std::vector<uint8_t> data;
    };
    std::unordered_map<uint32_t, TexSnap> texSnaps, presentSnaps;
    uint32_t nextSnapId = 1;

    bool usesTexture(uint32_t tex) const {
        for (const auto &c : cmds)
            if (c.tex == tex)
                return true;
        return false;
    }
    void snapshotTexture(uint32_t tex, const void *src, uint32_t w, uint32_t h, uint32_t pitch,
                         uint8_t fmt) {
        if (!src || !w || !h || !pitch || !usesTexture(tex))
            return;
        const uint32_t snapId = 0xf0000000u | (nextSnapId++ & 0x0fffffffu);
        TexSnap snap;
        snap.w = w;
        snap.h = h;
        snap.pitch = pitch;
        snap.fmt = fmt;
        const size_t bytes = size_t(pitch) * h;
        snap.data.resize(bytes);
        std::memcpy(snap.data.data(), src, bytes);
        texSnaps.emplace(snapId, std::move(snap));
        for (auto &c : cmds)
            if (c.tex == tex)
                c.tex = snapId;
    }
    void releaseSnapshots() {
        for (const auto &[id, _] : texSnaps)
            deadTextures.push_back(id);
        for (const auto &[id, _] : presentSnaps)
            deadTextures.push_back(id);
        texSnaps.clear();
        presentSnaps.clear();
    }

    // Host callback installed by Player so Lock(primary/renderTarget) can read real GPU pixels.
    std::function<bool(uint32_t *outPixels, uint32_t w, uint32_t h)> readbackFn;

    D3d7State() { resetState(); }
    void resetState() {
        std::memset(rs, 0, sizeof(rs));
        std::memset(tss, 0, sizeof(tss));
        rs[15] = 0;  // ALPHATESTENABLE
        rs[19] = 2;  // SRCBLEND = ONE
        rs[20] = 1;  // DESTBLEND = ZERO
        rs[22] = 3;  // CULLMODE = CCW (PvZ sets NONE)
        rs[24] = 0;  // ALPHAREF
        rs[25] = 8;  // ALPHAFUNC = ALWAYS
        rs[27] = 0;  // ALPHABLENDENABLE
        rs[136] = 1; // CLIPPING
        rs[137] = 1; // LIGHTING
        for (int s = 0; s < 8; ++s) {
            tss[s][1] = s == 0 ? 4 : 1; // COLOROP: MODULATE / DISABLE
            tss[s][2] = 2;              // COLORARG1: TEXTURE
            tss[s][3] = 1;              // COLORARG2: CURRENT
            tss[s][4] = s == 0 ? 2 : 1; // ALPHAOP: SELECTARG1 / DISABLE
            tss[s][5] = 2;              // ALPHAARG1: TEXTURE
            tss[s][6] = 1;              // ALPHAARG2: CURRENT
            tss[s][12] = 1;             // ADDRESS: WRAP
            tss[s][13] = 1;             // ADDRESSU: WRAP
            tss[s][14] = 1;             // ADDRESSV: WRAP
            tss[s][16] = 1;             // MAGFILTER: POINT
            tss[s][17] = 1;             // MINFILTER: POINT
        }
        tss[0][3] = 0; // DIFFUSE fallback for stage 0
        tss[0][6] = 0;
        vpX = 0;
        vpY = 0;
        vpW = 800;
        vpH = 600;
    }

    void snapshotForPresent() {
        if (cmds.empty())
            return;
        for (const auto &[id, _] : presentSnaps)
            deadTextures.push_back(id);
        presentSnaps.swap(texSnaps);
        texSnaps.clear();
        presentVertices.swap(vertices);
        presentCmds.swap(cmds);
        vertices.clear();
        cmds.clear();
        frameReady = true;
    }

    void pushClear(uint32_t color) {
        DrawCmd cmd{};
        cmd.type = 0;
        cmd.clearColor = color;
        cmd.vpX = int16_t(vpX);
        cmd.vpY = int16_t(vpY);
        cmd.vpW = int16_t(vpW);
        cmd.vpH = int16_t(vpH);
        cmds.push_back(cmd);
        pendingReadback = true;
    }

    template <class Decode>
    void appendBatch(uint32_t pt, uint32_t n, Decode vertex) {
        if (!n)
            return;
        const uint32_t first = uint32_t(vertices.size());
        const bool expand = (pt == 5 || pt == 6) && n >= 3;
        const uint32_t count = expand ? (n - 2) * 3 : n;
        // Both sides of the present swap retain their high-water capacity.
        // Exact-size reserve per quad copied the entire scene on every growth.
        if (vertices.size() + count > vertices.capacity())
            vertices.reserve(std::max(vertices.size() + count,
                                      std::max<size_t>(4096, vertices.capacity() * 2)));
        if (expand) {
            // Keep the previous edge in registers. Each source vertex is read
            // once, including the common four-vertex strip (012, 213).
            Vertex a = vertex(0), b = vertex(1);
            for (uint32_t i = 2; i < n; ++i) {
                Vertex c = vertex(i);
                const bool reverse = pt == 5 && (i & 1);
                vertices.push_back(reverse ? b : a);
                vertices.push_back(reverse ? a : b);
                vertices.push_back(c);
                if (pt == 5)
                    a = b;
                b = c;
            }
            pt = 4;
        } else {
            for (uint32_t i = 0; i < n; ++i)
                vertices.push_back(vertex(i));
        }
        recordDraw(pt, first, count);
    }

    void recordDraw(uint32_t pt, uint32_t first, uint32_t count) {
        DrawCmd cmd{};
        cmd.type = pt;
        cmd.tex = (tss[0][1] == 1) ? 0u : boundTex[0];
        cmd.first = first;
        cmd.count = count;
        cmd.vpX = int16_t(vpX);
        cmd.vpY = int16_t(vpY);
        cmd.vpW = int16_t(vpW);
        cmd.vpH = int16_t(vpH);
        cmd.srcBlend = uint8_t(rs[19] ? rs[19] : 2);
        cmd.dstBlend = uint8_t(rs[20] ? rs[20] : 1);
        cmd.alphaBlend = uint8_t(rs[27] != 0);
        cmd.alphaTest = uint8_t(rs[15] != 0);
        cmd.alphaRef = uint8_t(rs[24] & 0xff);
        cmd.alphaFunc = uint8_t(rs[25] ? rs[25] : 8);
        cmd.cullMode = uint8_t(rs[22] ? rs[22] : 1);
        cmd.magFilter = uint8_t(tss[0][16] ? tss[0][16] : 1);
        cmd.minFilter = uint8_t(tss[0][17] ? tss[0][17] : 1);
        cmd.addrU = uint8_t(tss[0][13] ? tss[0][13] : 1);
        cmd.addrV = uint8_t(tss[0][14] ? tss[0][14] : 1);
        cmd.colorOp = uint8_t(tss[0][1] ? tss[0][1] : 4);
        cmd.colorArg1 = uint8_t(tss[0][2]);
        cmd.colorArg2 = uint8_t(tss[0][3]);
        cmd.alphaOp = uint8_t(tss[0][4] ? tss[0][4] : 2);
        cmd.alphaArg1 = uint8_t(tss[0][5]);
        cmd.alphaArg2 = uint8_t(tss[0][6]);
        cmd.texEnable = cmd.tex != 0 && cmd.colorOp != 1;

        // Only adjacent complete triangles can be concatenated safely.
        auto sameState = [](const DrawCmd &a, const DrawCmd &b) {
            return a.type == 4 && b.type == 4 && a.count % 3 == 0 &&
                   a.tex == b.tex && a.vpX == b.vpX && a.vpY == b.vpY &&
                   a.vpW == b.vpW && a.vpH == b.vpH && a.srcBlend == b.srcBlend &&
                   a.dstBlend == b.dstBlend && a.alphaBlend == b.alphaBlend &&
                   a.alphaTest == b.alphaTest && a.alphaRef == b.alphaRef &&
                   a.alphaFunc == b.alphaFunc && a.magFilter == b.magFilter &&
                   a.minFilter == b.minFilter && a.addrU == b.addrU && a.addrV == b.addrV &&
                   a.colorOp == b.colorOp && a.alphaOp == b.alphaOp &&
                   a.colorArg1 == b.colorArg1 && a.colorArg2 == b.colorArg2 &&
                   a.alphaArg1 == b.alphaArg1 && a.alphaArg2 == b.alphaArg2 &&
                   a.texEnable == b.texEnable;
        };

        if (pt == 4)
            triCount += count / 3;
        ++drawCalls;
        pendingReadback = true;
        if (!cmds.empty() && sameState(cmds.back(), cmd)) {
            cmds.back().count += cmd.count;
        } else {
            cmds.push_back(cmd);
        }
    }
};

// Host-side GLES3 executor with double-buffered PBO texture uploads and FBO readback.
struct D3d7Gles {
    struct TexEntry {
        GLuint glTex = 0;
        uint32_t w = 0, h = 0;
        uint64_t uploadedVer = 0;
        uint8_t fmt = FmtBGRA8;
    };

    GLuint program = 0, vao = 0, vbo = 0, whiteTex = 0;
    // Point/linear minification and magnification, three address modes per axis.
    std::array<GLuint, 2 * 2 * 3 * 3> samplers{};
    GLint locScreen = -1, locFlipY = -1, locTex = -1, locHasTex = -1;
    GLint locColorOp = -1, locAlphaOp = -1, locArgs = -1, locAlphaTest = -1;
    std::unordered_map<uint32_t, TexEntry> textures;

    // Double-buffered ping-pong ring PBO pool for zero-stall texture uploads.
    GLuint texPbo[2]{};
    GLsync texFence[2]{};
    size_t texPboCap = 0;
    size_t texPboOff = 0;
    unsigned texPboIdx = 0;

    // Offscreen FBO for D3DTester CopyPrimary Lock readback.
    GLuint readFbo = 0, readTex = 0;
    uint32_t readW = 0, readH = 0;

    static GLuint compile(GLenum type, const char *src) {
        GLuint sh = glCreateShader(type);
        if (!sh)
            return 0;
        glShaderSource(sh, 1, &src, nullptr);
        glCompileShader(sh);
        GLint ok = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(sh);
            return 0;
        }
        return sh;
    }

    bool init() {
        if (program)
            return true;
        static constexpr const char *kVert = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor; // BGRA u8 normalized
layout(location = 2) in vec2 aUv;
uniform vec2 uScreen;
uniform float uFlipY;
out vec4 vColor;
out vec2 vUv;
void main() {
    // D3D7 places pixel centers at integer coords; GLES3 places them at +0.5.
    vec2 pos = aPos + vec2(0.5);
    vec2 ndc = vec2((pos.x / uScreen.x) * 2.0 - 1.0, (1.0 - (pos.y / uScreen.y) * 2.0) * uFlipY);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor.bgra;
    vUv = aUv;
})";
        static constexpr const char *kFrag = R"(#version 300 es
precision mediump float;
in vec4 vColor;
in vec2 vUv;
uniform sampler2D uTex;
uniform int uHasTex;
uniform int uColorOp;
uniform int uAlphaOp;
uniform ivec4 uArgs; // c1, c2, a1, a2 (0=DIFFUSE, 1=CURRENT, 2=TEXTURE)
uniform vec2 uAlphaTest; // x=enabled, y=ref(0..1)
out vec4 outColor;
vec4 pick(int a, vec4 t, vec4 d) {
    return a == 2 ? t : d;
}
void main() {
    vec4 t = uHasTex != 0 ? texture(uTex, vUv) : vec4(1.0);
    vec4 c1 = pick(uArgs.x, t, vColor);
    vec4 c2 = pick(uArgs.y, t, vColor);
    vec3 rgb;
    if (uHasTex == 0 || uColorOp == 1) rgb = vColor.rgb;
    else if (uColorOp == 2) rgb = c1.rgb;
    else if (uColorOp == 3) rgb = c2.rgb;
    else if (uColorOp == 5) rgb = clamp(c1.rgb * c2.rgb * 2.0, 0.0, 1.0);
    else if (uColorOp == 6) rgb = clamp(c1.rgb * c2.rgb * 4.0, 0.0, 1.0);
    else if (uColorOp == 7) rgb = clamp(c1.rgb + c2.rgb, 0.0, 1.0);
    else rgb = c1.rgb * c2.rgb;
    vec4 a1 = pick(uArgs.z, t, vColor);
    vec4 a2 = pick(uArgs.w, t, vColor);
    float a;
    if (uHasTex == 0 || uAlphaOp == 1) a = vColor.a;
    else if (uAlphaOp == 2) a = a1.a;
    else if (uAlphaOp == 3) a = a2.a;
    else if (uAlphaOp == 5) a = clamp(a1.a * a2.a * 2.0, 0.0, 1.0);
    else if (uAlphaOp == 7) a = clamp(a1.a + a2.a, 0.0, 1.0);
    else a = a1.a * a2.a;
    if (uAlphaTest.x > 0.5 && a <= uAlphaTest.y)
        discard;
    outColor = vec4(rgb, a);
})";
        GLuint vs = compile(GL_VERTEX_SHADER, kVert);
        GLuint fs = compile(GL_FRAGMENT_SHADER, kFrag);
        if (!vs || !fs) {
            if (vs)
                glDeleteShader(vs);
            if (fs)
                glDeleteShader(fs);
            return false;
        }
        program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(program);
            program = 0;
            return false;
        }
        locScreen = glGetUniformLocation(program, "uScreen");
        locFlipY = glGetUniformLocation(program, "uFlipY");
        locTex = glGetUniformLocation(program, "uTex");
        locHasTex = glGetUniformLocation(program, "uHasTex");
        locColorOp = glGetUniformLocation(program, "uColorOp");
        locAlphaOp = glGetUniformLocation(program, "uAlphaOp");
        locArgs = glGetUniformLocation(program, "uArgs");
        locAlphaTest = glGetUniformLocation(program, "uAlphaTest");

        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        using Vertex = D3d7State::Vertex;
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                              reinterpret_cast<const void *>(offsetof(Vertex, color)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<const void *>(offsetof(Vertex, u)));
        glBindVertexArray(0);

        glGenTextures(1, &whiteTex);
        glBindTexture(GL_TEXTURE_2D, whiteTex);
        const uint32_t white = 0xffffffffu;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        glGenBuffers(2, texPbo);
        texPboCap = 4u << 20; // 4 MiB per PBO for fast sprite-sheet uploads
        for (GLuint b : texPbo) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, b);
            glBufferData(GL_PIXEL_UNPACK_BUFFER, texPboCap, nullptr, GL_STREAM_DRAW);
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        return true;
    }

    void destroy() {
        for (auto &[h, t] : textures)
            if (t.glTex)
                glDeleteTextures(1, &t.glTex);
        textures.clear();
        glDeleteSamplers(GLsizei(samplers.size()), samplers.data());
        samplers.fill(0);
        for (int i = 0; i < 2; ++i) {
            if (texFence[i]) {
                glDeleteSync(texFence[i]);
                texFence[i] = nullptr;
            }
        }
        if (texPbo[0] || texPbo[1])
            glDeleteBuffers(2, texPbo);
        texPbo[0] = texPbo[1] = 0;
        texPboCap = 0;
        texPboOff = 0;
        if (readFbo)
            glDeleteFramebuffers(1, &readFbo);
        if (readTex)
            glDeleteTextures(1, &readTex);
        readFbo = readTex = 0;
        readW = readH = 0;
        if (whiteTex)
            glDeleteTextures(1, &whiteTex);
        if (vbo)
            glDeleteBuffers(1, &vbo);
        if (vao)
            glDeleteVertexArrays(1, &vao);
        if (program)
            glDeleteProgram(program);
        whiteTex = vbo = vao = program = 0;
    }

    static GLenum blendFactor(uint8_t b) {
        switch (b) {
        case 1: return GL_ZERO;
        case 2: return GL_ONE;
        case 3: return GL_SRC_COLOR;
        case 4: return GL_ONE_MINUS_SRC_COLOR;
        case 5: return GL_SRC_ALPHA;
        case 6: return GL_ONE_MINUS_SRC_ALPHA;
        case 7: return GL_DST_ALPHA;
        case 8: return GL_ONE_MINUS_DST_ALPHA;
        case 9: return GL_DST_COLOR;
        case 10: return GL_ONE_MINUS_DST_COLOR;
        case 11: return GL_SRC_ALPHA_SATURATE;
        default: return GL_ONE;
        }
    }

    GLuint samplerFor(const D3d7State::DrawCmd &cmd) {
        static constexpr GLint wrap[] = {GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE};
        auto index = [](uint8_t mode) { return mode == 1 ? 0 : mode == 2 ? 1 : 2; };
        const int u = index(cmd.addrU), v = index(cmd.addrV);
        const int filters = (cmd.magFilter == 1) * 2 + (cmd.minFilter == 1);
        auto &id = samplers[(u * 3 + v) * 4 + filters];
        if (!id) {
            glGenSamplers(1, &id);
            glSamplerParameteri(id, GL_TEXTURE_WRAP_S, wrap[u]);
            glSamplerParameteri(id, GL_TEXTURE_WRAP_T, wrap[v]);
            glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, cmd.magFilter == 1 ? GL_NEAREST : GL_LINEAR);
            glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, cmd.minFilter == 1 ? GL_NEAREST : GL_LINEAR);
        }
        return id;
    }

    void flushDeadTextures(D3d7State &st) {
        if (st.deadTextures.empty())
            return;
        for (uint32_t h : st.deadTextures) {
            if (auto it = textures.find(h); it != textures.end()) {
                if (it->second.glTex)
                    glDeleteTextures(1, &it->second.glTex);
                textures.erase(it);
            }
        }
        st.deadTextures.clear();
    }

    // Upload a guest surface into a GLES3 texture using double-buffered ping-pong PBOs.
    GLuint ensureTexture(uint32_t handle, const void *src, uint32_t w, uint32_t h,
                         uint32_t pitch, uint8_t fmt, uint64_t ver) {
        auto &e = textures[handle];
        if (e.glTex && e.w == w && e.h == h && e.fmt == fmt && e.uploadedVer == ver)
            return e.glTex;
        const bool allocNew = !e.glTex || e.w != w || e.h != h || e.fmt != fmt;
        if (allocNew) {
            if (!e.glTex)
                glGenTextures(1, &e.glTex);
            e.w = w;
            e.h = h;
            e.fmt = fmt;
        }
        glBindTexture(GL_TEXTURE_2D, e.glTex);
        if (allocNew) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            if (fmt == FmtBGRA8 || fmt == FmtBGRX8 || fmt == FmtBGRA4 || fmt == FmtBGR565 ||
                fmt == FmtBGRA5551) {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
            } else {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_BLUE);
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A,
                            (fmt == FmtBGRX8 || fmt == FmtBGR565 || fmt == FmtRGBA8) ? GL_ONE
                                                                                      : GL_ALPHA);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }

        const size_t bytes = size_t(w) * size_t(h) * 4;
        static const bool noTexPbo = (std::getenv("OCHA_NO_TEXPBO") != nullptr &&
                                      std::getenv("OCHA_NO_TEXPBO")[0] != '\0');
        if (src && bytes > 0) {
            GLuint curPbo = noTexPbo ? 0 : texPbo[texPboIdx];
            bool usedPbo = false;
            if (curPbo) {
                if (bytes > texPboCap) {
                    texPboCap = bytes;
                    texPboOff = 0;
                    for (int i = 0; i < 2; ++i) {
                        if (texFence[i]) {
                            glDeleteSync(texFence[i]);
                            texFence[i] = nullptr;
                        }
                        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, texPbo[i]);
                        glBufferData(GL_PIXEL_UNPACK_BUFFER, texPboCap, nullptr, GL_STREAM_DRAW);
                    }
                    curPbo = texPbo[texPboIdx];
                }
                const size_t aligned = (bytes + 15u) & ~size_t(15u);
                GLbitfield mapFlags = GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT;
                if (texPboOff + aligned > texPboCap) {
                    // Close out current PBO with a fence and flip to the other PBO.
                    if (texFence[texPboIdx])
                        glDeleteSync(texFence[texPboIdx]);
                    texFence[texPboIdx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                    texPboIdx ^= 1;
                    texPboOff = 0;
                    curPbo = texPbo[texPboIdx];
                    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, curPbo);
                    if (texFence[texPboIdx]) {
                        GLenum wait = glClientWaitSync(texFence[texPboIdx], 0, 0);
                        glDeleteSync(texFence[texPboIdx]);
                        texFence[texPboIdx] = nullptr;
                        if (wait != GL_ALREADY_SIGNALED && wait != GL_CONDITION_SATISFIED) {
                            glBufferData(GL_PIXEL_UNPACK_BUFFER, texPboCap, nullptr, GL_STREAM_DRAW);
                            mapFlags = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT;
                        }
                    }
                } else {
                    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, curPbo);
                }
                const size_t off = texPboOff;
                if (void *dst = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, off, bytes, mapFlags)) {
                    fillTextureBuffer(static_cast<uint32_t *>(dst), src, w, h, pitch, fmt);
                    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                                    reinterpret_cast<const void *>(off));
                    texPboOff += aligned;
                    usedPbo = true;
                }
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            }
            if (!usedPbo) {
                std::vector<uint32_t> tmp(size_t(w) * h);
                fillTextureBuffer(tmp.data(), src, w, h, pitch, fmt);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                                tmp.data());
            }
        }
        e.uploadedVer = ver;
        return e.glTex;
    }

    static void fillTextureBuffer(uint32_t *dst, const void *src, uint32_t w, uint32_t h,
                                  uint32_t pitch, uint8_t fmt) {
        const auto *bytes = static_cast<const uint8_t *>(src);
        if (fmt == FmtRGBA8 || fmt == FmtBGRA8 || fmt == FmtBGRX8) {
            if (pitch == w * 4) {
                std::memcpy(dst, bytes, size_t(w) * h * 4);
            } else {
                for (uint32_t y = 0; y < h; ++y)
                    std::memcpy(dst + size_t(y) * w, bytes + size_t(y) * pitch, size_t(w) * 4);
            }
            return;
        }
        for (uint32_t y = 0; y < h; ++y) {
            const auto *row = reinterpret_cast<const uint16_t *>(bytes + size_t(y) * pitch);
            uint32_t *out = dst + size_t(y) * w;
            if (fmt == FmtBGRA4) {
                for (uint32_t x = 0; x < w; ++x) {
                    uint32_t p = row[x];
                    uint32_t b = (p & 0x000fu) * 17u;
                    uint32_t g = ((p >> 4) & 0x000fu) * 17u;
                    uint32_t r = ((p >> 8) & 0x000fu) * 17u;
                    uint32_t a = ((p >> 12) & 0x000fu) * 17u;
                    out[x] = b | (g << 8) | (r << 16) | (a << 24);
                }
            } else if (fmt == FmtBGR565) {
                for (uint32_t x = 0; x < w; ++x) {
                    uint32_t p = row[x];
                    uint32_t b = ((p & 0x1fu) * 255u + 15u) / 31u;
                    uint32_t g = (((p >> 5) & 0x3fu) * 255u + 31u) / 63u;
                    uint32_t r = (((p >> 11) & 0x1fu) * 255u + 15u) / 31u;
                    out[x] = b | (g << 8) | (r << 16) | 0xff000000u;
                }
            } else if (fmt == FmtBGRA5551) {
                for (uint32_t x = 0; x < w; ++x) {
                    uint32_t p = row[x];
                    uint32_t b = ((p & 0x1fu) * 255u + 15u) / 31u;
                    uint32_t g = (((p >> 5) & 0x1fu) * 255u + 15u) / 31u;
                    uint32_t r = (((p >> 10) & 0x1fu) * 255u + 15u) / 31u;
                    uint32_t a = (p & 0x8000u) ? 0xff000000u : 0u;
                    out[x] = b | (g << 8) | (r << 16) | a;
                }
            }
        }
    }

    template <typename LookupTex>
    void execute(D3d7State &st, const std::vector<D3d7State::DrawCmd> &cmds,
                 const std::vector<D3d7State::Vertex> &verts, int dstX, int dstY, int dstW,
                 int dstH, bool flipY, LookupTex &&lookupTex, uint32_t refW = 800,
                 uint32_t refH = 600) {
        if (!init())
            return;
        flushDeadTextures(st);
        if (!verts.empty()) {
            const size_t needed = verts.size() * sizeof(D3d7State::Vertex);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            // Submit the occupied range in one call. No 2 MiB orphan + remap
            // for a frame containing only a few thousand vertices.
            glBufferData(GL_ARRAY_BUFFER, needed, verts.data(), GL_STREAM_DRAW);
        }

        glViewport(dstX, dstY, dstW, dstH);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glEnable(GL_SCISSOR_TEST);
        // Keep the window surface alpha pinned to 1.0 (opaque) across blended and unblended draws.
        if (!flipY)
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glUseProgram(program);
        glBindVertexArray(vao);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(locTex, 0);
        glUniform2f(locScreen, float(refW), float(refH));
        glUniform1f(locFlipY, flipY ? -1.0f : 1.0f);

        GLuint boundGl = 0, boundSampler = 0;
        const D3d7State::DrawCmd *viewport = nullptr, *prev = nullptr;
        bool blendOn = false;
        uint8_t curSrc = 0, curDst = 0;
        for (const auto &cmd : cmds) {
            // Map D3D viewport (top-left origin refW x refH) to GL scissor.
            if (!viewport || viewport->vpX != cmd.vpX || viewport->vpY != cmd.vpY ||
                viewport->vpW != cmd.vpW || viewport->vpH != cmd.vpH) {
                int sx = dstX + cmd.vpX * dstW / int(refW);
                int sw = std::max(1, cmd.vpW * dstW / int(refW));
                int sy = flipY ? (dstY + cmd.vpY * dstH / int(refH))
                               : (dstY + dstH - (cmd.vpY + cmd.vpH) * dstH / int(refH));
                int sh = std::max(1, cmd.vpH * dstH / int(refH));
                glScissor(sx, sy, sw, sh);
                viewport = &cmd;
            }

            if (cmd.type == 0) {
                float b = float(cmd.clearColor & 0xff) / 255.0f;
                float g = float((cmd.clearColor >> 8) & 0xff) / 255.0f;
                float r = float((cmd.clearColor >> 16) & 0xff) / 255.0f;
                float a = float((cmd.clearColor >> 24) & 0xff) / 255.0f;
                glClearColor(r, g, b, a);
                glClear(GL_COLOR_BUFFER_BIT);
                continue;
            }
            if (cmd.alphaBlend) {
                if (!blendOn) {
                    glEnable(GL_BLEND);
                    blendOn = true;
                }
                if (curSrc != cmd.srcBlend || curDst != cmd.dstBlend) {
                    if (flipY) {
                        // Offscreen FBO readback preserves destination alpha for D3DTester.
                        glBlendFunc(blendFactor(cmd.srcBlend), blendFactor(cmd.dstBlend));
                    } else {
                        // Window surface stays opaque (A=255) so SurfaceFlinger never washes out colors.
                        glBlendFuncSeparate(blendFactor(cmd.srcBlend), blendFactor(cmd.dstBlend),
                                            GL_ZERO, GL_ONE);
                    }
                    curSrc = cmd.srcBlend;
                    curDst = cmd.dstBlend;
                }
            } else if (blendOn) {
                glDisable(GL_BLEND);
                blendOn = false;
            }

            GLuint glTex = whiteTex;
            if (cmd.texEnable) {
                if (GLuint t = lookupTex(cmd.tex))
                    glTex = t;
            }
            if (glTex != boundGl) {
                glBindTexture(GL_TEXTURE_2D, glTex);
                boundGl = glTex;
            }
            if (glTex != whiteTex) {
                GLuint sampler = samplerFor(cmd);
                if (sampler != boundSampler) {
                    glBindSampler(0, sampler);
                    boundSampler = sampler;
                }
            }
            if (!prev || prev->texEnable != cmd.texEnable)
                glUniform1i(locHasTex, cmd.texEnable);
            if (!prev || prev->colorOp != cmd.colorOp)
                glUniform1i(locColorOp, cmd.colorOp);
            if (!prev || prev->alphaOp != cmd.alphaOp)
                glUniform1i(locAlphaOp, cmd.alphaOp);
            if (!prev || prev->colorArg1 != cmd.colorArg1 || prev->colorArg2 != cmd.colorArg2 ||
                prev->alphaArg1 != cmd.alphaArg1 || prev->alphaArg2 != cmd.alphaArg2)
                glUniform4i(locArgs, cmd.colorArg1, cmd.colorArg2, cmd.alphaArg1, cmd.alphaArg2);
            if (!prev || prev->alphaTest != cmd.alphaTest || prev->alphaRef != cmd.alphaRef)
                glUniform2f(locAlphaTest, cmd.alphaTest ? 1.0f : 0.0f, float(cmd.alphaRef) / 255.0f);
            prev = &cmd;

            GLenum mode = GL_TRIANGLES;
            switch (cmd.type) {
            case 1: mode = GL_POINTS; break;
            case 2: mode = GL_LINES; break;
            case 3: mode = GL_LINE_STRIP; break;
            case 4: mode = GL_TRIANGLES; break;
            case 5: mode = GL_TRIANGLE_STRIP; break;
            case 6: mode = GL_TRIANGLE_FAN; break;
            default: continue;
            }
            glDrawArrays(mode, GLint(cmd.first), GLsizei(cmd.count));
        }

        if (boundSampler)
            glBindSampler(0, 0);
        if (!flipY)
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }

    template <typename LookupTex>
    bool renderReadback(D3d7State &st, uint32_t *outPixels, uint32_t w, uint32_t h,
                        LookupTex &&lookupTex) {
        if (!init() || w == 0 || h == 0)
            return false;
        if (!readFbo || readW != w || readH != h) {
            if (!readFbo)
                glGenFramebuffers(1, &readFbo);
            if (!readTex)
                glGenTextures(1, &readTex);
            glBindTexture(GL_TEXTURE_2D, readTex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, int(w), int(h), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, readTex, 0);
            readW = w;
            readH = h;
        } else {
            glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        }
        const auto &cmds = st.cmds.empty() ? st.presentCmds : st.cmds;
        const auto &verts = st.cmds.empty() ? st.presentVertices : st.vertices;
        execute(st, cmds, verts, 0, 0, int(w), int(h), true, lookupTex, w, h);
        glReadPixels(0, 0, int(w), int(h), GL_RGBA, GL_UNSIGNED_BYTE, outPixels);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }
};

} // namespace pvzfex
