#pragma once
#include "common.hpp"
#include <ocha/ui.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#ifdef __ANDROID__
#include <android/native_window.h>
#endif
#endif

namespace ocha::runtime {

using GpuTextureId = u32;

// Plugin-owned zero-copy GPU renderer.
// - On Android: binds EGL + OpenGL ES 3.0 directly to ANativeWindow* and calls eglSwapBuffers().
// - On desktop headless tests: tracks lifecycle and draw calls with zero GPU dependency.
struct GpuRenderer {
    static constexpr u32 kLogicalW = 1280;
    static constexpr u32 kLogicalH = 720;
    static constexpr int kFillModeControlId = 9001;

    enum class FillMode : int {
        Blur = 0,
        Black = 1,
        Stretch = 2,
    };

    void *window = nullptr;
    u32 surfaceW = kLogicalW;
    u32 surfaceH = kLogicalH;
    FillMode fillMode = FillMode::Blur;
    bool ready = false;
    u32 drawCount = 0;
    u32 frameCount = 0;

    static OchaControl defaultFillModeControl(FillMode mode = FillMode::Blur) noexcept {
        static constexpr const char *const kFillOptions[] = {"模糊填充", "居中黑边", "拉伸铺满"};
        return ocha_select(kFillModeControlId, "画面填充", static_cast<int>(mode), kFillOptions);
    }

    OchaControl fillModeControl() const noexcept {
        return defaultFillModeControl(fillMode);
    }

    bool handleFillConfig(int action, int value) noexcept {
        if (action != kFillModeControlId || value < 0 || value > 2)
            return false;
        fillMode = static_cast<FillMode>(value);
        return true;
    }

    static bool aspectDiffers(u32 w, u32 h) noexcept {
        if (!w || !h)
            return false;
        const int64_t diff = int64_t(w) * 9 - int64_t(h) * 16;
        const int64_t tol = int64_t(std::max(w, h)) / 50;
        return diff > tol || diff < -tol;
    }

    static void stageViewport(u32 w, u32 h, u32 &x, u32 &y, u32 &vw, u32 &vh) noexcept {
        if (!w || !h) {
            x = y = 0;
            vw = kLogicalW;
            vh = kLogicalH;
            return;
        }
        if (u64(w) * 9 > u64(h) * 16) {
            vh = h;
            vw = std::max(1u, std::min(w, u32((u64(h) * 16 + 4) / 9)));
            x = (w - vw) / 2;
            y = 0;
        } else {
            vw = w;
            vh = std::max(1u, std::min(h, u32((u64(w) * 9 + 8) / 16)));
            x = 0;
            y = (h - vh) / 2;
        }
    }

#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint whiteTex = 0;
    GLint locRect = -1;
    GLint locView = -1;
    GLint locTint = -1;
    GLint locFlip = -1;
    GLint locTransform = -1;
    GLint locAdjust = -1;
    GLint locCell = -1;
    GLint locTex = -1;
    GLuint presentProgram = 0;
    GLint locPresentUvRect = -1;
    GLint locPresentDir = -1;
    GLint locPresentDim = -1;
    GLint locPresentTex = -1;
    GLuint sceneFbo = 0;
    GLuint sceneTex = 0;
    u32 fboW = 0;
    u32 fboH = 0;
    GLuint blurFbo[2] = {0, 0};
    GLuint blurTex[2] = {0, 0};
    static constexpr u32 kBlurW = 240;
    static constexpr u32 kBlurH = 135;
    bool usingFbo = false;

    u32 renderWidth() const noexcept { return usingFbo && fboW ? fboW : surfaceW; }
    u32 renderHeight() const noexcept { return usingFbo && fboH ? fboH : surfaceH; }

