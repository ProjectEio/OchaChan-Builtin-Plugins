#pragma once
#include "runtime/image.hpp"
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/pl_mpeg/pl_mpeg.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif
namespace cherry {
using namespace ocha::playback;
// GsWin stores its MPEG-1 opening as a video elementary stream, starting
// with a sequence header. Read compressed bytes on demand, not as a .PS.
struct Movie {
    Entry source{};
    u32 offset = 0, frames = 0;
    bool failed = false;
    double fps = 0;
    Image image;
    plm_video_t *decoder = nullptr;
    Movie() = default;
    Movie(const Movie &) = delete;
    Movie &operator=(const Movie &) = delete;
    ~Movie() {
        if (decoder)
            plm_video_destroy(decoder);
    }
    static void load(plm_buffer_t *buffer, void *user) {
        auto &m = *static_cast<Movie *>(user);
        u32 count = min(131072u, m.source.size - m.offset);
        if (count && !m.failed) {
            Bytes next(count);
            if (ocha::runtime::readFileAt(m.source.path.c_str(), u64(m.source.offset) + m.offset,
                                          next.data(), count) != int(count) ||
                plm_buffer_write(buffer, next.data(), count) != count) {
                m.failed = true;
            } else {
                m.offset += count;
                return;
            }
        }
        plm_buffer_signal_end(buffer);
    }
    bool open(const Entry &file) {
        if (decoder || file.size < 24 || file.unpack)
            return false;
        u8 h[12];
        if (ocha::runtime::readFileAt(file.path.c_str(), file.offset, h, sizeof h) !=
                int(sizeof h) ||
            memcmp(h, "\0\0\1\xb3", 4))
            return false;
        u32 w = (u32(h[4]) << 4) | (h[5] >> 4), height = ((h[5] & 15) << 8) | h[6];
        if (!w || !height || u64(w) * height > 4096u * 2160 || !(h[7] & 15) || (h[7] & 15) > 8)
            return false;
        source = file;
        auto buffer = plm_buffer_create_with_capacity(262144);
        if (!buffer)
            return false;
        plm_buffer_set_load_callback(buffer, load, this);
        decoder = plm_video_create_with_buffer(buffer, 1);
        if (!decoder) {
            plm_buffer_destroy(buffer);
            return false;
        }
        fps = plm_video_get_framerate(decoder);
        return !failed && fps >= 1 && fps <= 60 && plm_video_get_width(decoder) == int(w) &&
               plm_video_get_height(decoder) == int(height);
    }
    bool next() {
        if (!decoder || failed || frames >= 216000)
            return false;
        auto picture = plm_video_decode(decoder);
        if (!picture || failed)
            return false;
        if (picture->width % 2 || picture->height % 2 ||
            u64(picture->width) * picture->height > 4096u * 2160 ||
            (frames && (picture->width != image.w || picture->height != image.h))) {
            failed = true;
            return false;
        }
        image.w = picture->width;
        image.h = picture->height;
        // The RGB converter preserves the destination alpha channel.
        image.rgba.resize(size_t(image.w) * image.h, 0xff000000u);
        plm_frame_to_rgba(picture, reinterpret_cast<u8 *>(image.rgba.data()), image.w * 4);
        ++frames;
        return true;
    }
    bool finished() const {
        return !failed && decoder && frames && offset == source.size &&
               plm_video_has_ended(decoder);
    }
    bool advance(u64 ms) {
        while (frames <= ms * fps / 1000.)
            if (!next())
                return false;
        return true;
    }
};
} // namespace cherry
