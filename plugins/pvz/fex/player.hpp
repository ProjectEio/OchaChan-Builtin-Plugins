#pragma once
#include "keyboard.hpp"
#include "runtime/gpu_renderer.hpp"
#include <memory>

namespace pvzfex {
struct Player {
    // Declare the launcher first so FEX shuts down after both contexts.
    std::unique_ptr<Shim> launcher, app;
    uint64_t nextLauncherTick = 0;
    ocha::runtime::GpuRenderer gpu;
    Keyboard keyboard;
    unsigned texture = 0, visibleFrames = 0;
    unsigned pbo[2]{};
    GLsync pboFence[2]{};
    unsigned pboIndex = 0;
    Word pboY0[2]{}, pboY1[2]{};
    bool pboPrimed = false;
    D3d7Gles d3dGles;
    unsigned sharpProgram = 0, sharpVao = 0, sharpVbo = 0;
    int sharpLocTex = -1, sharpLocInvSize = -1, sharpLocStrength = -1;
    uint64_t nextReport = 10000;
    bool attached = false, paused = false, waiting = false;

    bool initSharpPipeline() {
        if (sharpProgram)
            return true;
        static constexpr const char *kVert = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUv = aUv;
})";
        // Lightweight 5-tap contrast-adaptive sharpening (CAS-style) so 800x600
        // upscales crisply to 1080p/2K on GPU with zero CPU rasterization cost.
        static constexpr const char *kFrag = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uInvSize;
uniform float uStrength;
out vec4 outColor;
void main() {
    vec3 c = texture(uTex, vUv).rgb;
    vec3 n = texture(uTex, vUv + vec2(0.0, -uInvSize.y)).rgb;
    vec3 s = texture(uTex, vUv + vec2(0.0,  uInvSize.y)).rgb;
    vec3 w = texture(uTex, vUv + vec2(-uInvSize.x, 0.0)).rgb;
    vec3 e = texture(uTex, vUv + vec2( uInvSize.x, 0.0)).rgb;
    vec3 mn = min(c, min(min(n, s), min(w, e)));
    vec3 mx = max(c, max(max(n, s), max(w, e)));
    vec3 amp = clamp(min(mn, 1.0 - mx) / max(mx, vec3(1e-4)), 0.0, 1.0);
    vec3 weight = sqrt(amp) * (-uStrength);
    vec3 outRgb = clamp((c + (n + s + w + e) * weight) / (1.0 + 4.0 * weight), 0.0, 1.0);
    outColor = vec4(outRgb, 1.0);
})";
        auto vs = ocha::runtime::GpuRenderer::compileShader(GL_VERTEX_SHADER, kVert);
        auto fs = ocha::runtime::GpuRenderer::compileShader(GL_FRAGMENT_SHADER, kFrag);
        if (!vs || !fs) {
            if (vs) glDeleteShader(vs);
            if (fs) glDeleteShader(fs);
            return false;
        }
        sharpProgram = glCreateProgram();
        glAttachShader(sharpProgram, vs);
        glAttachShader(sharpProgram, fs);
        glLinkProgram(sharpProgram);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint linked = 0;
        glGetProgramiv(sharpProgram, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(sharpProgram);
            sharpProgram = 0;
            return false;
        }
        sharpLocTex = glGetUniformLocation(sharpProgram, "uTex");
        sharpLocInvSize = glGetUniformLocation(sharpProgram, "uInvSize");
        sharpLocStrength = glGetUniformLocation(sharpProgram, "uStrength");
        // Centered 4:3 inside 16:9 logical frame (x: -0.75..+0.75, y: +1..-1).
        static constexpr float kQuad[] = {
            -0.75f,  1.0f, 0.0f, 0.0f,
             0.75f,  1.0f, 1.0f, 0.0f,
            -0.75f, -1.0f, 0.0f, 1.0f,
             0.75f, -1.0f, 1.0f, 1.0f,
        };
        glGenVertexArrays(1, &sharpVao);
        glGenBuffers(1, &sharpVbo);
        glBindVertexArray(sharpVao);
        glBindBuffer(GL_ARRAY_BUFFER, sharpVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                              reinterpret_cast<const void *>(2 * sizeof(float)));
        glBindVertexArray(0);
        return true;
    }

    int onParse(ocha_session h) {
        auto list = ocha_list_files(h, "pvz.fex");
        char path[1025];
        while (ocha_next_path(&list, path, sizeof(path)) > 0) {
            if (!ocha_valid_path(path))
                continue;
            FILE *f = std::fopen((std::string(ocha_data_dir(h)) + "/" + path).c_str(), "rb");
            if (!f)
                continue;
            char head[8];
            bool ok = std::fread(head, 1, 8, f) == 8 && !std::memcmp(head, "OCHA386\1", 8);
            std::fclose(f);
            if (!ok)
                continue;
            ocha_set_entry(h, path, "FEXCore / ARM64", "Ocha x86", path);
            if (sysconf(_SC_PAGESIZE) != 4096)
                return ocha_index_only(h, "实验版仅支持 4 KiB 系统页");
            return OCHA_READY;
        }
        return OCHA_DECLINED;
    }
    void detach() {
        if (gpu.makeCurrent()) {
            if (texture)
                gpu.deleteTexture(texture);
            if (keyboard.texture)
                gpu.deleteTexture(keyboard.texture);
            if (pbo[0] || pbo[1])
                glDeleteBuffers(2, pbo);
            for (int i = 0; i < 2; ++i) {
                if (pboFence[i]) {
                    glDeleteSync(pboFence[i]);
                    pboFence[i] = nullptr;
                }
            }
            d3dGles.destroy();
            if (sharpVbo)
                glDeleteBuffers(1, &sharpVbo);
            if (sharpVao)
                glDeleteVertexArrays(1, &sharpVao);
            if (sharpProgram)
                glDeleteProgram(sharpProgram);
        }
        pbo[0] = pbo[1] = 0;
        pboFence[0] = pboFence[1] = nullptr;
        pboIndex = 0;
        pboPrimed = false;
        sharpProgram = sharpVao = sharpVbo = 0;
        keyboard.texture = 0;
        texture = 0;
        attached = false;
        gpu.destroy();
    }
    bool attach(ocha_session h, void *window) {
        detach();
        if (!window)
            return true;
        attached = gpu.attachWindow(window, ocha_view_width(h), ocha_view_height(h));
        if (app) {
            app->dirtyY0 = 0;
            app->dirtyY1 = app->height;
            app->dirty = true;
        }
        return attached;
    }
    GLuint lookupD3dTexture(Word handle) {
        if (!app)
            return 0;
        if ((handle & 0xf0000000u) == 0xf0000000u) {
            if (auto sit = app->d3d.presentSnaps.find(handle); sit != app->d3d.presentSnaps.end()) {
                const auto &sn = sit->second;
                return d3dGles.ensureTexture(handle, sn.data.data(), sn.w, sn.h, sn.pitch, sn.fmt, 1);
            }
            if (auto sit = app->d3d.texSnaps.find(handle); sit != app->d3d.texSnaps.end()) {
                const auto &sn = sit->second;
                return d3dGles.ensureTexture(handle, sn.data.data(), sn.w, sn.h, sn.pitch, sn.fmt, 1);
            }
            return 0;
        }
        auto it = app->surfaces.find(handle);
        if (it == app->surfaces.end())
            return 0;
        auto &s = it->second;
        const size_t pitch = s.pitch ? s.pitch : size_t(s.w) * s.bpp;
        const void *px = app->address(s.ptr, pitch * s.h);
        return d3dGles.ensureTexture(handle, px, s.w, s.h, Word(pitch), s.fmt, s.version);
    }
    void bindReadback() {
        if (!app)
            return;
        app->d3d.readbackFn = [this](uint32_t *out, uint32_t w, uint32_t h) -> bool {
            if (!attached || !gpu.makeCurrent())
                return false;
            bool ok = d3dGles.renderReadback(app->d3d, out, w, h,
                                             [this](Word hdl) { return lookupD3dTexture(hdl); });
            static const char *trace = std::getenv("OCHA_TRACE_D3D");
            if (trace && *trace) {
                std::fprintf(stderr, "READBACK %ux%u ok=%d p0=0x%08x pmid=0x%08x p99=0x%08x cmds=%zu\n",
                             w, h, ok, out[0], out[(h / 2) * w + (w / 2)], out[h * w - 1],
                             app->d3d.presentCmds.size());
                if (app->d3d.presentCmds.size() <= 4) {
                    for (const auto &c : app->d3d.presentCmds) {
                        std::fprintf(stderr, "  cmd t=%u tex=0x%x n=%u vp=%d,%d,%d,%d clr=0x%08x\n",
                                     c.type, c.tex, c.count, c.vpX, c.vpY, c.vpW, c.vpH, c.clearColor);
                        for (uint32_t i = 0; i < std::min<uint32_t>(4, c.count); ++i) {
                            const auto &v = app->d3d.presentVertices[c.first + i];
                            std::fprintf(stderr, "    v%u: (%.1f, %.1f) uv=(%.2f, %.2f) c=0x%08x\n",
                                         i, v.x, v.y, v.u, v.v, v.color);
                        }
                    }
                }
            }
            glViewport(0, 0, int(gpu.surfaceW), int(gpu.surfaceH));
            return ok;
        };
    }
    void uploadPrimaryPbo(const Word *src) {
        glBindTexture(GL_TEXTURE_2D, texture);
        if (!(pbo[0] && pbo[1])) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, app->width, app->height, GL_RGBA,
                            GL_UNSIGNED_BYTE, src);
            return;
        }
        const Word rowBytes = app->width * 4;
        const Word y0 = app->dirtyY1 > app->dirtyY0 ? app->dirtyY0 : 0;
        const Word y1 = app->dirtyY1 > app->dirtyY0 ? app->dirtyY1 : app->height;
        const size_t off = size_t(y0) * rowBytes;
        const size_t len = size_t(y1 - y0) * rowBytes;
        const unsigned writeIdx = pboIndex;
        const unsigned readIdx = pboIndex ^ 1;

        // Stage Frame N into writeIdx without blocking the CPU.
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo[writeIdx]);
        GLbitfield flags = GL_MAP_WRITE_BIT;
        if (pboFence[writeIdx]) {
            GLenum st = glClientWaitSync(pboFence[writeIdx], 0, 0);
            glDeleteSync(pboFence[writeIdx]);
            pboFence[writeIdx] = nullptr;
            if (st == GL_ALREADY_SIGNALED || st == GL_CONDITION_SATISFIED) {
                flags |= GL_MAP_UNSYNCHRONIZED_BIT;
            } else {
                glBufferData(GL_PIXEL_UNPACK_BUFFER, app->pixelsSize, nullptr, GL_STREAM_DRAW);
                flags |= GL_MAP_INVALIDATE_BUFFER_BIT;
            }
        } else {
            flags |= GL_MAP_UNSYNCHRONIZED_BIT;
        }
        if (void *dst = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, off, len, flags)) {
            std::memcpy(dst, reinterpret_cast<const uint8_t *>(src) + off, len);
            glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
            pboY0[writeIdx] = y0;
            pboY1[writeIdx] = y1;
        } else {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y0, app->width, y1 - y0, GL_RGBA,
                            GL_UNSIGNED_BYTE, reinterpret_cast<const uint8_t *>(src) + off);
            pboIndex ^= 1;
            return;
        }

        // Kick off async GPU DMA transfer from the already-staged PBO.
        const unsigned dmaIdx = pboPrimed ? readIdx : writeIdx;
        const Word dy0 = pboY0[dmaIdx];
        const Word dh = pboY1[dmaIdx] > dy0 ? (pboY1[dmaIdx] - dy0) : app->height;
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo[dmaIdx]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, dy0, app->width, dh, GL_RGBA, GL_UNSIGNED_BYTE,
                        reinterpret_cast<const void *>(size_t(dy0) * rowBytes));
        if (pboFence[dmaIdx])
            glDeleteSync(pboFence[dmaIdx]);
        pboFence[dmaIdx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        pboPrimed = true;
        pboIndex ^= 1;
    }
    void draw() {
        if (!attached || !app->dirty || !gpu.beginFrame())
            return;
        if (app->d3d.frameReady && !app->d3d.presentCmds.empty()) {
            int dstH = int(gpu.surfaceH);
            int dstW = dstH * 4 / 3;
            if (dstW > int(gpu.surfaceW)) {
                dstW = int(gpu.surfaceW);
                dstH = dstW * 3 / 4;
            }
            const int dstX = (int(gpu.surfaceW) - dstW) / 2;
            const int dstY = (int(gpu.surfaceH) - dstH) / 2;
            // beginFrame already cleared the full window, including the bars.
            d3dGles.execute(app->d3d, app->d3d.presentCmds, app->d3d.presentVertices, dstX, dstY,
                            dstW, dstH, false,
                            [this](Word hdl) { return lookupD3dTexture(hdl); });
            // Restore GpuRenderer state for the keyboard overlay.
            glViewport(0, 0, int(gpu.surfaceW), int(gpu.surfaceH));
            glUseProgram(gpu.program);
            glBindVertexArray(gpu.vao);
            glUniform2f(gpu.locView, float(gpu.kLogicalW), float(gpu.kLogicalH));
            glUniform1i(gpu.locTex, 0);
            keyboard.draw(*app, gpu);
            app->dirty = false;
            gpu.endFrame();
            return;
        }
        auto *src = reinterpret_cast<const Word *>(uintptr_t(app->pixels));
        if (!texture) {
            texture = gpu.uploadTexture(src, app->width, app->height);
            if (texture) {
                glBindTexture(GL_TEXTURE_2D, texture);
                // A DirectDraw XRGB primary surface has no meaningful alpha.
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
                glGenBuffers(2, pbo);
                for (unsigned id : pbo) {
                    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, id);
                    glBufferData(GL_PIXEL_UNPACK_BUFFER, app->pixelsSize, nullptr, GL_STREAM_DRAW);
                }
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
                pboPrimed = false;
                pboIndex = 0;
                initSharpPipeline();
            }
        } else {
            uploadPrimaryPbo(src);
        }
        if (texture) {
            if (sharpProgram) {
                glUseProgram(sharpProgram);
                glBindVertexArray(sharpVao);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, texture);
                glUniform1i(sharpLocTex, 0);
                glUniform2f(sharpLocInvSize, 1.0f / float(app->width), 1.0f / float(app->height));
                glUniform1f(sharpLocStrength, 0.16f);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                // Restore GpuRenderer state for the keyboard overlay.
                glUseProgram(gpu.program);
                glBindVertexArray(gpu.vao);
                glUniform2f(gpu.locView, float(gpu.kLogicalW), float(gpu.kLogicalH));
                glUniform1i(gpu.locTex, 0);
            } else {
                gpu.drawQuad(texture, 160, 0, 960, 720, 0xffffffff, false);
            }
            keyboard.draw(*app, gpu);
            app->dirty = false;
            app->dirtyY0 = app->height;
            app->dirtyY1 = 0;
        }
        gpu.endFrame();
    }
    bool d3dLogged = false;
    void logD3dOnce() {
        if (!d3dLogged && app && app->d3d.created) {
            d3dLogged = true;
            log("D3D7 device created");
        }
    }
    void log(const std::string &line) {
        FILE *f = std::fopen((app->save + "/fex.log").c_str(), "a");
        if (f) {
            std::fprintf(f, "%s\n", line.c_str());
            std::fclose(f);
        }
    }
    int onStart(ocha_session h, ocha_event) {
        auto entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!entry || !ocha_valid_path(entry))
            return -1;
        std::string path = std::string(ocha_data_dir(h)) + "/" + entry;
        FILE *f = std::fopen(path.c_str(), "rb");
        if (!f)
            return -1;
        visibleFrames = 0;
        nextReport = 10000;
        app = std::make_unique<Shim>();
        app->data = path.substr(0, path.rfind('/'));
        app->save = ocha_save_dir(h);
        bool ok = app->load(f);
        std::fclose(f);
        log(ok ? "FEX x86 " + path.substr(path.rfind('/') + 1) +
                     " unresolved=" + std::to_string(app->missing.size())
               : "Unsupported image or address unavailable");
        if (!ok || !attach(h, ocha_window(h))) {
            app.reset();
            return -1;
        }
        bindReadback();
        return ocha_request_frames(h, true);
    }
    bool launchChild() {
        auto &job = app->child;
        job.pending = false;
        auto guest = std::make_unique<Shim>();
        guest->moduleName = job.module;
        guest->commandLine = job.command;
        guest->data = app->data;
        guest->save = app->save;
        FILE *f = std::fopen(job.file.c_str(), "rb");
        bool loaded = f && guest->load(f, app.get());
        if (f)
            std::fclose(f);
        if (!loaded) {
            app->failure = "无法载入试玩启动器创建的 x86 子进程";
            return false;
        }
        launcher = std::move(app);
        app = std::move(guest);
        bindReadback();
        visibleFrames = 0;
        nextReport = 10000;
        nextLauncherTick = 0;
        log("CHILD popcapgame1.exe opened");
        return true;
    }
    // Give the launcher time to process messages, waits and termination
    // requests while keeping the child's surface in the foreground.
    bool runLauncher() {
        if (!launcher || launcher->ended || Shim::micros() < nextLauncherTick)
            return true;
        launcher->childVisible = app->windowActive;
        if (!app->park() || !launcher->unpark())
            return false;
        auto start = Shim::micros();
        nextLauncherTick = start + 20000;
        do {
            launcher->resume();
            if (launcher->ended || launcher->error || launcher->child.terminate)
                break;
            if (launcher->operation(launcher->cpu->CurrentFrame->State) == WaitForSingleObject)
                break;
        } while (Shim::micros() - start < 1000);
        if (launcher->error) {
            app->failure = "启动器 " + launcher->failure;
            return false;
        }
        if (launcher->child.terminate) {
            app->ended = true;
            app->exitCode = launcher->child.code;
        }
        return launcher->park() && app->unpark();
    }
    void finishChild() {
        launcher->childVisible = false;
        launcher->child.code = app->exitCode;
        for (auto h : {launcher->child.process, launcher->child.thread})
            if (auto i = launcher->objects.find(h); i != launcher->objects.end())
                i->second.signal = true;
        bool restored = app->park() && launcher->unpark();
        app = std::move(launcher);
        app->error |= !restored;
        app->dirty = restored;
    }
    int onFrame(ocha_session h, ocha_event) {
        if (!app || paused || waiting || app->ended)
            return 0;
        // A cooperative thread may yield to another guest while waiting.
        // Bound the run per host frame and always present a dirty surface first.
        auto start = Shim::micros();
        if (!runLauncher())
            app->error = true;
        while (!app->error && !app->ended) {
            app->resume();
            if (app->child.pending) {
                if (!launchChild())
                    app->error = true;
                break;
            }
            if (app->dirty || app->ended || app->error)
                break;
            // Unlocking the animated pool texture yields in the middle of a
            // draw. Finish through the primary Blt/Flip on this host tick when
            // possible. Keep the shorter quantum for startup and idle waits.
            const bool drawing = app->d3d.frameReady && !app->d3d.cmds.empty();
            if (app->threads.size() <= 1 || Shim::micros() - start >= (drawing ? 24000 : 10000))
                break;
        }
        if (launcher && app->ended && !app->error)
            finishChild();
        if (app->error || app->exitCode) {
            std::string reason =
                app->failure.empty() ? "运行中断，退出码 " + std::to_string(app->exitCode) : app->failure;
            log(reason + " calls=" + std::to_string(app->transfers));
            ocha_notify(h, OCHA_NOTICE_MESSAGE, reason.c_str());
            app->ended = true;
            return ocha_request_frames(h, false);
        }
        if (app->transfers >= nextReport && !visibleFrames) {
            log("STARTUP calls=" + std::to_string(app->transfers) +
                " guest threads=" + std::to_string(app->threads.size()));
            nextReport = app->transfers + 250000;
        }
        if (app->dirty && visibleFrames) {
            ++visibleFrames;
            if (visibleFrames == 60 || visibleFrames == 240)
                log("DRAW frame=" + std::to_string(visibleFrames) +
                    " calls=" + std::to_string(app->transfers) +
                    " d3d=" + std::to_string(app->d3d.drawCalls) +
                    " tris=" + std::to_string(app->d3d.triCount) +
                    " tex=" + std::to_string(d3dGles.textures.size()));
        }
        if (app->dirty && !visibleFrames && app->d3d.frameReady && !app->d3d.presentCmds.empty()) {
            ++visibleFrames;
            log("DRAW D3D7 GLES3 calls=" + std::to_string(app->d3d.drawCalls) +
                " tris=" + std::to_string(app->d3d.triCount));
        }
        if (app->dirty && !visibleFrames) {
            auto px = static_cast<const Word *>(app->address(app->pixels, app->pixelsSize));
            for (Word offset = 0; offset < app->width * app->height; offset += 47)
                if (((px[0] ^ px[offset]) & 0xffffff) != 0) {
                    ++visibleFrames;
                    log("DRAW nonuniform RGB calls=" + std::to_string(app->transfers));
                    break;
                }
        }
        logD3dOnce();
        draw();
        // Stop the frame clock while waiting for a message. The next input
        // or timer event restarts it without polling the translated program.
        if (!launcher && !app->ended && app->operation(app->cpu->CurrentFrame->State) == GetMessageA &&
            app->threads.size() == 1 && app->messages.empty() && !app->quit) {
            waiting = true;
            if (app->interval) {
                auto delay = std::max(1, int32_t(app->due - Shim::now()));
                ocha_notify(h, OCHA_NOTICE_TIMER, std::to_string(delay).c_str());
            }
            return ocha_request_frames(h, false);
        }
        return ocha_request_frames(h, !app->ended);
    }
    int wake(ocha_session h) {
        if (!waiting)
            return 0;
        waiting = false;
        ocha_notify(h, OCHA_NOTICE_TIMER, "");
        return ocha_request_frames(h, !paused && app && !app->ended);
    }
    int onTimer(ocha_session h, ocha_event) { return wake(h); }
    int onSurface(ocha_session h, ocha_event e) {
        if (!attach(h, e->window))
            return -1;
        if (app && !paused && !app->locked)
            logD3dOnce();
        draw();
        return 0;
    }
    int onInput(ocha_session h, ocha_event e) {
        if (!app || paused)
            return 0;
        if (e->device == OCHA_DEV_KEY && e->code)
            keyboard.physical(*app, e->code, e->phase == OCHA_PHASE_DOWN);
        if (e->device == OCHA_DEV_POINTER && e->phase == OCHA_PHASE_MOVE && app->down)
            app->pointer((e->x - 160) * 5 / 6, e->y * 5 / 6, true);
        return wake(h);
    }
    int onDown(ocha_session h, ocha_event e) {
        if (app && !paused && keyboard.tap(*app, e->x, e->y))
            return wake(h);
        if (app && !paused && e->x >= 160 && e->x < 1120)
            app->pointer((e->x - 160) * 5 / 6, e->y * 5 / 6, true);
        return wake(h);
    }
    int onTouch(ocha_session h, ocha_event e) {
        if (keyboard.consumed) {
            keyboard.consumed = false;
            return 0;
        }
        if (app)
            app->pointer((e->x - 160) * 5 / 6, e->y * 5 / 6, false);
        return wake(h);
    }
    int onCancel(ocha_session h, ocha_event) {
        keyboard.consumed = false;
        if (app)
            app->pointer(app->x, app->y, false);
        return wake(h);
    }
    int onPause(ocha_session h, ocha_event e) {
        paused = true;
        wake(h);
        onCancel(h, e);
        return ocha_request_frames(h, false);
    }
    int onResume(ocha_session h, ocha_event) {
        paused = false;
        return ocha_request_frames(h, app && !app->ended);
    }
    int onStop(ocha_session, ocha_event) {
        if (app)
            log("STOP d3d_created=" + std::to_string(app->d3d.created) +
                " frameReady=" + std::to_string(app->d3d.frameReady) +
                " d3d_calls=" + std::to_string(app->d3d.drawCalls) +
                " tris=" + std::to_string(app->d3d.triCount) +
                " present_fences=" + std::to_string(app->d3d.presentFences) +
                " readbacks=" + std::to_string(app->d3d.readbacks) +
                " tex=" + std::to_string(d3dGles.textures.size()));
        waiting = paused = false;
        detach();
        keyboard = {};
        app.reset();
        launcher.reset();
        return 0;
    }
    ~Player() { detach(); }
};
} // namespace pvzfex
