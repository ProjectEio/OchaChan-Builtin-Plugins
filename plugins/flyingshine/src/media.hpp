#pragma once
#include "dsf.hpp"
#include "runtime/image.hpp"
#include "runtime/sound.hpp"
#include "archive_index.hpp"
#include "package.hpp"

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 8192
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "../../../third_party/stb/stb_image.h"
#include "../../../third_party/pl_mpeg/pl_mpeg.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace flyingshine {
struct Film {
    using Decoder = unique_ptr<plm_t, decltype(&plm_destroy)>;
    Bytes stream;
    Decoder video{nullptr, plm_destroy};
    Program::MovieInfo info;
    Image frame;
    unsigned position = 0;
    bool sound = false;
    bool load(const Entry &data) {
        video.reset();
        stream = data.read(256u << 20);
        // DSF movie names can end in AVI even for an MPEG program stream.
        if (stream.size() < 64 || memcmp(stream.data(), "\0\0\1\xba", 4))
            return false;
        auto src = plm_create_with_memory(stream.data(), stream.size(), false);
        video.reset(src);
        if (!src || plm_get_num_video_streams(src) != 1 || plm_get_num_audio_streams(src) > 1)
            return false;
        sound = plm_get_num_audio_streams(src) == 1;
        plm_set_audio_enabled(src, false);
        if (!plm_has_headers(src))
            return false;
        info = {0, plm_get_framerate(src)};
        auto w = plm_get_width(src), h = plm_get_height(src);
        if (!(info.fps >= 1 && info.fps <= 60) || w < 1 || h < 1 || w > 2048 || h > 2048)
            return false;
        frame.w = u32(w);
        frame.h = u32(h);
        frame.rgba.assign(size_t(w) * h, 0xff000000);
        position = 0;
        return true;
    }
    bool read(unsigned index) {
        if (!video || index >= 60000)
            return false;
        if (index + 1 < position) {
            plm_rewind(video.get());
            position = 0;
        }
        while (position <= index) {
            auto image = plm_decode_video(video.get());
            if (!image || frame.w != image->width || frame.h != image->height)
                return false;
            if (position == index)
                plm_frame_to_rgba(image, reinterpret_cast<u8 *>(frame.rgba.data()), frame.w * 4);
            ++position;
        }
        return true;
    }
    bool soundtrack(Track &out) {
        if (!sound || stream.empty())
            return false;
        Decoder src(plm_create_with_memory(stream.data(), stream.size(), false), plm_destroy);
        if (!src)
            return false;
        plm_set_video_enabled(src.get(), false);
        out.rate = u32(plm_get_samplerate(src.get()));
        if (out.rate < 8000 || out.rate > 48000)
            return false;
        out.channels = 2;
        out.data.clear();
        while (auto block = plm_decode_audio(src.get())) {
            if (block->count != PLM_AUDIO_SAMPLES_PER_FRAME ||
                out.data.size() + 4 * block->count > (128u << 20))
                return false;
            for (unsigned i = 0; i < block->count * 2; ++i) {
                float f = block->interleaved[i];
                if (!isfinite(f))
                    return false;
                unsigned v = uint16_t(int16_t(clamp(f, -1.f, 1.f) * 32767));
                out.data.push_back(u8(v));
                out.data.push_back(u8(v >> 8));
            }
        }
        out.wav = 0;
        out.wavSize = u32(out.data.size());
        return out.wavSize && plm_has_ended(src.get());
    }
    bool measure() {
        if (!video || position)
            return false;
        while (auto image = plm_decode_video(video.get())) {
            if (image->width != frame.w || image->height != frame.h || ++info.frames > 60000)
                return false;
        }
        if (!plm_has_ended(video.get()) || !info.frames)
            return false;
        if (sound) {
            Vorbis lib;
            Track pcm(lib);
            if (!soundtrack(pcm))
                return false;
        }
        plm_rewind(video.get());
        return true;
    }
};
inline bool picture(const Resources &src, const string &name, Image &image) {
    auto bytes = src.read(name);
    if (name.ends_with(".bmp")) {
        if (bytes.size() < 54 || le(bytes.data() + 2) != bytes.size())
            return false;
        return loadBitmap(bytes, image);
    }
    if (name.ends_with(".png")) {
        if (bytes.size() < 33 || memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) ||
            memcmp(bytes.data() + bytes.size() - 8, "IEND\xae\x42\x60\x82", 8))
            return false;
    } else if (name.ends_with(".jpg") || name.ends_with(".jpeg")) {
        if (bytes.size() < 16 || bytes[0] != 255 || bytes[1] != 216 ||
            bytes[bytes.size() - 2] != 255 || bytes.back() != 217)
            return false;
    } else
        return false;
    int width = 0, height = 0, planes = 0;
    if (!stbi_info_from_memory(bytes.data(), int(bytes.size()), &width, &height, &planes) ||
        width <= 0 || height <= 0 || u64(width) * height > (8u << 20))
        return false;
    auto pixels =
        stbi_load_from_memory(bytes.data(), int(bytes.size()), &width, &height, &planes, 4);
    if (!pixels)
        return false;
    image.w = unsigned(width);
    image.h = unsigned(height);
    image.rgba.resize(size_t(width) * height);
    memcpy(image.rgba.data(), pixels, image.rgba.size() * 4);
    stbi_image_free(pixels);
    return true;
}
struct Library : Program {
    static constexpr string_view extensions[] = {".dsf", ".def", ".bmp", ".png", ".jpg",  ".jpeg",
                                                 ".wav", ".ogg", ".avi", ".mpg", ".mpeg", ".pd"};
    size_t total = 0;
    Library() { decodeImage = picture; }
    bool add(string key, const string &path, u64 offset, u64 length) {
        key = lower(key);
        if (key.empty() || !ocha_valid_path(key.c_str()) || key.find_first_of("/\\") != key.npos ||
            key.find("\xef\xbf\xbd") != key.npos)
            return fail("资源名无效");
        if (none_of(begin(extensions), end(extensions) - 1,
                    [&](auto ext) { return key.ends_with(ext); }))
            return true;
        bool film = key.ends_with(".avi") || key.ends_with(".mpeg") || key.ends_with(".mpg");
        if (!length || length > (film ? 256u : 32u) << 20 || offset > UINT32_MAX ||
            files.size() >= 200000)
            return fail("资源为空或超出限制 " + key);
        if (!files.emplace(key, Entry{path, u32(offset), u32(length)}).second)
            return fail("重复资源 " + key);
        return true;
    }
    bool archive(const string &path) {
        using namespace ocha::pack;
        MountedPack index;
        if (!mountArchive<mountFlyingShinePd>(path.c_str(), index))
            return fail("PD 数据包目录损坏");
        if ((total += index.entries.size()) > 262144)
            return fail("PD 条目过多");
        if (index.format != "FlyingShine PackOnly")
            return fail("PackPlus 目录共 " + to_string(index.entries.size()) +
                        " 项，当前仅支持明文 PackOnly");
        for (auto &e : index.entries)
            if (!add(utf8(e.name), path, e.offset, e.size))
                return false;
        return true;
    }
    bool media(Vorbis &codec) {
        set<string> checked;
        u64 bytes = 0;
        for (auto &ins : code) {
            if ((ins.op != Op::Graphic && ins.op != Op::Audio && ins.op != Op::Movie) ||
                ins.name.empty() || !checked.insert(ins.name).second)
                continue;
            locate(ins);
            auto key = ins.name;
            bool ogg = ins.op == Op::Audio && find(key + ".ogg");
            if (ins.op == Op::Audio)
                key += ogg ? ".ogg" : ".wav";
            auto entry = find(key);
            if (!entry || (bytes += entry->size) > (12ull << 30))
                return fail("无法读取资源 " + key);
            if (ins.op == Op::Graphic) {
                Image img;
                if (!picture(*this, key, img))
                    return fail("图像无法解码 " + key);
            } else if (ins.op == Op::Movie) {
                Film film;
                if (!film.load(*entry) || !film.measure())
                    return fail("影片或音轨无法解码 " + key);
                movies.at(key) = film.info;
            } else {
                Track track(codec);
                if ((ogg && !codec.open) || !track.open(*this, ins.name, false) ||
                    !track.refill() || !track.frames ||
                    (!ogg && (track.wavSize % (2 * track.channels) ||
                              le(track.data.data() + 4) + 8ull != track.data.size())))
                    return fail("音频无法解码 " + key);
            }
        }
        return true;
    }
};
} // namespace flyingshine
