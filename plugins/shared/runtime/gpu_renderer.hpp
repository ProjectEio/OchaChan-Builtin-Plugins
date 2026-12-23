#pragma once
#include "common.hpp"
#include <cmath>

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

    void *window = nullptr;
    u32 surfaceW = kLogicalW;
    u32 surfaceH = kLogicalH;
    bool ready = false;
    u32 drawCount = 0;
    u32 frameCount = 0;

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

        return true;
    }

    void destroyPipeline() noexcept {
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
        glViewport(0, 0, static_cast<GLsizei>(surfaceW), static_cast<GLsizei>(surfaceH));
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
        glBindVertexArray(0);
#ifndef OCHA_TEST_PBUFFER
        eglSwapBuffers(display, surface);
#endif
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        ++frameCount;
    }
#else
    u32 nextTex_ = 1;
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
