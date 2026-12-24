#pragma once
#include "bink_surface.hpp"
#include <chrono>
#include <deque>
#include "runtime/stage.hpp"
#include "runtime/native_output.hpp"

namespace ocha::mages {
using namespace playback;
struct Cinema {
    runtime::Builtin library;
    runtime::Output audio;
    decltype(&ocha_media_open) open = nullptr;
    decltype(&ocha_media_next) next = nullptr;
    decltype(&ocha_media_close) close = nullptr;
    decltype(&ocha_bink_next) bink = nullptr;
    BinkSurface surface;
    OchaBinkPlanes planes{}, visible{};
    bool planar = false, realtime = false;
    using Timer=std::chrono::steady_clock;
    Timer::time_point anchor{};
    // Frame events are capped at 100 ms by the host. Full-screen videos
    // must follow the playback clock even when a device misses a vsync.
    // Layer effects still follow game time so menus freeze the composition.
    double advance(float dt, bool layer, Timer::time_point now) {
        double delta=dt;
        if (realtime && !layer && anchor!=Timer::time_point{})
            delta=std::chrono::duration<double>(now-anchor).count();
        anchor=now;
        return clamp(delta,0.,.5);
    }
    int read() { return planar?bink(stream,&frame,&planes):next(stream,&frame); }
    void paint(Stage &stage, float left=0) {
        if (!texture && planar && visible.data[0])
            texture=surface.upload(stage,visible,width,height);
        if (!texture) return;
        if (planar) surface.paint(stage,left);
        else stage.drawQuad(texture,left,0,1280,720,0xffffffff,false);
    }
    void *stream = nullptr;
    OchaMediaFrame frame{};
    double clock = 0, pictureTime = -1, endTime = 0;
    u32 texture = 0, width = 0, height = 0;
    bool paused = false, finished = false, eof = false, suspended = false;
    string route;
    u32 volume = 100;
    // These reels multiplex ~760 ms of audio before picture zero. Holding
    // the demuxer at the first future sample stalls all video by that amount.
    // Own the PCM until its timestamp and bound the queue independently of
    // the decoder, whose frame pointers expire on next().
    struct Samples {
        double time;
        u32 offset;
        vector<int16_t> data;
        u32 count() const { return u32(data.size()/2); }
        u32 due(double seconds) const {
            return u32(clamp((seconds-time)*48000.+.5,0.,double(count())));
        }
    };
    static constexpr u32 audioLimit=48000*3;
    u32 queued=0;
    double audioRetry=0;
    std::deque<Samples> pending;
    vector<int16_t> scaled;
    bool queuePcm() {
        if (frame.count>audioLimit-queued || !frame.count || !isfinite(frame.time) ||
            frame.time<0 || pending.size()>=256) return false;
        pending.push_back({frame.time,0,vector<int16_t>(frame.samples,frame.samples+2*frame.count)});
        queued+=frame.count;
        endTime=max(endTime,frame.time+double(frame.count)/48000.);
        return true;
    }
    u32 writePcm(const int16_t *data, u32 frames) {
        if (!frames || frames>audioLimit) return 0;
        if (volume<100) {
            scaled.resize(size_t(frames)*2);
            for (size_t i=0; i<scaled.size(); ++i)
                scaled[i]=int16_t(int(data[i])*int(volume)/100);
            data=scaled.data();
        }
#ifdef __ANDROID__
        // Some Android outputs are temporarily unavailable after a route
        // change. Keep the movie clock moving without reopening every packet.
        if (clock<audioRetry) return frames;
        audio.startAudio();
        if (audio.sound) {
            auto n=AAudioStream_write(audio.sound,data,int32_t(frames),0);
            if (n>=0) return min(u32(n),frames);
            audio.stopAudio();
        }
        audioRetry=clock+1.;
#else
        audio.audio(data,frames);
#endif
        return frames;
    }
    void drainPcm() {
        if (paused||suspended) return;
        // Keep a short lead for the hardware buffer. Retry a short write
        // next frame, never shift the next block over the unwritten samples.
        for (auto &block:pending) {
            u32 due=block.due(clock+.060);
            if (block.offset<due) {
                block.offset+=writePcm(block.data.data()+2*block.offset,due-block.offset);
                if (block.offset<due) break;
            }
            if (due<block.count()) break;
        }
        while (!pending.empty() && pending.front().due(clock)==pending.front().count()) {
            queued-=pending.front().count();
            pending.pop_front();
        }
    }
    void suspend(bool value) {
        anchor={};
        suspended=value;
        if (value) resetAudio();
    }
    void resetAudio() {
        audio.stopAudio();
        audioRetry=0;
        for (auto &block:pending) block.offset=block.due(clock);
    }