    static GLuint compileShader(GLenum type, const char *src) noexcept {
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

    bool initPipeline() noexcept {
        static constexpr const char *kVert = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
uniform vec4 uRect; // x, y, w, h in logical 1280x720
uniform vec2 uView; // logical width, height
uniform float uFlipX;
uniform vec3 uTransform;
out vec2 vUv;
void main() {
    vec2 d = (aPos - 0.5) * uRect.zw;
    vec2 p = uRect.xy + 0.5 * uRect.zw +
             mat2(uTransform.x, uTransform.y, -uTransform.y, uTransform.x) * d;
    vec2 ndc = vec2((p.x / uView.x) * 2.0 - 1.0, 1.0 - (p.y / uView.y) * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUv = vec2(uFlipX > 0.5 ? (1.0 - aUv.x) : aUv.x, uTransform.z > 0.5 ? 1.0-aUv.y : aUv.y);
})";
        static constexpr const char *kFrag = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec4 uTint; // straight ARGB unpacked to RGBA 0..1
uniform vec3 uAdjust; // brightness, contrast, saturation
uniform highp vec2 uCell; // selected horizontal frame, frame count
out vec4 outColor;
void main() {
    highp vec2 uv = vUv;
    if (uCell.y > 1.0) {
        highp float edge = 0.5 * uCell.y / float(textureSize(uTex, 0).x);
        uv.x = (uCell.x + clamp(uv.x, edge, 1.0 - edge)) / uCell.y;
    }
    vec4 c = texture(uTex, uv);
    if (any(notEqual(uAdjust, vec3(1.0)))) {
        float gray = dot(c.rgb, vec3(0.2126, 0.7152, 0.0722));
        vec3 color = mix(vec3(gray), c.rgb, uAdjust.z);
        color = (color - c.a * 0.5) * uAdjust.y + c.a * 0.5;
        c.rgb = clamp(color * uAdjust.x, vec3(0.0), vec3(c.a));
    }
    // Input texture is premultiplied RGBA; apply tint while preserving premultiplied invariant.
    c.rgb *= uTint.rgb * uTint.a;
    c.a *= uTint.a;
    outColor = c;
})";
        GLuint vs = compileShader(GL_VERTEX_SHADER, kVert);
        GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFrag);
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
        locRect = glGetUniformLocation(program, "uRect");
        locView = glGetUniformLocation(program, "uView");
        locTint = glGetUniformLocation(program, "uTint");
        locFlip = glGetUniformLocation(program, "uFlipX");
        locTransform = glGetUniformLocation(program, "uTransform");
        locAdjust = glGetUniformLocation(program, "uAdjust");
        locCell = glGetUniformLocation(program, "uCell");
        locTex = glGetUniformLocation(program, "uTex");

        static constexpr float kQuad[] = {
            0.0f, 0.0f, 0.0f, 0.0f,
            1.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 1.0f,
            1.0f, 1.0f, 1.0f, 1.0f,
        };
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                              reinterpret_cast<const void *>(2 * sizeof(float)));
        glBindVertexArray(0);

        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);

        initPresentPipeline();
        return true;
    }

    void initPresentPipeline() noexcept {
        static constexpr const char *kPresentVert = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
uniform vec4 uUvRect;
out vec2 vUv;
void main() {
    gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0);
    vUv = uUvRect.xy + aUv * uUvRect.zw;
})";
        static constexpr const char *kPresentFrag = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uDir;
