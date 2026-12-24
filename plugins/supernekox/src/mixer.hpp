#pragma once
#include "audio.hpp"
#include "runtime/sound.hpp"

namespace supernekox {
struct Stream: Track {
    AudioState::File file;
    u32 serial=0;
    float left=1,right=1;
    using Track::Track;
    bool bind(const AudioState::Bus &bus,unsigned channel,unsigned position) {
        file=bus.clip;
        serial=bus.serial;
        loop=bus.loop;
        group=channel==1?0:bus.voice?1:2;
        if(!lib.open || !file)return false;
        ogg=lib.open(file->bytes.data(),int(file->bytes.size()),nullptr,nullptr);
        if(!ogg)return false;
        auto meta=lib.info(ogg);
        channels=meta.channels;
        rate=meta.sample_rate;
        if(channels!=file->channels || rate!=file->rate)return false;
        if(loop)position%=file->duration;
        u32 skip=u32(uint64_t(position)*rate/1000);
        return !skip || skipFrames(skip);
    }
    bool mix(float *out,int n,float gain) {
        if(left==1 && right==1) return Track::mix(out,n,gain);
        while(n>0) {
            float stereo[512]{};
            int block=min(n,256);
            bool live=Track::mix(stereo,block,gain);
            for(int i=0;i<block;i++) {
                out[2*i]+=stereo[2*i]*left;
                out[2*i+1]+=stereo[2*i+1]*right;
            }
            if(!live)return false;
            out+=block*2;
            n-=block;
        }
        return true;
    }
};
struct Mixer: SoundMixer<7,Stream> {
    array<u32,7> started{};
    void reset() {
        lock_guard guard(lock);
        for(auto &t:tracks)t.reset();
        started={};
    }
    bool apply(const AudioState &state,unsigned now,const array<array<int,2>,2> &levels) {
        for(size_t i=0;i<size(tracks);++i) {
            const auto &b=state.buses[i];
            if(!b.active(now)) {
                lock_guard guard(lock);
                tracks[i].reset();
                started[i]=0;
                continue;
            }
            unique_ptr<Stream> fresh;
            if(started[i]!=b.serial) {
                fresh=make_unique<Stream>(lib);
                if(!fresh->bind(b,unsigned(i+1),now-b.started))return false;
            }
            lock_guard guard(lock);
            if(fresh) {
                tracks[i].swap(fresh);
                started[i]=b.serial;
            }
            if(auto &t=tracks[i]) {
                t->level=b.muted?0.f:b.level(now)/1000.f;
                t->left=(1000-max(0,b.pan))/1000.f;
                t->right=(1000+min(0,b.pan))/1000.f;
                for(const auto &v:levels) {
                    t->left*=v[0]/1000.f;
                    t->right*=v[1]/1000.f;
                }
            }
        }
        return true;
    }
};
} // namespace supernekox
