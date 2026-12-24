inline bool WinRuntime::win(std::string_view name,HostCall &a) {
    auto &r=a.result;
    const auto x=a[0], y=a[1], z=a[2], w=a[3];
    if (name=="GetCurrentProcessId") r=getpid();
    else if (name=="GetCurrentThreadId" || name=="Baselib_Thread_GetCurrentThreadId") r=gettid();
    else if (name=="GetCurrentProcess") r=UINT64_MAX;
    else if (name=="GetCurrentThread") r=UINT64_MAX-1;
    else if (name=="GetLastError") r=current->error();
    else if (name=="RtlNtStatusToDosError") r=DirectoryScan::dosError(uint32_t(x));
    else if (name=="SetLastError") current->error(x);
    else if (name=="QueryPerformanceFrequency") { *a.ptr<int64_t>(0)=1000000000; r=1; }
    else if (name=="QueryPerformanceCounter") {
        timespec ts{};
        if (!clock_gettime(CLOCK_MONOTONIC,&ts)) {
            *a.ptr<int64_t>(0)=ts.tv_sec*1000000000LL+ts.tv_nsec;
            r=1;
        }
    }
    else if (name=="GetSystemTimeAsFileTime") {
        timespec ts{};
        clock_gettime(CLOCK_REALTIME,&ts);
        *a.ptr<int64_t>(0)=116444736000000000LL+ts.tv_sec*10000000LL+ts.tv_nsec/100;
    }
    else if (name=="GetProcessHeap") r=peb[6];
    else if (name=="HeapAlloc") r=uintptr_t((y & 8)?std::calloc(1,z):std::malloc(z));
    else if (name=="HeapFree") { std::free(a.ptr<void>(2)); r=1; }
    else if (name=="HeapSize") r=malloc_usable_size(a.ptr<void>(2));
    else if (name=="HeapReAlloc") {
        size_t before=z?malloc_usable_size(a.ptr<void>(2)):0;
        auto *p=static_cast<uint8_t *>(std::realloc(a.ptr<void>(2),w));
        if (p && (y&8) && w>before) std::memset(p+before,0,w-before);
        r=uintptr_t(p);
    }
    else if (name=="InitializeSListHead") std::memset(a.ptr<void>(0),0,16);
    else if (name=="EncodePointer" || name=="DecodePointer") r=x;
    else if (name=="IsDebuggerPresent") r=0;
    else if (name=="LoadLibraryExW" || name=="LoadLibraryW" || name=="GetModuleHandleW") {
        auto lib=narrow(a.ptr<char16_t>(0));
        r=module(lib);
    }
    else if (name=="FreeLibrary") r=!!x;
    else if (name=="GetModuleHandleExW") {
        if (x&4) {
            if (y>=image.base() && y<image.base()+image.size()) *a.ptr<uintptr_t>(2)=image.base(), r=1;
            else current->error(126);
        } else if (auto h=module(narrow(a.ptr<char16_t>(1)))) { *a.ptr<uintptr_t>(2)=h; r=1; }
    }
    else if (name=="GetProcAddress") {
        r=procedure(x,a.ptr<char>(1));
        if(!r) current->error(127);
    }
    else if (name=="GetModuleFileNameW" || name=="GetModuleFileNameA") {
        std::string file=x?"C:\\GameAssembly.dll":"C:\\PlantsVsZombiesRH.exe";
        r=name.back()=='W'?copyName(a.ptr<char16_t>(1),uint32_t(z),wide(file)):copyName(a.ptr<char>(1),uint32_t(z),file);
        if(r>=uint32_t(z)) { r=uint32_t(z); current->error(122); }
    }
    else if (name=="GetCommandLineW") r=uintptr_t(commandWide.data());
    else if (name=="GetCommandLineA") r=uintptr_t(command.data());
    else if (name=="GetCurrentDirectoryW") r=copyName(a.ptr<char16_t>(1),uint32_t(x),virtualPath(root));
    else if (name=="GetStartupInfoW") {
        std::memset(a.ptr<void>(0),0,104);
        *a.ptr<uint32_t>(0)=104;
    }
    else if (name=="GetStdHandle") {
        auto index=-int32_t(x)-10;
        if(index>=0 && index<=2) r=uintptr_t(16+index);
        else r=UINT64_MAX;
    }
    else if (name=="GetFileType" && x>=16 && x<=18) r=2;
    else if (name=="GetConsoleMode") current->error(6);
    else if (name=="GetEnvironmentStringsW") {
        auto env=wide("SystemRoot=C:\\Windows");
        auto *ptr=static_cast<char16_t *>(std::calloc(env.size()+2,2));
        if(ptr) std::memcpy(ptr,env.c_str(),env.size()*2);
        r=uintptr_t(ptr);
    }
    else if (name=="FreeEnvironmentStringsW") { std::free(a.ptr<void>(0)); r=1; }
    else if (name=="SetEnvironmentVariableW") {
        auto key=lower(narrow(a.ptr<char16_t>(0)));
        std::lock_guard<std::mutex> guard(lock);
        if(y) environment[key]=a.ptr<char16_t>(1);
        else environment.erase(key);
        r=1;
    }
    else if (name=="GetEnvironmentVariableW") {
        auto key=lower(narrow(a.ptr<char16_t>(0)));
        std::lock_guard<std::mutex> guard(lock);
        if (auto it=environment.find(key); it!=environment.end())
            r=copyName(a.ptr<char16_t>(1),uint32_t(z),it->second);
        else if (key=="temp" || key=="tmp" || key=="userprofile" || key=="localappdata")
            r=copyName(a.ptr<char16_t>(1),uint32_t(z),virtualPath(root));
        else current->error(203);
    }
    else if (name=="TlsAlloc") {
        std::lock_guard<std::mutex> guard(lock);
        auto at=std::find(usedTls.begin(),usedTls.end(),false);
        if(at==usedTls.end()) { r=UINT32_MAX; current->error(8); }
        else { r=at-usedTls.begin(); *at=true; current->local[r]=nullptr; }
    }
    else if (name=="TlsFree") {
        std::lock_guard<std::mutex> guard(lock);
        if (uint32_t(x)<usedTls.size() && usedTls[uint32_t(x)]) {
            usedTls[uint32_t(x)]=false;
            current->local[uint32_t(x)]=nullptr;
            r=1;
        }
    }
    else if (name=="TlsGetValue" || name=="TlsSetValue") {
        if (uint32_t(x)<usedTls.size()) {
            auto &value=current->local[uint32_t(x)];
            if (name=="TlsSetValue") { value=a.ptr<void>(1); r=1; }
            else { r=uintptr_t(value); current->error(0); }
        } else current->error(87);
    }
    else if (name=="InitializeCriticalSection" || name=="InitializeCriticalSectionAndSpinCount" ||
             name=="InitializeCriticalSectionEx") { initCritical(a.ptr<void>(0)); r=1; }
    else if (name=="EnterCriticalSection") pthread_mutex_lock(critical(a.ptr<void>(0)));
    else if (name=="LeaveCriticalSection") pthread_mutex_unlock(critical(a.ptr<void>(0)));
    else if (name=="DeleteCriticalSection") {
        auto *c=critical(a.ptr<void>(0));
        if(c) { pthread_mutex_destroy(c); delete c; *a.ptr<uintptr_t>(0)=0; }
    }
    else if (name=="InitializeSRWLock") *a.ptr<uintptr_t>(0)=0;
    else if (name=="AcquireSRWLockExclusive") pthread_rwlock_wrlock(srw(a.ptr<void>(0)));
    else if (name=="AcquireSRWLockShared") pthread_rwlock_rdlock(srw(a.ptr<void>(0)));
    else if (name=="ReleaseSRWLockExclusive" || name=="ReleaseSRWLockShared") pthread_rwlock_unlock(srw(a.ptr<void>(0)));
    else if (name=="Sleep") {
        if (uint32_t(x)) std::this_thread::sleep_for(std::chrono::milliseconds(uint32_t(x)));
        else sched_yield();
    }
    else if (name=="SwitchToThread" || name=="Baselib_Thread_YieldExecution") r=sched_yield()==0;
    else if (name=="GetACP" || name=="GetOEMCP" || name=="GetConsoleOutputCP") r=65001;
    else if (name=="GetThreadLocale" || name=="GetUserDefaultLCID") r=0x409;
    else if (name=="IsValidCodePage") r=(x==65001 || x==1252 || x==20127 || x==1200);
    else if (name=="GetCPInfo") {
        auto *p=a.ptr<uint32_t>(1);
        std::memset(p,0,20);
        p[0]=(x==65001 || !x)?4:1;
        p[1]='?';
        r=1;
    }
    else if (name=="IsProcessorFeaturePresent") r=(x==6 || x==10 || x==13 || x==3);
    else if (name=="GetSystemInfo" || name=="GetNativeSystemInfo") {
        struct Info {
            uint32_t arch,page;
            uint64_t low,high,mask;
            uint32_t count,type,granularity;
            uint16_t level,revision;
        };
        auto count=uint32_t(std::clamp<long>(sysconf(_SC_NPROCESSORS_ONLN),1,32));
        *a.ptr<Info>(0)={9,4096,65536,0x7ffffffeffff,(1ull<<count)-1,count,8664,65536,6,0};
    }
    else if (name=="GetVersionExW") {
        auto *p=a.ptr<uint32_t>(0);
        if(p[0]>=276) {
            std::memset(p+1,0,std::min<size_t>(p[0],284)-4);
            p[1]=10; p[3]=19045; p[4]=2; r=1;
        }
    }
    else if (name=="OutputDebugStringW") guestNote("win: %s",narrow(a.ptr<char16_t>(0)).c_str());
#ifdef FUSION_DIAGNOSTICS
    else if (name=="MessageBoxA") {
        guestNote("Windows message [%.120s]: %.1000s", z ? a.ptr<char>(2) : "", y ? a.ptr<char>(1) : "");
        return false;
    }
#endif
    else if (name=="MultiByteToWideChar" || name=="WideCharToMultiByte") {
        const size_t cap=uint32_t(a[5]);
        if(name=="MultiByteToWideChar") {
            auto *s=a.ptr<char>(2);
            auto t=wide({s,int32_t(w)<0?strlen(s)+1:uint32_t(w)});
            if(cap>=t.size() && cap) std::memcpy(a.ptr<void>(4),t.data(),t.size()*2);
            if(!cap || cap>=t.size()) r=t.size();
        } else {
            auto *s=a.ptr<char16_t>(2);
            auto t=utf8({s,int32_t(w)<0?std::char_traits<char16_t>::length(s)+1:uint32_t(w)});
            if(cap>=t.size() && cap) std::memcpy(a.ptr<void>(4),t.data(),t.size());
            if(!cap || cap>=t.size()) r=t.size();
            if (a[7]) *a.ptr<int>(7)=0;
        }
        if(!r) current->error(122);
    }
    else if (name=="Baselib_SystemSemaphore_CreateInplace") {
        auto *sem=new sem_t();
        if(sem_init(sem,0,0)) { delete sem; return false; }
        r=uintptr_t(sem);
    }
    else if (name=="Baselib_SystemSemaphore_FreeInplace") {
        auto *sem=a.ptr<sem_t>(0);
        if(sem) { sem_destroy(sem); delete sem; }
    }
    else if (name=="Baselib_SystemSemaphore_Release") {
        for(uint32_t i=0;i<uint32_t(y);++i) if(sem_post(a.ptr<sem_t>(0))) return false;
    }
    else if (name=="Baselib_SystemSemaphore_Acquire") {
        while(sem_wait(a.ptr<sem_t>(0))) if(errno!=EINTR) return false;
    }
    else if (name=="Baselib_SystemSemaphore_TryAcquire") r=!sem_trywait(a.ptr<sem_t>(0));
    else if (name=="Baselib_SystemSemaphore_TryTimedAcquire") {
        timespec ts{};
        clock_gettime(CLOCK_REALTIME,&ts);
        ts.tv_nsec+=(uint32_t(y)%1000)*1000000L;
        ts.tv_sec+=uint32_t(y)/1000+ts.tv_nsec/1000000000L;
        ts.tv_nsec%=1000000000L;
        int result;
        do { result=sem_timedwait(a.ptr<sem_t>(0),&ts); } while(result && errno==EINTR);
        r=!result;
    }
    else if (name=="InitializeConditionVariable") {
        auto *cond=new pthread_cond_t();
        pthread_cond_init(cond,nullptr);
        *a.ptr<pthread_cond_t *>(0)=cond;
    }
    else if (name=="WakeAllConditionVariable") pthread_cond_broadcast(*a.ptr<pthread_cond_t *>(0));
    else if (name=="SleepConditionVariableCS") {
        auto *cond=*a.ptr<pthread_cond_t *>(0);
        auto *mutex=critical(a.ptr<void>(1));
        if(uint32_t(z)==UINT32_MAX) r=!pthread_cond_wait(cond,mutex);
        else {
            timespec ts{};
            clock_gettime(CLOCK_REALTIME,&ts);
            ts.tv_nsec+=(uint32_t(z)%1000)*1000000L;
            ts.tv_sec+=uint32_t(z)/1000+ts.tv_nsec/1000000000L;
            ts.tv_nsec%=1000000000L;
            r=!pthread_cond_timedwait(cond,mutex,&ts);
            if(!r) current->error(1460);
        }
    }
    else if (name=="RtlPcToFileHeader") {
        if(x>=image.base() && x<image.base()+image.size()) r=image.base();
        *a.ptr<uint64_t>(1)=r;
    }
    else if (name=="GetFileType" || name=="GetConsoleMode") current->error(6);
    else if (name=="SetThreadErrorMode") {
        if(y) *a.ptr<uint32_t>(1)=0;
        r=1;
    }
    else if (name=="WSAStartup") {
        auto *data=a.ptr<uint16_t>(1);
        std::memset(data,0,408);
        data[0]=std::min<uint16_t>(x,0x202);
        data[1]=0x202;
        std::memcpy(data+8,"WinSock 2.0",12);
    }
    else if (name=="WSACleanup") r=0;
    else if (name=="WSAGetLastError") r=current->error();
    else if (name=="CoInitializeEx" || name=="CoUninitialize") r=0;
    else if (name=="CoTaskMemAlloc") r=uintptr_t(std::malloc(x));
    else if (name=="CoTaskMemFree") std::free(a.ptr<void>(0));
    else if (name=="GetTimeZoneInformation" || name=="GetDynamicTimeZoneInformation") {
        auto *p=a.ptr<int32_t>(0);
        std::memset(p,0,name=="GetTimeZoneInformation"?172:432);
        time_t now=time(nullptr); tm parts{};
        localtime_r(&now,&parts);
        *p=-parts.tm_gmtoff/60;
        auto zone=wide(parts.tm_zone?parts.tm_zone:"UTC");
        copyName(reinterpret_cast<char16_t *>(p+1),32,zone);
        copyName(reinterpret_cast<char16_t *>(p+22),32,zone);
        if(name=="GetDynamicTimeZoneInformation")
            copyName(reinterpret_cast<char16_t *>(p+43),128,zone);
    }
    else if (name=="GetLocaleInfoW") {
        unsigned type=uint32_t(y)&0xffff, number=0;
        const char16_t *value=nullptr;
        switch(type) {
        case 1: value=u"0409"; number=0x409; break;
        case 2: value=u"English (United States)"; break;
        case 3: value=u"ENU"; break;
        case 4: case 0x1001: value=u"English"; break;
        case 5: case 0x0a: value=u"1"; number=1; break;
        case 6: case 8: case 0x1002: value=u"United States"; break;
        case 7: value=u"USA"; break;
        case 0x0b: value=u"437"; number=437; break;
        case 0xe: value=u"."; break;
        case 0xf: case 0xc: value=u","; break;
        case 0x10: value=u"3;0"; break;
        case 0x11: value=u"2"; number=2; break;
        case 0x59: value=u"en"; break;
        case 0x5a: value=u"US"; break;
        case 0x5c: value=u"en-US"; break;
        case 0x1004: value=u"65001"; number=65001; break;
        case 0x1011: value=u"10000"; number=10000; break;
        default: current->error(1004); return true;
        }
        if(y&0x20000000) {
            if (!w || w>=2) {
                if(w) *a.ptr<uint32_t>(2)=number;
                r=2;
            }
        } else {
            auto n=std::char_traits<char16_t>::length(value)+1;
            if (!w || w>=n) {
                if(w) std::memcpy(a.ptr<void>(2),value,n*2);
                r=n;
            }
        }
        if(!r) current->error(122);
    }
    else if (name=="GetStringTypeW") {
        auto *s=a.ptr<char16_t>(1);
        auto count=int32_t(z)<0?std::char_traits<char16_t>::length(s)+1:uint32_t(z);
        for(size_t i=0;i<count;++i) {
            unsigned c=s[i];
            uint16_t f=(c>='A'&&c<='Z')?0x101:(c>='a'&&c<='z')?0x102:(c>='0'&&c<='9')?4:0;
            if(c<32 || c==127) f|=32;
            if(c==' ' || c=='\t') f|=64;
            if(c==' ' || (c>=9 && c<=13)) f|=8;
            if((f&4) || (c>='a' && c<='f') || (c>='A' && c<='F')) f|=128;
            if(!f && c<127) f=16;
            a.ptr<uint16_t>(3)[i]=f;
        }
        r=1;
    }
    else if (name=="LCMapStringW" || name=="LCMapStringEx") {
        auto *s=a.ptr<char16_t>(2);
        auto count=int32_t(w)<0?std::char_traits<char16_t>::length(s)+1:uint32_t(w);
        if(a[4] && uint32_t(a[5])>=count) for(size_t i=0;i<count;++i) {
            char16_t c=s[i];
            if((y&0x100) && c>='A' && c<='Z') c+=32;
            if((y&0x200) && c>='a' && c<='z') c-=32;
            a.ptr<char16_t>(4)[i]=c;
        }
        if(!uint32_t(a[5]) || (a[4] && uint32_t(a[5])>=count)) r=count;
    }
    else if (name=="IsValidLocale") r=uint32_t(x)==0x409;
    else if (name=="CompareStringW") {
        std::u16string first(a.ptr<char16_t>(2),int32_t(w)<0?std::char_traits<char16_t>::length(a.ptr<char16_t>(2)):uint32_t(w));
        std::u16string second(a.ptr<char16_t>(4),int32_t(a[5])<0?std::char_traits<char16_t>::length(a.ptr<char16_t>(4)):uint32_t(a[5]));
        auto l=utf8(first), h=utf8(second);
        if(y&1) { l=lower(l); h=lower(h); }
        r=l<h?1:l>h?3:2;
    }
    else if (name=="DuplicateHandle") {
        Handle h;
        if (y==UINT64_MAX-1) {
            h=std::make_shared<Object>();
            h->setThread(*current);
        } else h=get(y);
        if(h && w) { *a.ptr<uintptr_t>(3)=save(std::move(h)); r=1; }
        else current->error(6);
    }
    else if (name=="CloseHandle") {
        std::lock_guard<std::mutex> guard(lock);
        r=handles.erase(x);
        if(!r) current->error(6);
    }
    else if (name=="VirtualAlloc" || name=="VirtualQuery" || name=="VirtualFree" ||
             name=="UnmapViewOfFile") return memory(name,a);
    else if (name=="CoGetContextToken") {
        *a.ptr<uintptr_t>(0)=0;
        r=0x800401f0; // No COM apartment on Android.
    }
    else if (name=="Baselib_DynamicLibrary_FromNativeHandle") r=x;
    else if (name=="Baselib_DynamicLibrary_Close") r=0;
    else if (name=="Baselib_DynamicLibrary_GetFunction") {
        r=procedure(x,a.ptr<char>(1));
#ifdef FUSION_DIAGNOSTICS
        guestNote("Library function %lx %s -> %lx",x,a.ptr<char>(1),r);
#endif
        if (!r && z) *a.ptr<uint32_t>(2)=1;
    }
    else if (name=="Baselib_DynamicLibrary_OpenUtf16") {
        auto lib=narrow(a.ptr<char16_t>(0));
        r=module(lib);
#ifdef FUSION_DIAGNOSTICS
        guestNote("Library %s -> %lx",lib.c_str(),r);
#endif
        if(!r && y) *a.ptr<uint32_t>(1)=1;
    }
    else if (name.find("File")!=name.npos || name.find("Directory")!=name.npos ||
             name=="GetFullPathNameW" || name=="GetLongPathNameW" || name=="GetTempPathW") return files(name,a);
    else if (name=="CreateThread") {
        if(a[4]&4 || z<image.base() || z>=image.base()+image.size()) return false;
        r=startWorker(z,w,a.ptr<uint32_t>(5));
    }
    else if (name=="SetThreadPriority") {
        auto h=get(x);
        if(!h && x!=UINT64_MAX-1) current->error(6);
        else if(int32_t(y)<=0) {
            auto tid=h?h->tid:uint32_t(gettid());
            r=!setpriority(PRIO_PROCESS,tid,std::clamp(-int32_t(y),0,19));
        } else current->error(5);
    }
    else if(name=="RaiseException") {
        auto *args=a.ptr<uintptr_t>(3);
        const auto base=image.base();
        if(uint32_t(x)==0xe06d7363 && z==4 && args && args[1] && args[2]==base+0x35c8ee8 &&
           args[3]==base) {
            auto &xmm=current->machine.state()->xmm.sse.data;
            std::memcpy(a.vectors,xmm,sizeof(xmm));
            if(ManagedUnwind(image,current->machine,a).run(args[1])) {
#ifdef FUSION_DIAGNOSTICS
                guestNote("IL2CPP caught exception, resume +%lx",a.resume->rip-base);
#endif
                return true;
            }
            current->managedException=*reinterpret_cast<uintptr_t *>(args[1]);
        }
#ifdef FUSION_DIAGNOSTICS
        if(uint32_t(x)==0xe06d7363 && z==4 && args && args[2]>=base && args[2]<base+image.size()) {
            auto val=[](uintptr_t at){uint32_t n; std::memcpy(&n,reinterpret_cast<void*>(at),4);return n;};
            auto list=base+val(args[2]+12);
            auto entry=base+val(list+4);
            auto *type=reinterpret_cast<const char *>(base+val(entry+4)+16);
            guestNote("C++ throw %s: info +%lx",type,args[2]-base);
            if(std::strstr(type,"Il2CppExceptionWrapper")) {
                auto *ex=*reinterpret_cast<uintptr_t **>(args[1]);
                auto *klass=reinterpret_cast<uintptr_t *>(ex[0]);
                auto *message=reinterpret_cast<uint8_t *>(ex[3]);
                std::string detail;
                if(message && val(ex[3]+16)<1024)
                    detail=utf8({reinterpret_cast<char16_t *>(message+20),val(ex[3]+16)});
                guestNote("managed exception %s: %s",reinterpret_cast<char *>(klass[2]),detail.c_str());
            }
        }
        auto *m=&current->machine;
        auto pos=m->state()->gregs[4];
        std::string trace;
        for(auto it=pos;it<m->stackHigh() && it<pos+3200;it+=8) {
            auto ret=*reinterpret_cast<uintptr_t *>(it)-base;
            if(ret<0x2bfc000) {
                char s[32];snprintf(s,sizeof(s)," %lx",ret);trace+=s;
            }
        }
        guestNote("Guest returns:%s",trace.c_str());
#endif
        return false;
    }
    else if (name=="BCryptGenRandom") {
        if (x || !(w&2) || (uint32_t(z) && !y)) r=0xc000000d;
        else if(uint32_t(z)) arc4random_buf(a.ptr<void>(1),uint32_t(z));
    }
    else if (name=="CryptAcquireContextW") {
        if(x && (a[4]&0xf0000000u)==0xf0000000u) {
            *a.ptr<uintptr_t>(0)=uintptr_t(&modules[12]);
            r=1;
        } else current->error(87);
    }
    else if (name=="CryptGenRandom") {
        if(x==uintptr_t(&modules[12]) && z) {
            arc4random_buf(a.ptr<void>(2),uint32_t(y));
            r=1;
        } else current->error(87);
    }
    else if(name=="CryptReleaseContext") r=x==uintptr_t(&modules[12]);
    else if (name=="SuspendThread" || name=="ResumeThread" || name=="GetThreadContext") {
        auto h=get(x);
        if(!h || !h->token || h->tid==uint32_t(gettid())) {
            current->error(6); r=name=="GetThreadContext"?0:UINT32_MAX;
            return true;
        }
        auto &t=*h->token;
        std::lock_guard hold(t.execution);
        if (!t.machine) {
            current->error(6);
            r=name=="GetThreadContext"?0:UINT32_MAX;
        } else if(name=="SuspendThread") {
            r=t.suspended++;
        } else {
            if(name=="ResumeThread") {
                r=t.suspended;
                if(t.suspended && !--t.suspended) t.ready.notify_all();
            } else {
                // Win64 CONTEXT_CONTROL | CONTEXT_INTEGER, as requested by
                // the Windows garbage collector. No Android registers escape.
                const auto &regs=*t.machine->state();
                auto *buffer=a.ptr<uint8_t>(1);
                if(!buffer || (*reinterpret_cast<uint32_t *>(buffer+48)&3)!=3) return false;
                *reinterpret_cast<uint16_t *>(buffer+56)=0x33;
                *reinterpret_cast<uint16_t *>(buffer+66)=0x2b;
                *reinterpret_cast<uint32_t *>(buffer+68)=0x202;
                std::memcpy(buffer+120,regs.gregs,sizeof(regs.gregs));
                std::memcpy(buffer+248,&regs.rip,sizeof(regs.rip));
                r=1;
            }
        }
    }
    else if(name=="FormatMessageW") {
        const auto message=wide(std::string("Windows error ")+std::to_string(uint32_t(z))+"\r\n");
        auto *p=a.ptr<char16_t>(4);
        size_t len=uint32_t(a[5]);
        if(x&0x100) {
            len=std::max(len,message.size()+1);
            p=static_cast<char16_t *>(std::calloc(len,2));
            *a.ptr<char16_t *>(4)=p;
        }
        if(p && len>message.size()) r=copyName(p,len,message);
        else current->error(122);
    }
    else if(name=="GlobalFree") std::free(a.ptr<void>(0));
    else if(name=="GlobalAlloc") r=uintptr_t(x&64?std::calloc(1,y):std::malloc(y));
    else if (name=="RegOpenKeyExW" || name=="RegQueryValueExW" || name=="RegCloseKey") {
        // There is no Windows registry under Android. The BCL uses this
        // query to select the source of time-zone information.
        if(name=="RegOpenKeyExW" && a[4]) *a.ptr<uintptr_t>(4)=0;
        r=name=="RegCloseKey"?0:2;
    }
    else if (name=="EnumDynamicTimeZoneInformation") {
        if(uint32_t(x)) r=259;
        else {
            HostCall query{{y}};
            if(!win("GetDynamicTimeZoneInformation",query)) return false;
        }
    }
    else if (name=="GetTimeZoneInformationForYear") {
        HostCall query{{z}};
        if(!win("GetTimeZoneInformation",query)) return false;
        r=1;
    }
    else if(name=="GetDynamicTimeZoneInformationEffectiveYears") r=2;
    else return false;
    return true;
}