uniform float uDim;
out vec4 outColor;
void main() {
    vec4 c;
    if (uDir.x == 0.0 && uDir.y == 0.0) {
        c = texture(uTex, vUv);
    } else {
        c = texture(uTex, vUv) * 0.22702703;
        c += (texture(uTex, vUv + uDir * 1.38461538) + texture(uTex, vUv - uDir * 1.38461538)) * 0.31621622;
        c += (texture(uTex, vUv + uDir * 3.23076923) + texture(uTex, vUv - uDir * 3.23076923)) * 0.07027027;
    }
    outColor = vec4(c.rgb * uDim, 1.0);
})";
        GLuint vs = compileShader(GL_VERTEX_SHADER, kPresentVert);
        GLuint fs = compileShader(GL_FRAGMENT_SHADER, kPresentFrag);
        if (!vs || !fs) {
            if (vs)
                glDeleteShader(vs);
            if (fs)
                glDeleteShader(fs);
            return;
        }
        presentProgram = glCreateProgram();
        glAttachShader(presentProgram, vs);
        glAttachShader(presentProgram, fs);
        glLinkProgram(presentProgram);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint linked = 0;
        glGetProgramiv(presentProgram, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(presentProgram);
            presentProgram = 0;
            return;
        }
        locPresentUvRect = glGetUniformLocation(presentProgram, "uUvRect");
        locPresentDir = glGetUniformLocation(presentProgram, "uDir");
        locPresentDim = glGetUniformLocation(presentProgram, "uDim");
        locPresentTex = glGetUniformLocation(presentProgram, "uTex");
    }

    static bool createRenderTarget(GLuint &fbo, GLuint &tex, u32 w, u32 h) noexcept {
        glGenTextures(1, &tex);
        glGenFramebuffers(1, &fbo);
        if (!tex || !fbo) {
            if (fbo) glDeleteFramebuffers(1, &fbo);
            if (tex) glDeleteTextures(1, &tex);
            fbo = tex = 0;
            return false;
        }
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h),
                     0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (!ok) {
            glDeleteFramebuffers(1, &fbo);
            glDeleteTextures(1, &tex);
            fbo = tex = 0;
            return false;
        }
        return true;
    }

    void destroyFbos() noexcept {
        if (sceneFbo) {
            glDeleteFramebuffers(1, &sceneFbo);
            sceneFbo = 0;
        }
        if (sceneTex) {
            glDeleteTextures(1, &sceneTex);
            sceneTex = 0;
        }
        fboW = fboH = 0;
        for (int i = 0; i < 2; ++i) {
            if (blurFbo[i]) {
                glDeleteFramebuffers(1, &blurFbo[i]);
                blurFbo[i] = 0;
            }
            if (blurTex[i]) {
                glDeleteTextures(1, &blurTex[i]);
                blurTex[i] = 0;
            }
        }
        usingFbo = false;
    }

    bool ensureFbos(u32 targetW, u32 targetH, bool needBlur) noexcept {
        if (!presentProgram)
            return false;
        targetW = std::clamp(targetW, 1u, 2560u);
        targetH = std::clamp(targetH, 1u, 1440u);
        if (!sceneFbo || fboW != targetW || fboH != targetH) {
            if (sceneFbo) {
                glDeleteFramebuffers(1, &sceneFbo);
                sceneFbo = 0;
            }
            if (sceneTex) {
                glDeleteTextures(1, &sceneTex);
                sceneTex = 0;
            }
            fboW = fboH = 0;
            if (!createRenderTarget(sceneFbo, sceneTex, targetW, targetH))
                return false;
            fboW = targetW;
            fboH = targetH;
        }
        if (needBlur) {
            for (int i = 0; i < 2; ++i) {
                if (!blurFbo[i] && !createRenderTarget(blurFbo[i], blurTex[i], kBlurW, kBlurH))
                    break;
            }
        }
        return true;
    }

    void presentQuad(GLuint tex, float ux, float uy, float uw, float uh,
                     float dx, float dy, float dim) noexcept {
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform4f(locPresentUvRect, ux, uy, uw, uh);
        glUniform2f(locPresentDir, dx, dy);
        glUniform1f(locPresentDim, dim);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    void destroyPipeline() noexcept {
        destroyFbos();
        if (presentProgram) {
            glDeleteProgram(presentProgram);
            presentProgram = 0;
        }
        if (whiteTex) {
            glDeleteTextures(1, &whiteTex);
            whiteTex = 0;
        }
        if (vbo) {
            glDeleteBuffers(1, &vbo);
            vbo = 0;
        }
        if (vao) {
            glDeleteVertexArrays(1, &vao);
            vao = 0;
        }
        if (program) {
            glDeleteProgram(program);
            program = 0;
        }
    }

    bool attachWindow(void *nativeWin, u32 w, u32 h) noexcept {
        if (!nativeWin) {
            destroy();
            return true;
        }
        surfaceW = w > 0 ? w : kLogicalW;
        surfaceH = h > 0 ? h : kLogicalH;

        if (window == nativeWin && ready) {
            eglMakeCurrent(display, surface, surface, context);
            glViewport(0, 0, static_cast<GLsizei>(surfaceW), static_cast<GLsizei>(surfaceH));
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            return true;
        }

        destroy();
        window = nativeWin;
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY)
            return false;
        EGLint maj = 0, min = 0;
        if (!eglInitialize(display, &maj, &min)) {
            destroy();
            return false;
        }
        static constexpr EGLint kAttribs[] = {
#ifdef OCHA_TEST_PBUFFER
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
#else
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
#endif
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE,
        };
        EGLint numConfigs = 0;
        if (!eglChooseConfig(display, kAttribs, &config, 1, &numConfigs) || numConfigs < 1) {
            destroy();
            return false;
        }
        static constexpr EGLint kCtxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, kCtxAttribs);
        if (context == EGL_NO_CONTEXT) {
            destroy();
            return false;
        }
#ifdef OCHA_TEST_PBUFFER
        const EGLint size[] = {EGL_WIDTH, EGLint(surfaceW), EGL_HEIGHT, EGLint(surfaceH), EGL_NONE};
        surface = eglCreatePbufferSurface(display, config, size);
#else
        surface = eglCreateWindowSurface(display, config,
                                         static_cast<ANativeWindow *>(nativeWin), nullptr);
