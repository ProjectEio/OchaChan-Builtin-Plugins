// This adapter only serves files inside the selected Ocha game directory.
// The APK and the other games' files are not part of the Windows filesystem.
inline std::string WinRuntime::localPath(const char16_t *s) const {
    std::string value=narrow(s);
    std::replace(value.begin(),value.end(),'\\','/');
    if(value.starts_with("//?/")) value.erase(0,4);
    if(value.size()>=2 && value[1]==':') {
        if(value[0]!='C' && value[0]!='c') return {};
        value.erase(0,2);
        if(value.starts_with('/')) value.erase(0,1);
    }
    if(value==root) return root;
    if(value.starts_with(root+"/")) value.erase(0,root.size()+1);
    if(value.starts_with('/')) return {};
    std::string path=root;
    for(size_t i=0;i<value.size();) {
        size_t j=value.find('/',i);
        if(j==std::string::npos) j=value.size();
        auto part=value.substr(i,j-i);
        if(part==".." || part.find(':')!=part.npos) return {};
        if(!part.empty() && part!=".") {
            path+="/"+part;
            struct stat st{};
            if(!lstat(path.c_str(),&st) && S_ISLNK(st.st_mode)) return {};
        }
        i=j+1;
    }
    return path;
}
inline uint32_t fileError(int error) {
    switch(error) {
        case ENOENT: return 2;
        case ENOTDIR: return 3;
        case EBADF: return 6;
        case ENOSPC: return 112;
        case EEXIST: return 183;
        case EINVAL: return 87;
        default: return 5;
    }
}
inline bool WinRuntime::files(std::string_view name,HostCall &a) {
    const auto x=a[0], y=a[1], z=a[2], w=a[3];
    auto &r=a.result;
    auto error=[](int e){ current->error(fileError(e)); return true; };
    auto writable=[&](const std::string &path){
        return path.starts_with(root+"/Saves/") || path.starts_with(root+"/Temp/") ||
               path==root+"/PlantsVsZombiesRH.gc.log";
    };
    if(name=="NtQueryDirectoryFile") {
        auto h=get(x);
        r=DirectoryScan::query(h && !h->mapping?&h->scan:nullptr,h?h->fd:-1,a);
#ifdef FUSION_DIAGNOSTICS
        guestNote("NtQueryDirectoryFile class=%u status=%x",uint32_t(a[7]),uint32_t(r));
#endif
        return true;
    }
    if(name=="DeleteFileW" || name=="RemoveDirectoryW" || name=="SetFileAttributesW" ||
       name=="MoveFileExW" || name=="CopyFileExW" || name=="ReplaceFileW") {
        auto from=localPath(a.ptr<char16_t>(0));
        if(!writable(from)) return error(EACCES);
        if(name=="DeleteFileW") r=unlink(from.c_str())==0;
        else if(name=="RemoveDirectoryW") r=rmdir(from.c_str())==0;
        else if(name=="SetFileAttributesW") {
            struct stat st{};
            if(stat(from.c_str(),&st)) return error(errno);
            mode_t mode=st.st_mode&0700;
            r=chmod(from.c_str(),(y&1)?mode&~0200u:mode|0200u)==0;
        } else {
            auto to=localPath(a.ptr<char16_t>(1));
            if(!writable(to)) return error(EACCES);
#ifdef FUSION_DIAGNOSTICS
            guestNote("%.*s %s -> %s",int(name.size()),name.data(),from.c_str(),to.c_str());
#endif
            if(name=="MoveFileExW") {
                if(!(z&1) && !access(to.c_str(),F_OK)) return error(EEXIST);
                r=rename(from.c_str(),to.c_str())==0;
            } else if(name=="ReplaceFileW") {
                if(z) {
                    auto backup=localPath(a.ptr<char16_t>(2));
                    if(!writable(backup) || backup==to || backup==from) return error(EACCES);
                    if(link(from.c_str(),backup.c_str())) return error(errno);
                }
                r=rename(to.c_str(),from.c_str())==0;
            } else {
                if(from==to || z) return error(EINVAL);
                int src=::open(from.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
                if(src<0) return error(errno);
                int dst=::open(to.c_str(),O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW|((a[5]&1)?O_EXCL:O_TRUNC),0600);
                if(dst<0) { int saved=errno; close(src); return error(saved); }
                char buffer[8192];
                ssize_t n;
                while((n=read(src,buffer,sizeof(buffer)))>0) {
                    if(write(dst,buffer,n)!=n) { n=-1; break; }
                }
                int saved=errno;
                close(src);
                int result=close(dst);
                if(n<0 || result) return error(n<0?saved:errno);
                r=1;
            }
        }
        if(!r) return error(errno);
        current->error(0);
        return true;
    }
    if(name=="CreateFileW" || name=="GetFileAttributesExW" || name=="CreateDirectoryW" ||
       name=="GetFullPathNameW" || name=="GetLongPathNameW") {
        auto path=localPath(a.ptr<char16_t>(0));
#ifdef FUSION_DIAGNOSTICS
        guestNote("%.*s %s -> %s",int(name.size()),name.data(),narrow(a.ptr<char16_t>(0)).c_str(),path.c_str());
#endif
        if(name=="CreateFileW") r=UINT64_MAX;
        if(path.empty()) return error(EACCES);
        if(name=="CreateFileW") {
            int flags=(y&0x40000000)?(y&0x80000000)?O_RDWR:O_WRONLY:O_RDONLY;
            switch(uint32_t(a[4])) {
                case 1: flags|=O_CREAT|O_EXCL; break;
                case 2: flags|=O_CREAT|O_TRUNC; break;
                case 3: break;
                case 4: flags|=O_CREAT; break;
                case 5: flags|=O_TRUNC; break;
                default:return error(EINVAL);
            }
            if((flags&(O_CREAT|O_WRONLY|O_RDWR|O_TRUNC)) && !writable(path)) return error(EACCES);
            auto h=std::make_shared<Object>();
            h->fd=::open(path.c_str(),flags|O_CLOEXEC|O_NOFOLLOW,0600);
            if(h->fd<0) return error(errno);
            h->path=path;
            current->error(0);
            r=save(std::move(h));
        } else if(name=="GetFileAttributesExW") {
            struct stat st{};
            if(stat(path.c_str(),&st)) return error(errno);
            uint32_t *p=a.ptr<uint32_t>(2);
            p[0]=S_ISDIR(st.st_mode)?16:128;
            uint64_t times[]={fileTicks(st.st_ctim),fileTicks(st.st_atim),fileTicks(st.st_mtim)};
            std::memcpy(p+1,times,sizeof(times));
            p[7]=uint32_t(uint64_t(st.st_size)>>32);
            p[8]=uint32_t(st.st_size);
            r=1;
        } else if (name=="CreateDirectoryW") {
            if(!writable(path)) return error(EACCES);
            if(mkdir(path.c_str(),0700)) return error(errno);
            r=1;
        } else if(name=="GetLongPathNameW") r=copyName(a.ptr<char16_t>(1),uint32_t(z),virtualPath(path));
        else {
            auto value=virtualPath(path);
            r=copyName(a.ptr<char16_t>(2),uint32_t(y),value);
            if(w && r<y) *a.ptr<char16_t *>(3)=a.ptr<char16_t>(2)+value.find_last_of(u'\\')+1;
        }
    } else if(name=="GetTempPathW") r=copyName(a.ptr<char16_t>(1),uint32_t(x),std::u16string(u"C:\\Temp\\"));
    else if(name=="OpenFileMappingW") return error(ENOENT);
    else if(name=="WriteFile" && (x==17 || x==18)) {
        guestNote("guest: %.*s",int(std::min<size_t>(uint32_t(z),2048)),a.ptr<char>(1));
        if(w) *a.ptr<uint32_t>(3)=uint32_t(z);
        r=1;
    } else {
        auto h=get(x);
        if(!h || h->fd<0) return error(EBADF);
        struct stat st{};
        if(fstat(h->fd,&st)) return error(errno);
        if(name=="GetFileType") r=1;
        else if(name=="GetFileSizeEx") { *a.ptr<int64_t>(1)=st.st_size; r=1; }
        else if(name=="CreateFileMappingW") {
            auto map=std::make_shared<Object>();
            map->fd=dup(h->fd);
            if(map->fd<0) return error(errno);
            map->size=(uint64_t(uint32_t(w))<<32)|uint32_t(a[4]);
            if(!map->size) map->size=st.st_size;
            map->mapping=true;
            map->path=h->path;
            current->error(0);
            r=save(std::move(map));
        } else if(name=="MapViewOfFile") {
            if(!h->mapping) return error(EINVAL);
            uint64_t offset=(uint64_t(uint32_t(z))<<32)|uint32_t(w);
            if(offset>=h->size || a[4]>h->size-offset) return error(EINVAL);
            size_t length=a[4]?a[4]:h->size-offset;
            int prot=PROT_READ|((y&3)?PROT_WRITE:0);
            void *p=mmap(nullptr,length,prot,(y&2)?MAP_SHARED:MAP_PRIVATE,h->fd,offset);
            if(p==MAP_FAILED) return error(errno);
            r=uintptr_t(p);
            std::lock_guard<std::mutex> guard(lock);
            regions.push_back({r,length,(y&3)?4u:2u,0x1000,0x40000,true});
        } else if(name=="ReadFile" || name=="WriteFile") {
            if(a[4]) return error(EINVAL);
            auto n=name=="ReadFile"?read(h->fd,a.ptr<void>(1),uint32_t(z)):write(h->fd,a.ptr<void>(1),uint32_t(z));
            if(n<0) return error(errno);
            if(w) *a.ptr<uint32_t>(3)=uint32_t(n);
            r=1;
        } else if(name=="SetFilePointerEx" || name=="SetFilePointer") {
            int64_t offset=int64_t(y);
            if(name=="SetFilePointer") offset=z?int64_t((uint64_t(*a.ptr<uint32_t>(2))<<32)|uint32_t(y)):int32_t(y);
            off_t pos=lseek(h->fd,offset,int(w));
            if(pos<0) return error(errno);
            if(name=="SetFilePointer") {
                if(z) *a.ptr<uint32_t>(2)=uint32_t(pos>>32);
                r=uint32_t(pos);
            } else {
                if(z) *a.ptr<int64_t>(2)=pos;
                r=1;
            }
        } else if(name=="FlushFileBuffers") r=!fsync(h->fd);
        else if(name=="SetEndOfFile") r=!ftruncate(h->fd,lseek(h->fd,0,SEEK_CUR));
        else if(name=="GetFileInformationByHandleEx" && y==1 && w>=24) {
            auto *info=a.ptr<int64_t>(2);
            info[0]=st.st_blocks*512;
            info[1]=st.st_size;
            info[2]=st.st_nlink | (uint64_t(S_ISDIR(st.st_mode))<<40);
            r=1;
        } else return false;
    }
    return true;
}
