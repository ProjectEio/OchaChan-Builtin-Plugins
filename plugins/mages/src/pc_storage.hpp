#pragma once
#include "runtime/stage.hpp"
#include <ctime>

namespace ocha::mages {
// Store optional metadata separately. Older bookmarks contain variable-length
// choice histories and must keep their original binary layout.
struct PcHistory {
    struct Stamp {
        u32 signature = 0;
        u32 elapsed = 0, date = 0, minute = 0;
        u32 revision = 0, locked = 0;
        u32 minutes() const { return minute & 65535; }
        u32 seconds() const { return (minute >> 16) % 60; }
    };
    u32 fingerprint = 0;
    u32 seconds = 0;
    array<Stamp, 160> cells{};
    array<u8, 512> readTips{};
    static constexpr const char *file = "mages-pc-v1";

    static Stamp now(u32 signature, u32 seconds) {
        auto clock = time(nullptr);
        tm local{};
#ifdef _WIN32
        localtime_s(&local, &clock);
#else
        localtime_r(&clock, &local);
#endif
        u32 date = (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
        u32 minute = local.tm_hour * 60 + local.tm_min;
        // Old v1 stamps contain only minutes since midnight. Their unused
        // high bits decode to zero seconds without changing the save layout.
        return {signature, seconds, date, minute | (u32(local.tm_sec) << 16)};
    }
};

struct PcPicture {
    static constexpr int width = 240, height = 135;
    u32 signature = 0, revision = 0;
    array<u8, width * height * 3> pixels{};
    static string file(int index) { return "mages-frame-" + to_string(index); }

    static bool load(const string &directory, const string &key, Image &result) {
        unsigned index = 0, id = 0, version = 0;
        if (directory.empty() || sscanf(key.c_str(), "snap/%u/%u/%u", &index, &id, &version) != 3 ||
            index >= 160 || !version)
            return false;
        auto frame = make_unique<PcPicture>();
        if (!runtime::loadSaveFile(directory.c_str(), file(index).c_str(), frame.get(), sizeof *frame) ||
            frame->signature != id || frame->revision != version)
            return false;
        result.w = width;
        result.h = height;
        result.rgba.resize(width * height);
        for (size_t i = 0; i < result.rgba.size(); ++i) {
            auto p = &frame->pixels[i * 3];
            result.rgba[i] = 0xff000000u | p[0] | u32(p[1]) << 8 | u32(p[2]) << 16;
        }
        return true;
    }
    bool capture(Stage &stage) {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (!stage.ready || !stage.surfaceW || !stage.surfaceH ||
            u64(stage.surfaceW) * stage.surfaceH > (8u << 20))
            return false;
        // Read the scene before the message window and menu are drawn.
        // A framebuffer blit keeps the readback to the small thumbnail.
        GLint oldDraw = 0, oldRead = 0, oldTexture = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
        GLuint fb = 0, tex = 0;
        glGenFramebuffers(1, &fb);
        glGenTextures(1, &tex);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        bool ok = fb && tex && glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (ok) {
            vector<u8> rgba(width * height * 4);
            glBlitFramebuffer(0, 0, stage.surfaceW, stage.surfaceH, 0, height, width, 0,
                              GL_COLOR_BUFFER_BIT, GL_LINEAR);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
            glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            ok = glGetError() == GL_NO_ERROR;
            for (size_t i = 0; i < width * height; ++i)
                memcpy(&pixels[i * 3], &rgba[i * 4], 3);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, oldRead);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, oldDraw);
        glBindTexture(GL_TEXTURE_2D, oldTexture);
        glDeleteFramebuffers(1, &fb);
        glDeleteTextures(1, &tex);
        return ok;
#else
        (void)stage;
        return false;
#endif
    }
};
} // namespace ocha::mages