#endif
        if (surface == EGL_NO_SURFACE) {
            destroy();
            return false;
        }
        if (!eglMakeCurrent(display, surface, surface, context)) {
            destroy();
            return false;
        }
        eglSwapInterval(display, 1);
        if (!initPipeline()) {
            destroy();
            return false;
        }
        ready = true;
        // uploadTexture requires a ready context, including for solid UI rectangles.
        static constexpr u32 kWhitePixel = 0xffffffffu;
        whiteTex = uploadTexture(&kWhitePixel, 1, 1);
        if (!whiteTex) {
            destroy();
            return false;
        }
        // Release EGLContext from the attaching thread so Isolate.run worker threads
        // can bind it on OCHA_FRAME without EGL_BAD_ACCESS (0x3002).
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        return true;
    }

    bool makeCurrent() noexcept {
        if (!ready || display == EGL_NO_DISPLAY || surface == EGL_NO_SURFACE ||
            context == EGL_NO_CONTEXT)
            return false;
        return eglMakeCurrent(display, surface, surface, context) == EGL_TRUE;
    }

    void releaseCurrent() noexcept {
        if (display != EGL_NO_DISPLAY)
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }

    void destroy() noexcept {
        if (display != EGL_NO_DISPLAY) {
            if (context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE) {
                eglMakeCurrent(display, surface, surface, context);
                destroyPipeline();
            }
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (surface != EGL_NO_SURFACE)
                eglDestroySurface(display, surface);
            if (context != EGL_NO_CONTEXT)
                eglDestroyContext(display, context);
            eglTerminate(display);
        }
        display = EGL_NO_DISPLAY;
        config = nullptr;
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
        window = nullptr;
        ready = false;
    }

    GpuTextureId uploadTexture(const u32 *rgbaPixels, u32 w, u32 h) noexcept {
        if (!ready || !rgbaPixels || !w || !h)
            return 0;
        GLuint tex = 0;
        glGenTextures(1, &tex);
        if (!tex)
            return 0;
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h),
                     0, GL_RGBA, GL_UNSIGNED_BYTE, rgbaPixels);
        glBindTexture(GL_TEXTURE_2D, 0);
        return static_cast<GpuTextureId>(tex);
    }

    void deleteTexture(GpuTextureId id) noexcept {
        if (id && ready) {
            GLuint tex = static_cast<GLuint>(id);
            glDeleteTextures(1, &tex);
        }
    }

    bool beginFrame() noexcept {
#ifdef OCHA_TEST_PBUFFER
        if (!ready && !attachWindow(this, kLogicalW, kLogicalH))
            return false;
#endif
        if (!ready)
            return false;
        if (!eglMakeCurrent(display, surface, surface, context))
            return false;
        usingFbo = false;
        if (fillMode != FillMode::Stretch && aspectDiffers(surfaceW, surfaceH)) {
            u32 vx = 0, vy = 0, vw = surfaceW, vh = surfaceH;
            stageViewport(surfaceW, surfaceH, vx, vy, vw, vh);
            usingFbo = ensureFbos(vw, vh, fillMode == FillMode::Blur);
        }
        if (usingFbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
            glViewport(0, 0, static_cast<GLsizei>(fboW), static_cast<GLsizei>(fboH));
        } else {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, static_cast<GLsizei>(surfaceW), static_cast<GLsizei>(surfaceH));
        }
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        glBindVertexArray(vao);
        glUniform2f(locView, static_cast<float>(kLogicalW), static_cast<float>(kLogicalH));
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(locTex, 0);
        drawCount = 0;
        return true;
    }

    void drawQuad(GpuTextureId tex, float x, float y, float w, float h, u32 tint,
                  bool flipX, float radians = 0, bool flipY = false, float brightness = 1,
                  float contrast = 1, float saturation = 1, unsigned cell = 0,
                  unsigned cells = 1) noexcept {
        if (!ready || !tex || w <= 0.0f || h <= 0.0f)
            return;
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex));
        glUniform4f(locRect, x, y, w, h);
        const float a = static_cast<float>((tint >> 24) & 255u) / 255.0f;
        const float r = static_cast<float>((tint >> 16) & 255u) / 255.0f;
        const float g = static_cast<float>((tint >> 8) & 255u) / 255.0f;
        const float b = static_cast<float>(tint & 255u) / 255.0f;
        glUniform4f(locTint, r, g, b, a);
        glUniform1f(locFlip, flipX ? 1.0f : 0.0f);
        glUniform3f(locTransform, std::cos(radians), std::sin(radians), flipY ? 1.f : 0.f);
        glUniform3f(locAdjust, brightness, contrast, saturation);
        glUniform2f(locCell, float(cell), float(cells));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        ++drawCount;
    }

    void drawColorRect(float x, float y, float w, float h, u32 argb) noexcept {
        if (!ready || !whiteTex || w <= 0.0f || h <= 0.0f || (argb >> 24) == 0)
            return;
        drawQuad(static_cast<GpuTextureId>(whiteTex), x, y, w, h, argb, false);
    }

    void endFrame() noexcept {
        if (!ready)
            return;
        if (usingFbo) {
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_BLEND);
            glUseProgram(presentProgram);
            glBindVertexArray(vao);
            glActiveTexture(GL_TEXTURE0);
            glUniform1i(locPresentTex, 0);

            if (fillMode == FillMode::Blur && blurFbo[0] && blurFbo[1]) {
                glViewport(0, 0, static_cast<GLsizei>(kBlurW), static_cast<GLsizei>(kBlurH));
                glBindFramebuffer(GL_FRAMEBUFFER, blurFbo[0]);
                presentQuad(sceneTex, 0.0f, 0.0f, 1.0f, 1.0f, 2.0f / float(kBlurW), 0.0f, 1.0f);
                glBindFramebuffer(GL_FRAMEBUFFER, blurFbo[1]);
                presentQuad(blurTex[0], 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 2.0f / float(kBlurH), 1.0f);
                glBindFramebuffer(GL_FRAMEBUFFER, blurFbo[0]);
                presentQuad(blurTex[1], 0.0f, 0.0f, 1.0f, 1.0f, 3.0f / float(kBlurW), 0.0f, 1.0f);
                glBindFramebuffer(GL_FRAMEBUFFER, blurFbo[1]);
                presentQuad(blurTex[0], 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 3.0f / float(kBlurH), 1.0f);

                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glViewport(0, 0, static_cast<GLsizei>(surfaceW), static_cast<GLsizei>(surfaceH));
                const float surfAspect = float(surfaceW) / float(std::max(1u, surfaceH));
                const float stageAspect = float(kLogicalW) / float(kLogicalH);
                float uSpan = 1.0f;
                float vSpan = 1.0f;
                if (surfAspect > stageAspect) {
                    vSpan = stageAspect / surfAspect;
                } else {
                    uSpan = surfAspect / stageAspect;
                }
                // Slight cover zoom (1.06x) avoids edge clamping artifacts along screen edges.
                uSpan /= 1.06f;
                vSpan /= 1.06f;
                presentQuad(blurTex[1], (1.0f - uSpan) * 0.5f, (1.0f - vSpan) * 0.5f, uSpan, vSpan,
                            0.0f, 0.0f, 0.72f);
            } else {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glViewport(0, 0, static_cast<GLsizei>(surfaceW), static_cast<GLsizei>(surfaceH));
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
            }

            u32 vx = 0, vy = 0, vw = surfaceW, vh = surfaceH;
            stageViewport(surfaceW, surfaceH, vx, vy, vw, vh);
            glViewport(static_cast<GLint>(vx), static_cast<GLint>(vy),
                       static_cast<GLsizei>(vw), static_cast<GLsizei>(vh));
            presentQuad(sceneTex, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f);

            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            usingFbo = false;
        }
        glBindVertexArray(0);
