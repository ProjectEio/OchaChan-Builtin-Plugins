#include "media_api.h"
#ifdef OCHA_BINK2
#include "bink_api.h"
#endif
#include <algorithm>
#include <cstring>
#include <vector>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#ifndef OCHA_BINK2
#include <libswresample/swresample.h>
#endif
}

namespace {
struct Decoder {
    AVFormatContext *container = nullptr;
    AVCodecContext *video = nullptr, *audio = nullptr, *active = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    SwsContext *colors = nullptr;
#ifdef OCHA_BINK2
    int phase = 0;
    OchaBinkPlanes *planes = nullptr;
    AVFrame *last = nullptr, *previous = nullptr;
#else
    SwrContext *sound = nullptr;
#endif
    std::vector<uint32_t> pixels;
    std::vector<int16_t> samples;
    int videoId = -1, audioId = -1;
    bool draining = false, started = false;
    double nextVideo = 0, nextAudio = 0, duration = 1.0 / 30;
    ~Decoder() {
        sws_freeContext(colors);
#ifdef OCHA_BINK2
        av_frame_free(&last);
        av_frame_free(&previous);
#else
        swr_free(&sound);
#endif
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        avformat_close_input(&container);
    }
    AVCodecContext *track(AVMediaType type, int &id) {
        const AVCodec *codec = nullptr;
        int i = av_find_best_stream(container, type, -1, -1, &codec, 0);
        if (i < 0 || !codec) return nullptr;
        auto *ctx = avcodec_alloc_context3(codec);
        if (!ctx) return nullptr;
        ctx->max_pixels = 16777216;
        ctx->thread_count = 1;
        if (avcodec_parameters_to_context(ctx, container->streams[i]->codecpar) < 0 ||
            avcodec_open2(ctx, codec, nullptr) < 0) {
            avcodec_free_context(&ctx);
            return nullptr;
        }
        id = i;
        return ctx;
    }
    bool open(const char *path, const char *format) {
        const auto *demux = av_find_input_format(format);
        if (!packet || !frame || !demux) return false;
        container = avformat_alloc_context();
        if (!container) return false;
        container->max_streams = 64;
        container->max_analyze_duration = 2 * AV_TIME_BASE;
        if (avformat_open_input(&container, path, demux, nullptr) < 0 ||
            avformat_find_stream_info(container, nullptr) < 0) return false;
        video = track(AVMEDIA_TYPE_VIDEO, videoId);
        audio = track(AVMEDIA_TYPE_AUDIO, audioId);
        if (video) {
            auto fps = av_guess_frame_rate(container, container->streams[videoId], nullptr);
            if (fps.num > 0 && fps.den > 0) duration = double(fps.den) / fps.num;
        }
        bool soundOnly = !strcmp(format, "adx") || !strcmp(format, "hca");
        return soundOnly ? audio != nullptr : video != nullptr;
    }
    double timestamp(int id, double fallback) {
        auto *s = container->streams[id];
        if (frame->best_effort_timestamp == AV_NOPTS_VALUE) return fallback;
        auto start = s->start_time == AV_NOPTS_VALUE ? 0 : s->start_time;
        return std::max(0., (double(frame->best_effort_timestamp) - start) * av_q2d(s->time_base));
    }
    int picture(OchaMediaFrame &out) {
        int w = frame->width, h = frame->height;
        if (w < 1 || h < 1 || w > 8192 || h > 8192 || w * h > 16777216) return -1;
#ifdef OCHA_BINK2
        if (planes) {
            const bool alpha = frame->format == AV_PIX_FMT_YUVA420P;
            if (!alpha && frame->format != AV_PIX_FMT_YUV420P) return -1;
            if (!last) last = av_frame_alloc();
            if (!previous) previous = av_frame_alloc();
            if (!previous || !last) return -1;
            for (int i = 0; i < (alpha ? 4 : 3); ++i) {
                const int columns = i == 1 || i == 2 ? (w + 1) / 2 : w;
                if (!frame->data[i] || frame->linesize[i] < columns) return -1;
                planes->data[i] = frame->data[i];
                planes->stride[i] = frame->linesize[i];
            }
            out.width = w;
            out.height = h;
            out.time = timestamp(videoId, nextVideo);
            nextVideo = out.time + duration;
            std::swap(last, previous);
            std::swap(last, frame);
            return 1;
        }
#endif
        colors = sws_getCachedContext(colors, w, h, AVPixelFormat(frame->format),
            w, h, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!colors) return -1;
#ifdef OCHA_BINK2
        // The PC renderer uses full-range YCbCr for opaque reels (IMV005,
        // prologue02) as well as composited effects (IMV001).
        if (frame->format == AV_PIX_FMT_YUVA420P || frame->format == AV_PIX_FMT_YUV420P) {
            const int *matrix = sws_getCoefficients(SWS_CS_ITU601);
            if (sws_setColorspaceDetails(colors, matrix, 1, matrix, 1, 0, 65536, 65536) < 0)
                return -1;
        }
#endif
        pixels.resize(size_t(w) * h + 16);
        uint8_t *dst[] = {reinterpret_cast<uint8_t *>(pixels.data()), nullptr, nullptr, nullptr};
        int stride[] = {4*w, 0, 0, 0};
        if (sws_scale(colors, frame->data, frame->linesize, 0, h, dst, stride) != h) return -1;
#ifdef OCHA_BINK2
        // The scene renderer uses GL_ONE with premultiplied RGBA. Preserve
        // the underlying CG in transparent areas of the IMV effects.
        if (frame->format == AV_PIX_FMT_YUVA420P) {
            for (int i = 0; i < w * h; ++i) {
                uint32_t c = pixels[i], a = c >> 24;
                if (a != 255)
                    pixels[i] = (a << 24) | (((c >> 16 & 255) * a / 255) << 16) |
                                (((c >> 8 & 255) * a / 255) << 8) | ((c & 255) * a / 255);
            }
        }
#endif
        out.width = w;
        out.height = h;
        out.rgba = pixels.data();
        out.time = timestamp(videoId, nextVideo);
        nextVideo = out.time + duration;
        return 1;
    }
    int pcm(OchaMediaFrame &out) {
#ifdef OCHA_BINK2
        // Librempeg's Bink DCT and RDFT decoders emit planar or packed float.
        const int channels = frame->ch_layout.nb_channels;
        const bool planar = frame->format == AV_SAMPLE_FMT_FLTP;
        if ((!planar && frame->format != AV_SAMPLE_FMT_FLT) || channels < 1 || channels > 2 ||
            frame->sample_rate < 8000 || frame->sample_rate > 192000 ||
            frame->nb_samples <= 0 || frame->nb_samples > 65536) return -1;
        samples.clear();
        for (int i = 0; i < frame->nb_samples; ++i) {
            phase += 48000;
            while (phase >= frame->sample_rate) {
                for (int ch = 0; ch < 2; ++ch) {
                    int c = ch % channels;
                    auto *src = reinterpret_cast<const float *>(frame->data[planar ? c : 0]);
                    float v = src[planar ? i : i * channels + c];
                    samples.push_back(int16_t(std::clamp(v, -1.f, 1.f) * 32767.f));
                }
                phase -= frame->sample_rate;
            }
        }
        int n = int(samples.size() / 2);
#else
        if (!sound) {
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            if (frame->sample_rate < 1000 || frame->sample_rate > 384000 ||
                swr_alloc_set_opts2(&sound, &stereo, AV_SAMPLE_FMT_S16, 48000, &frame->ch_layout,
                    AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0 ||
                swr_init(sound) < 0) return -1;
        }
        int cap = swr_get_out_samples(sound, frame->nb_samples);
        if (cap < 0 || cap > 480000) return -1;
        samples.resize(size_t(cap) * 2);
        uint8_t *dst = reinterpret_cast<uint8_t *>(samples.data());
        int n = swr_convert(sound, &dst, cap, const_cast<const uint8_t **>(frame->extended_data),
                            frame->nb_samples);
#endif
        if (n <= 0) return n;
        out.samples = samples.data();
        out.count = n;
        out.time = timestamp(audioId, nextAudio);
        nextAudio = out.time + n / 48000.;
        return 1;
    }
    int next(OchaMediaFrame &out) {
        started = true;
        out = {};
        for (int packets = 0; packets < 10000; ++packets) {
            if (active) {
                av_frame_unref(frame);
                int result = avcodec_receive_frame(active, frame);
                if (result >= 0) {
                    int ready = active == video ? picture(out) : pcm(out);
                    if (ready) return ready;
                    continue;
                }
                if (result != AVERROR(EAGAIN) && result != AVERROR_EOF) return -1;
                if (draining) {
                    if (active == video && audio) {
                        active = audio;
                        avcodec_send_packet(active, nullptr);
                        continue;
                    }
                    return 0;
                }
                active = nullptr;
            }
            int result = av_read_frame(container, packet);
            if (result == AVERROR_EOF) {
                draining = true;
                active = video ? video : audio;
                avcodec_send_packet(active, nullptr);
                continue;
            }
            if (result < 0) return -1;
            if (packet->stream_index == videoId) active = video;
            if (packet->stream_index == audioId) active = audio;
            if (active) result = avcodec_send_packet(active, packet);
            av_packet_unref(packet);
            if (result < 0) return -1;
        }
        return -1;
    }
};
}

OCHA_MEDIA_EXPORT void *ocha_media_open(const char *path, const char *format) {
    auto *player = new Decoder;
    if (path && format && player->open(path, format)) return player;
    delete player;
    return nullptr;
}
OCHA_MEDIA_EXPORT unsigned ocha_media_select(void *p, unsigned stream) {
    auto *d = static_cast<Decoder *>(p);
    if (!d || d->started) return 0;
    unsigned streams = (d->video ? OCHA_MEDIA_VIDEO : 0) | (d->audio ? OCHA_MEDIA_AUDIO : 0);
    // Never classify a movie containing unsupported audio as a silent file.
    if (!d->audio) {
        for (unsigned i = 0; i < d->container->nb_streams; ++i)
            if (d->container->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) return 0;
    }
    if (stream == OCHA_MEDIA_VIDEO && d->video) {
        d->audioId = -1;
        avcodec_free_context(&d->audio);
    } else if (stream == OCHA_MEDIA_AUDIO && d->audio) {
        d->videoId = -1;
        avcodec_free_context(&d->video);
    } else return 0;
    d->started = true;
    return streams;
}
OCHA_MEDIA_EXPORT int ocha_media_next(void *p, OchaMediaFrame *frame) {
    if (!p || !frame) return -1;
    return static_cast<Decoder *>(p)->next(*frame);
}
#ifdef OCHA_BINK2
OCHA_MEDIA_EXPORT int ocha_bink_next(void *p, OchaMediaFrame *frame, OchaBinkPlanes *planes) {
    if (!p || !frame || !planes) return -1;
    auto *d = static_cast<Decoder *>(p);
    *planes = {};
    d->planes = planes;
    int result = d->next(*frame);
    d->planes = nullptr;
    return result;
}
#endif
OCHA_MEDIA_EXPORT void ocha_media_close(void *p) {
    delete static_cast<Decoder *>(p);
}
