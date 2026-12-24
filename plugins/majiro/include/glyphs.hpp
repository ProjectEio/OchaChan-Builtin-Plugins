#pragma once
#include "fontout.hpp"
#include "../../shared/runtime/native_output.hpp"

namespace ocha::majiro {
struct Glyphs {
    runtime::Builtin api;
    ocha_session env = nullptr;
    Bytes bytes;
    void *face = nullptr;
    void *(*openFace)(const u8 *, unsigned) = nullptr;
    void (*closeFace)(void *) = nullptr;
    int (*render)(void *, const u32 *, unsigned, u32 *, int, int, int, int) = nullptr;

    ~Glyphs() { close(); }
    void close() {
        if (face)
            closeFace(face);
        face = nullptr;
        bytes.clear();
        api.close();
    }
    bool load(const Archive &arc) {
        if (face)
            return true;
        if (!env || !arc.fontSize || arc.fontSize > (64u << 20))
            return false;
#ifdef _WIN32
        constexpr auto library = "/majiro_media.dll";
#else
        constexpr auto library = "/libmajiro_media.so";
#endif
        string dir = ocha_plugin_dir(env);
        if (dir.empty() || !api.open(env, (dir + library).c_str()) ||
            !api.bind(openFace, "ocha_majiro_font_open") ||
            !api.bind(closeFace, "ocha_majiro_font_close") ||
            !api.bind(render, "ocha_majiro_font_draw"))
            return false;
        bytes = Entry{arc.font, 0, arc.fontSize}.read(64u << 20);
        if (bytes.size() != arc.fontSize)
            return false;
        face = openFace(bytes.data(), unsigned(bytes.size()));
        return face != nullptr;
    }
    bool paint(runtime::GpuRenderer &gpu, const Archive &arc, const TextStamp &run, int width,
               float x, float y, float w, float h) {
        if (!load(arc) || width < 1 || width > 16384 || run.height < 1 || run.height > 256)
            return false;
        vector<u32> surface(size_t(width) * run.height);
        if (render(face, run.letters.data(), unsigned(run.letters.size()), surface.data(), width,
                   run.height, run.half, run.bold) != width)
            return false;
        u32 texture = gpu.uploadTexture(surface.data(), width, run.height);
        if (!texture)
            return false;
        auto color = [](u32 c) {
            return 0xff000000u | ((c & 255) << 16) | (c & 0xff00u) | ((c >> 16) & 255u);
        };
        if (run.shadow != -1)
            gpu.drawQuad(texture, x + w / width, y + h / run.height, w, h, color(run.shadow),
                         false);
        gpu.drawQuad(texture, x, y, w, h, color(run.color), false);
        gpu.deleteTexture(texture);
        return true;
    }
};
} // namespace ocha::majiro
