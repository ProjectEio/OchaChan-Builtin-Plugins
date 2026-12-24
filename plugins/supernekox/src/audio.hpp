#pragma once
#include "snx.hpp"

namespace supernekox {
// SNX keeps a numbered bank for decoded resources. A playing channel retains
// its own reference, even if a following 7B replaces that bank entry.
struct SoundFile {
    Bytes bytes;
    bool voice=false;
    u32 frames=0, rate=0, channels=0, duration=0;
    bool parse() {
        size_t at=0;
        u32 serial=0, seq=0;
        bool last=false;
        while(at<bytes.size()) {
            size_t left=bytes.size()-at;
            auto p=bytes.data()+at;
            if(last || left<27 || memcmp(p,"OggS",4) || p[4] || (p[5]&~7) ||
               size_t(27+p[26])>left || le(p+18)!=seq) return false;
            size_t header=27+p[26], payload=0;
            for(int i=0;i<p[26];++i)payload+=p[27+i];
            if(payload>left-header)return false;
            if(!seq) {
                auto id=p+header;
                if(p[5]!=2 || payload!=30 || memcmp(id,"\1vorbis",7) || le(id+7)) return false;
                serial=le(p+14);
                channels=id[11];
                rate=le(id+12);
                if(!channels || channels>2 || rate<8000 || rate>192000) return false;
            } else if((p[5]&2) || le(p+14)!=serial)return false;
            if((last=(p[5]&4)!=0)) {
                frames=le(p+6);
                if(le(p+10) || !frames || frames>3600*rate)return false;
                duration=u32((uint64_t(frames)*1000+rate-1)/rate);
            }
            at+=header+payload;
            ++seq;
        }
        return last;
    }
};
struct AudioState {
    using File=shared_ptr<const SoundFile>;
    struct Bus {
        File clip;
        unsigned started=0, fadeStart=0, fadeMs=0;
        int handle=-1,last=-1,from=1000,target=1000,pan=0;
        u32 serial=0;
        bool loop=false,voice=false,muted=false;
        int level(unsigned now)const {
            unsigned time=now-fadeStart;
            if(time>=fadeMs)return target;
            return from+int(int64_t(target-from)*time/fadeMs);
        }
        bool active(unsigned now)const {
            return clip && (loop || now-started<clip->duration);
        }
        void volume(int to,unsigned now,unsigned time=0) {
            from=level(now);target=clamp(to,0,1000);fadeMs=time;fadeStart=now;
        }
        void stop(){
            clip.reset();
            handle=-1;
            fadeMs=0;
        }
    };
    map<int,File> bank;
    array<Bus,7> buses;
    unsigned serial=0;
    bool load(const Program &game,const Program::Key &key,int handle,bool voice=false) {
        auto it=game.archives.find(key.first);
        if(u32(handle)>65535 || it==game.archives.end())return false;
        auto file=make_shared<SoundFile>();
        if(!readMember(it->second,key.second,file->bytes) || !file->parse())return false;
        size_t total=file->bytes.size();
        for(auto &[slot,track]:bank)
            if(slot!=handle)total+=track->bytes.size();
        if(total>(64u<<20) || (bank.size()>=256 && !bank.contains(handle)))return false;
        file->voice=voice;
        bank[handle]=std::move(file);
        return true;
    }
    bool valid(int ch)const {return ch>=1 && size_t(ch)<=buses.size();}
    bool play(int ch,int handle,int repeat,int mode,int level,int pan,unsigned now) {
        auto it=bank.find(handle);
        if(!valid(ch) || it==bank.end() || u32(repeat)>1 || u32(mode)>1 ||
            pan<-1000 || pan>1000 || u32(level)>1000)return false;
        auto &bus=buses[ch-1];
        bus.clip=it->second;
        bus.last=bus.handle=handle;bus.started=now;
        bus.serial=++serial;bus.loop=repeat!=0;bus.voice=it->second->voice;bus.muted=mode!=0;bus.pan=pan;
        if(!bus.fadeMs || now-bus.fadeStart>=bus.fadeMs)bus.volume(level,now);
        return true;
    }
    void query(unsigned now,array<int,32>&params) {
        size_t i=1;
        params[15]=0;
        for(auto &bus:buses) {
            if(!bus.active(now)) bus.stop();
            params[i++]=bus.clip?1:0;
            if(bus.clip && bus.voice && !bus.muted)params[15]=int(bus.clip->duration-(now-bus.started)%bus.clip->duration);
            params[i++]=bus.clip && bus.loop?1:0;
        }
    }
};
} // namespace supernekox