#ifndef OCHA_TEST_PBUFFER
        eglSwapBuffers(display, surface);
#endif
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        ++frameCount;
    }
#else
    u32 nextTex_ = 1;
    u32 renderWidth() const noexcept { return surfaceW; }
    u32 renderHeight() const noexcept { return surfaceH; }
    bool attachWindow(void *nativeWin, u32 w, u32 h) noexcept {
        window = nativeWin;
        surfaceW = w > 0 ? w : kLogicalW;
        surfaceH = h > 0 ? h : kLogicalH;
        ready = true;
        return true;
    }
    bool makeCurrent() noexcept { return ready; }
    void releaseCurrent() noexcept {}
    void destroy() noexcept {
        window = nullptr;
        ready = false;
    }
    GpuTextureId uploadTexture(const u32 *, u32, u32) noexcept { return nextTex_++; }
    void deleteTexture(GpuTextureId) noexcept {}
    bool beginFrame() noexcept {
        drawCount = 0;
        return true;
    }
    void drawQuad(GpuTextureId, float, float, float, float, u32, bool,
                  float = 0, bool = false, float = 1, float = 1, float = 1,
                  unsigned = 0, unsigned = 1) noexcept { ++drawCount; }
    void drawColorRect(float, float, float, float, u32 argb) noexcept {
        if ((argb >> 24) != 0)
            ++drawCount;
    }
    void endFrame() noexcept { ++frameCount; }
#endif
};

} // namespace ocha::runtime
