#pragma once
#include "gpc.hpp"
#include "runtime/io.hpp"
#include <cerrno>
#include <ctime>

namespace supernekox {
// SNX uses logical file names for the system buffer and the save slots.
// All data lives in one private, versioned Ocha save. No script-supplied
// string is ever used as a host path. A VM copy shares immutable payloads.
struct SlotBank {
    using Stamp=array<int,6>;
    struct File {
        Stamp written;
        shared_ptr<const Bytes> bytes;
    };
    static constexpr unsigned limit=16u<<20, maxFile=4u<<20, maxNames=128;
    static constexpr char id[]="supernekox-slots";
    static constexpr unsigned header=24;
    map<string,File> files;
    bool dirty=false;
    size_t used=0;
    size_t size()const{return files.size();}
    static bool now(tm &cal) {
        auto t=time(nullptr);
#ifdef _WIN32
        return localtime_s(&cal,&t)==0;
#else
        return localtime_r(&t,&cal)!=nullptr;
#endif
    }
    static bool valid(const Stamp &t) {
        auto [year,month,day,hour,minute,second]=t;
        if(year<1 || year>9999 || month<1 || month>12 || day<1 || hour<0 ||
           hour>=24 || minute<0 || minute>=60 || second<0 || second>60)return false;
        static constexpr int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
        bool leap=year%4==0 && (year%100!=0 || year%400==0);
        return day<=days[month-1]+int(month==2 && leap);
    }
    bool put(const string &name,const u8 *source,size_t count,const Stamp &stamp) {
        if(!count || count>maxFile || name.empty() || name.size()>1024 ||
           name.find('\0')!=string::npos || !ocha_valid_path(name.c_str()) ||
           lower(name)!=name || !valid(stamp) || !source)return false;
        auto it=files.find(name);
        size_t bytes=used;
        if(it!=files.end())bytes-=it->second.bytes->size();
        else {
            if(files.size()>=maxNames)return false;
            bytes+=name.size()+32;
        }
        if(bytes+count>limit-header)return false;
        files.insert_or_assign(name,File{stamp,make_shared<const Bytes>(source,source+count)});
        used=bytes+count;
        return true;
    }
    bool store(const string &name,const Bytes &data,size_t length) {
        tm cal{};
        if(!now(cal) || length>data.size())return false;
        Stamp stamp{cal.tm_year+1900,cal.tm_mon+1,cal.tm_mday,cal.tm_hour,cal.tm_min,cal.tm_sec};
        if(!put(name,data.data(),length,stamp))return false;
        dirty=true;
        return true;
    }
    Bytes pack(u32 fingerprint)const {
        Bytes data{'O','C','H','A','S','N','X',1};
        data.reserve(used+header);
        auto put32=[&](u32 v){ for(unsigned i=0;i<32;i+=8)data.push_back(u8(v>>i)); };
        put32(fingerprint);
        put32(u32(used+header));
        put32(u32(files.size()));
        put32(0);
        for(auto &[name,f]:files){
            put32(u32(name.size()));
            put32(u32(f.bytes->size()));
            for(int t:f.written)put32(t);
            data.insert(data.end(),name.begin(),name.end());
            data.insert(data.end(),f.bytes->begin(),f.bytes->end());
        }
        auto sum=ocha::runtime::fnv1a(data.data()+header,u32(used));
        for(unsigned i=0;i<4;i++)data[20+i]=u8(sum>>(8*i));
        return data;
    }
    bool unpack(const Bytes &data,u32 fingerprint) {
        if(data.size()<header || data.size()>limit || memcmp(data.data(),"OCHASNX\1",8) ||
           le(data.data()+8)!=fingerprint || le(data.data()+12)!=data.size() ||
           le(data.data()+16)>maxNames || le(data.data()+20)!=
            ocha::runtime::fnv1a(data.data()+header,u32(data.size()-header)))return false;
        size_t pos=header;
        SlotBank result;
        for(u32 left=le(data.data()+16);left;--left){
            if(data.size()-pos<32)return false;
            auto field=[&](){auto n=le(data.data()+pos);pos+=4;return n;};
            auto n=field(),count=field();
            Stamp stamp{};
            for(auto &v:stamp)v=int(field());
            if(n>1024 || n>data.size()-pos || count>data.size()-pos-n)return false;
            string name(reinterpret_cast<const char*>(data.data()+pos),n);
            pos+=n;
            if(result.files.contains(name) || !result.put(name,data.data()+pos,count,stamp))
                return false;
            pos+=count;
        }
        if(pos!=data.size())return false;
        *this=std::move(result);
        return true;
    }
    // Reader bookmarks replay SNX input. The directory that existed when
    // playback began determines which dialogs (e.g. overwrite) were shown.
    // A bounded rotation keeps just one starting state per referenced run.
    static constexpr u32 origins=6;
    static string originName(u32 i) {
        return "supernekox-start-"+to_string(i);
    }
    bool freeze(const char *dir,u32 fingerprint,u32 index,u32 &sum)const{
        if(!index || index>origins)return false;
        auto data=pack(fingerprint);
        sum=le(data.data()+20);
        return ocha::runtime::writeSaveFile(dir,originName(index).c_str(),data.data(),u32(data.size()));
    }
    bool load(const char *dir,u32 fingerprint,u32 index=0,u32 sum=0){
        using namespace ocha::runtime;
        char path[2048];
        if(index>origins || !dir)return false;
        auto name=index?originName(index):string(id);
        if(!joinPath(path,sizeof(path),dir,(name+".save").c_str()))return false;
        auto file=openBinary(path,"rb");
        if(!file){
            if(index || errno!=ENOENT)return false;
            *this={};
            return true;
        }
        auto size=seekOffset(file,0,SEEK_END)?tellOffset(file):0;
        fclose(file);
        if(size<header || size>limit)return false;
        Bytes data(static_cast<size_t>(size),u8{});
        return loadSaveFile(dir,name.c_str(),data.data(),u32(size)) &&
               (!index || le(data.data()+20)==sum) && unpack(data,fingerprint);
    }
    bool commit(const char *dir,u32 fingerprint) {
        if(!dirty)return true;
        auto data=pack(fingerprint);
        if(!ocha::runtime::writeSaveFile(dir,id,data.data(),u32(data.size())))return false;
        dirty=false;
        return true;
    }
};
} // namespace supernekox