    bool load(ocha_session host) {
#ifdef _WIN32
        constexpr auto file = "/mages_media.dll";
#else
        constexpr auto file = "/libmages_media.so";
#endif
        string dir = ocha_plugin_dir(host);
        bink=nullptr;
        realtime=true;
        bool loaded=!dir.empty() && library.open(host, (dir + file).c_str()) &&
               library.bind(open, "ocha_media_open") && library.bind(next, "ocha_media_next") &&
               library.bind(close, "ocha_media_close");
        if (loaded) library.bind(bink,"ocha_bink_next");
        return loaded;
    }
    void release(Stage &stage) {
        if (planar) surface.release(stage);
        else if (texture && stage.makeCurrent())
            stage.deleteTexture(texture);
        anchor={};
        texture = 0;
    }
    void stop(Stage &stage) {
        release(stage);
        if (stream)
            close(stream);
        stream = nullptr;
        route.clear();
        audio.stopAudio();
        paused = finished = eof = false;
        clock = endTime = audioRetry = 0;
        pictureTime = -1;
        queued=0;
        pending.clear();
        frame={};
        planes=visible={};
        planar=false;
    }
    void pause(bool value) {
        anchor={};
        paused = value;
        if (value) resetAudio();
    }

    // Render on the game's EGL surface. The audio and video clocks both start
    // at zero for each clip, including consecutive prologue reels.
    bool show(Stage &stage, const string &path, float dt, bool layer = false, bool repeat = false,
              float left = 0, void (*beforeSwap)(void *) = nullptr, void *user = nullptr) {
        if (path.empty() || !open || !next || !close)
            return false;
        if (finished && !paused && route == path) {
            if (!layer)
                return false;
            if (repeat || (!texture && !visible.data[0]))
                stop(stage);
            else {
                paint(stage,left);
                return true;
            }
        }
        if (!stage.ready)
            return true;
        bool first=route!=path;
        if (first) stop(stage);
        if (!layer && !stage.beginFrame())
            return true;
        if (first) {
            stream = open(path.c_str(), "bink");
            planar = stream && bink && surface.prepare(stage);
            if (!stream || read()!=1) {
                if (!layer) stage.endFrame();
                return false;
            }
            route = path;
            audio.attached = true;
            audio.sampleRate = 48000;
            anchor=Timer::now();
        } else if (!paused && !suspended && isfinite(dt))
            clock += advance(dt,layer,Timer::now());
        bool refresh=false;
        for (int i = 0; i < 64 && !paused && !suspended && !eof; ++i) {
            if (frame.samples) {
                if (!queuePcm()) {
                    if (!layer) stage.endFrame();
                    return false;
                }
            } else {
                if (frame.time > clock + .0001)
                    break;
                double interval=pictureTime>=0?clamp(frame.time-pictureTime,1./240,1./8):1./30;
                pictureTime=frame.time;
                endTime=max(endTime,pictureTime+interval);
                if (!(planar?planes.data[0]!=nullptr:frame.rgba!=nullptr) || !frame.width || !frame.height || frame.width > 4096 ||
                    frame.height > 2160) {
                    if (!layer)
                        stage.endFrame();
                    return false;
                }
                if (planar) {
                    // The decoder keeps this image and one future image alive.
                    // Decode all inter-frame dependencies, upload only once.
                    visible=planes;
                    width=frame.width;
                    height=frame.height;
                    refresh=true;
                } else if (!texture || width != frame.width || height != frame.height) {
                    if (texture)
                        stage.deleteTexture(texture);
                    width = frame.width;
                    height = frame.height;
                    texture = stage.uploadTexture(frame.rgba, width, height);
                    if (!texture) {
                        if (!layer)
                            stage.endFrame();
                        return false;
                    }
                } else {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA,
                                    GL_UNSIGNED_BYTE, frame.rgba);
#endif
                }
            }
            auto result=read();
            if (result!=1) {
                if (result<0) {
                    if (!layer) stage.endFrame();
                    return false;
                }
                eof=true;
                break;
            }
        }
        drainPcm();
        if (refresh) {
            texture=surface.upload(stage,visible,width,height);
            if (!texture) {
                if (!layer) stage.endFrame();
                return false;
            }
        }
        finished=eof && clock+.0001>=endTime;
        paint(stage,left);
        if (!layer) {
            if (beforeSwap)
                beforeSwap(user);
            stage.endFrame();
        }
        return true;
    }
};
} // namespace ocha::mages
