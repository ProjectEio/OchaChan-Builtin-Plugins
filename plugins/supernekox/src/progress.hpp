#pragma once
#include "machine.hpp"
#include "runtime/reader.hpp"

namespace supernekox {
// Input logs vary in length. Serialize only the used entries, with explicit
// widths and byte order, so a long session does not bloat every empty slot.
struct Progress:ReaderSaves<Position> {
    static constexpr size_t maxBytes=10u<<20;
    static constexpr string_view magic="OCHASNB\1";
    bool locked=false;
    static bool validPosition(const Position &p){
        if(p.page>131072 || p.count>p.answers.size() || p.events.size()>Position::maxEvents ||
           (p.origin!=Position::current && p.origin>SlotBank::origins) ||
           ((!p.origin || p.origin==Position::current) && p.originSum) ||
           (!p.page && (p.count || !p.events.empty())))return false;
        u32 prior=0;
        for(auto &e:p.events){
            if(e.wait<=prior || e.window>255 || e.routed>1 || (!e.routed && (e.x || e.y)))
                return false;
            prior=e.wait;
        }
        return true;
    }
    Bytes pack()const{
        if(locked || speed>4 || volume[0]>5 || volume[1]>5 || volume[2]>5)return {};
        Bytes bytes(magic.begin(),magic.end());
        auto word=[&](u32 v){
            bytes.push_back(u8(v));
            bytes.push_back(u8(v>>8));
        };
        auto put=[&](u32 v){word(v);word(v>>16);};
        put(fingerprint);
        for(auto level:volume)bytes.push_back(u8(level));
        bytes.push_back(u8(speed));
        for(auto *p:{&latest,&quick,&slots[0],&slots[1],&slots[2]}){
            if(!validPosition(*p))return {};
            put(p->page);put(p->count);put(u32(p->events.size()));
            put(p->origin);put(p->originSum);
            bytes.insert(bytes.end(),p->answers.begin(),p->answers.begin()+p->count);
            for(auto &e:p->events){
                put(e.wait);
                bytes.push_back(u8(e.window));
                word(e.control);
                bytes.push_back(e.button);
                bytes.push_back(e.routed);
                word(uint16_t(e.x));
                word(uint16_t(e.y));
            }
        }
        put(ocha::runtime::fnv1a(bytes.data(),u32(bytes.size())));
        return bytes;
    }
    bool parse(const Bytes &bytes,u32 expected){
        if(bytes.size()<120 || bytes.size()>maxBytes)return false;
        const auto *p=bytes.data();
        const auto *end=p+bytes.size();
        auto next=[&](){auto v=le(p);p+=4;return v;};
        // The original reader stored five little-endian fixed-size bookmarks.
        // Old layouts are accepted only at their exact sizes.
        size_t old=0;
        if(!memcmp(p,magic.data(),magic.size())){
            end-=4;
            if(le(end)!=ocha::runtime::fnv1a(p,u32(end-p)))return false;
            p+=8;
            if(next()!=expected)return false;
            for(auto &level:volume)level=*p++;
            speed=*p++;
        }else{
            if(next()!=2 || next()!=expected)return false;
            switch(bytes.size()){
            case 1344:old=264;break;
            case 21844:old=4364;break;
            case 21804:old=4356;break;
            default:return false;
            }
        }
        fingerprint=expected;
        for(auto *m:{&latest,&quick,&slots[0],&slots[1],&slots[2]}){
            if(size_t(end-p)<(old?old:20))return false;
            m->page=next();m->count=next();
            if(m->count>m->answers.size())return false;
            u32 n=0;
            if(old){
                copy_n(p,m->count,m->answers.begin());
                p+=m->answers.size();
                if(old==264){
                    if(!validPosition(*m))return false;
                    continue;
                }
                n=next();
                if(n>(old==4364?256u:255u))return false;
            }else{
                n=next();
                m->origin=next();m->originSum=next();
                if(n>Position::maxEvents || size_t(end-p)<m->count+13ull*n)return false;
                copy_n(p,m->count,m->answers.begin());
                p+=m->count;
            }
            m->events.reserve(n);
            for(u32 i=0;i<n;++i){
                Position::Action e;
                e.wait=next();
                if(old){e.window=le16(p);p+=2;}
                else e.window=*p++;
                e.control=le16(p);p+=2;
                e.button=*p++;e.routed=*p++;
                e.x=int16_t(le16(p));p+=2;
                e.y=int16_t(le16(p));p+=2;
                if(old)p+=2;
                m->events.push_back(e);
            }
            if(old){
                p+=((old==4364?256u:255u)-n)*16;
                if(old==4356){m->origin=next();m->originSum=next();}
            }
            if(!validPosition(*m))return false;
        }
        if(old){
            for(auto &level:volume)level=next();
            speed=next();
        }
        return p==end && speed<=4 && volume[0]<=5 && volume[1]<=5 && volume[2]<=5;
    }
    bool unpack(const Bytes &bytes,u32 expected){
        Progress loaded;
        if(!loaded.parse(bytes,expected))return false;
        *this=std::move(loaded);
        return true;
    }
    void read(const char *dir,const char *name,u32 expected){
        using namespace ocha::runtime;
        *this={};
        fingerprint=expected;
        locked=true;
        char path[2048];
        if(!dir || !name || !joinPath(path,sizeof(path),dir,(string(name)+".save").c_str()))return;
        auto f=openBinary(path,"rb");
        if(!f){
            locked=errno!=ENOENT;
            return;
        }
        auto size=seekOffset(f,0,SEEK_END)?tellOffset(f):0;
        fclose(f);
        if(size<120 || size>maxBytes)return;
        Bytes b(static_cast<size_t>(size),u8{});
        if(loadSaveFile(dir,name,b.data(),u32(b.size())))unpack(b,expected);
    }
    bool write(const char *dir,const char *name)const{
        auto data=pack();
        return !data.empty() && data.size()<=maxBytes &&
               ocha::runtime::writeSaveFile(dir,name,data.data(),u32(data.size()));
    }
};
} // namespace supernekox
