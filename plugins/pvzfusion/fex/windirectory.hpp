#pragma once
#include "wintext.hpp"
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

namespace fusion64 {

inline uint64_t fileTicks(timespec ts) {
    return 116444736000000000ULL+ts.tv_sec*10000000LL+ts.tv_nsec/100;
}

// A directory cursor belongs to the CreateFileW handle. No path supplied by
// the caller is opened here. IL2CPP requests synchronous FileFullDirectoryInformation.
class DirectoryScan {
    std::mutex lock;
    DIR *directory=nullptr;
    std::string pending;
    std::u16string pattern;

    static constexpr uint32_t noMore=0x80000006u, overflow=0x80000005u,
        badClass=0xc0000003u, badHandle=0xc0000008u, invalid=0xc000000du,
        noSuchFile=0xc000000fu, denied=0xc0000022u, notDirectory=0xc0000103u;

    static char16_t fold(char16_t c) { return c>=u'A' && c<=u'Z'?char16_t(c+32):c; }
    bool matches(std::u16string_view filename) const {
        if(pattern.empty() || pattern==u"*.*") return true;
        size_t i=0,j=0,retry=0,star=pattern.npos;
        while(i<filename.size()) {
            if(j<pattern.size() && pattern[j]==u'*') { star=j++; retry=i; }
            else if(j<pattern.size() && (pattern[j]==u'?' || fold(filename[i])==fold(pattern[j]))) { ++i; ++j; }
            else if(star!=pattern.npos) { j=star+1; i=++retry; }
            else return false;
        }
        while(j<pattern.size() && pattern[j]==u'*') ++j;
        return j==pattern.size();
    }

    template<class T> static void write(uint8_t *out,T value) {
        std::memcpy(out,&value,sizeof(value));
    }

    uint32_t readEntries(int fd,uint8_t *out,uint32_t size,size_t &used,
                         uint32_t type,bool single,const void *filter,bool restart) {
        if(type!=1 && type!=2) return badClass;
        const size_t header=type==2?68:64;
        if(size<header || !out) return invalid;
        std::lock_guard<std::mutex> guard(lock);
        bool first=!directory;
        if(first) {
            if(filter) {
                struct UnicodeString { uint16_t length,capacity; uint32_t pad; const char16_t *data; };
                auto &s=*static_cast<const UnicodeString *>(filter);
                if((s.length&1) || s.length>s.capacity || (s.length && !s.data)) return invalid;
                if(s.length) pattern.assign(s.data,s.length/2);
            }
            int dirFd=fcntl(fd,F_DUPFD_CLOEXEC,0);
            if(dirFd<0) return badHandle;
            directory=fdopendir(dirFd);
            if(!directory) {
                auto status=errno==ENOTDIR?notDirectory:denied;
                close(dirFd);
                return status;
            }
        } else if(restart) {
            rewinddir(directory);
            pending.clear();
        }
        uint8_t *last=nullptr;
        for(;;) {
            if(pending.empty()) {
                errno=0;
                auto entry=readdir(directory);
                if(!entry) {
                    if(errno) return denied;
                    if(used) return 0;
                    return first && !pattern.empty()?noSuchFile:noMore;
                }
                pending=entry->d_name;
            }
            struct stat st{};
            auto filename=wide(pending);
            if(pending=="." || pending==".." || !matches(filename) ||
               fstatat(fd,pending.c_str(),&st,AT_SYMLINK_NOFOLLOW) || S_ISLNK(st.st_mode)) {
                pending.clear();
                continue;
            }
            const uint32_t bytes=uint32_t(filename.size()*sizeof(char16_t));
            const size_t start=(used+7)&~size_t(7);
            if(start+header+bytes>size) return used?0:overflow;
            auto p=out+start;
            if(last) write(last,uint32_t(p-last));
            std::memset(out+used,0,start-used+header);
            write(p+8,fileTicks(st.st_ctim));
            write(p+16,fileTicks(st.st_atim));
            write(p+24,fileTicks(st.st_mtim));
            write(p+32,fileTicks(st.st_ctim));
            if(!S_ISDIR(st.st_mode)) {
                write(p+40,uint64_t(st.st_size));
                write(p+48,uint64_t(st.st_blocks)*512);
            }
            write(p+56,uint32_t(S_ISDIR(st.st_mode)?16:128));
            write(p+60,bytes);
            std::memcpy(p+header,filename.data(),bytes);
            pending.clear();
            last=p;
            used=start+header+bytes;
            if(single) return 0;
        }
    }
public:
    ~DirectoryScan() { if(directory) closedir(directory); }
    template<class Call> static uint32_t query(DirectoryScan *scan,int fd,const Call &a) {
        if(!a[4]) return invalid;
        size_t used=0;
        uint32_t code=!scan || fd<0 ? badHandle : a[1] || a[2] ? invalid :
            scan->readEntries(fd,a.template ptr<uint8_t>(5),uint32_t(a[6]),used,
                uint32_t(a[7]),uint8_t(a[8])!=0,a.template ptr<void>(9),uint8_t(a[10])!=0);
        uint64_t status[]={code,used};
        std::memcpy(a.template ptr<void>(4),status,sizeof(status));
        return code;
    }
    static uint32_t dosError(uint32_t code) {
        switch(code) {
            case 0: return 0;
            case noMore: return 18;
            case overflow: return 234;
            case badHandle: return 6;
            case badClass: case invalid: return 87;
            case noSuchFile: return 2;
            case denied: return 5;
            case notDirectory: return 267;
            default: return 317;
        }
    }
};

} // namespace fusion64
