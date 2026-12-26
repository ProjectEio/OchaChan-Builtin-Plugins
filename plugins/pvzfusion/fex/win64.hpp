#pragma once
#include "image64.hpp"
#include "wintext.hpp"
#include "windirectory.hpp"
#include "machine64.hpp"
#include "unwind.hpp"
#include <android/log.h>
#include <android/api-level.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <mutex>
#include <condition_variable>
#include <semaphore.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusion64 {

inline void guestNote(const char *fmt, ...) __attribute__((format(printf,1,2)));
inline void guestNote(const char *fmt, ...) {
    va_list args;
    va_start(args,fmt);
#if defined(FUSION_DIAGNOSTICS) && !defined(FUSION_PLAYER_LOG)
    vfprintf(stderr,fmt,args);
    fputc('\n',stderr);
#else
    __android_log_vprint(ANDROID_LOG_INFO,"Fusion64",fmt,args);
#endif
    va_end(args);
}

struct WinThread {
    Machine machine;
    uintptr_t managedException=0;
    alignas(64) uint64_t teb[1024]{};
    alignas(64) uint64_t tls[1024]{};
    uint64_t block[4]{};
    void *local[1088]{};
    void start(uintptr_t peb) {
        teb[1] = machine.stackHigh();
        teb[2] = machine.stackLow();
        teb[6] = uintptr_t(teb);
        teb[8] = getpid();
        teb[9] = gettid();
        tls[0] = uintptr_t(block);
        teb[11] = uintptr_t(tls);
        teb[12] = peb;
        machine.state()->gs_cached = uintptr_t(teb);
        machine.state()->gs_idx = 0x2b;
    }
    void error(uint32_t code) { teb[13] = code; }
    uint32_t error() const { return uint32_t(teb[13]); }
};

class WinRuntime {
    std::array<std::string_view, 512> names{};
    size_t importCount = 0;
    alignas(64) uint64_t peb[256]{};
    WinThread main;
    std::string root;
    std::array<bool,1088> usedTls{};
    std::mutex lock;
    std::unordered_map<std::string,std::u16string> environment;
    std::string command = "PlantsVsZombiesRH.exe";
    std::u16string commandWide = u"PlantsVsZombiesRH.exe";
    std::array<uint64_t,14> modules{};
    struct Object {
        int fd=-1;
        bool mapping=false;
        uint64_t size=0;
        std::string path;
        DirectoryScan scan;
        std::shared_ptr<Machine::Safepoint> token;
        uintptr_t low=0, high=0;
        void setThread(WinThread &t) {
            token=t.machine.token;
            low=t.machine.stackLow();
            high=t.machine.stackHigh();
            tid=gettid();
        }
        uint32_t tid=0;
        ~Object() { if(fd>=0) close(fd); }
    };
    using Handle=std::shared_ptr<Object>;
    std::unordered_map<uintptr_t,Handle> handles;
    uintptr_t nextHandle=256;
    uintptr_t save(Handle h) {
        std::lock_guard<std::mutex> guard(lock);
        nextHandle+=4;
        handles.emplace(nextHandle,std::move(h));
        return nextHandle;
    }
    Handle get(uintptr_t id) {
        std::lock_guard<std::mutex> guard(lock);
        auto it=handles.find(id);
        return it==handles.end()?Handle{}:it->second;
    }
    struct Region {
        uintptr_t addr;
        size_t size;
        uint32_t protection, state, type;
        bool own;
        bool contains(uintptr_t p) const { return p>=addr && p-addr<size; }
    };
    std::vector<Region> regions;
    std::vector<std::thread> workers;
    std::atomic<bool> workerFailed{false};
    uintptr_t startWorker(uintptr_t fn,uintptr_t arg,uint32_t *id) {
        auto h=std::make_shared<Object>();
        auto handle=save(h);
        std::mutex readyLock;
        std::condition_variable ready;
        bool started=false;
        std::unique_lock<std::mutex> guard(readyLock);
        std::thread task([this,fn,arg,h,&readyLock,&ready,&started] {
            WinThread local;
            bool ok=local.machine.attach(main.machine);
            if(ok) {
                local.start(uintptr_t(peb));
                current=&local;
                h->setThread(local);
            }
            {
                std::lock_guard<std::mutex> guard(readyLock);
                started=true;
                ready.notify_all();
            }
            if(ok) ok=local.machine.call(image.entry(),{image.base(),2});
            if(ok) ok=local.machine.call(fn,{arg});
            if(ok) ok=local.machine.call(image.entry(),{image.base(),3});
            if(!ok) {
                guestNote("Win64 worker +%lx failed",fn-image.base());
                workerFailed=true;
            }
            current=nullptr;
        });
        ready.wait(guard,[&]{return started;});
        if(id) *id=h->tid;
        std::lock_guard<std::mutex> protect(lock);
        workers.push_back(std::move(task));
        return h->tid?handle:0;
    }
    bool memory(std::string_view,HostCall &);
    bool files(std::string_view,HostCall &);
    std::string localPath(const char16_t *s) const;
    std::u16string virtualPath(const std::string &path) const {
        std::string s=path==root?"C:/":"C:"+path.substr(root.size());
        std::replace(s.begin(),s.end(),'/','\\');
        return wide(s);
    }
    uintptr_t module(std::string name) {
        const auto cut=name.find_last_of("/\\");
        if(cut!=std::string::npos) name.erase(0,cut+1);
        name=lower(name);
        if(name.empty() || name=="gameassembly.dll" || name=="plantvszombiesrh.exe" || name=="plantsvszombiesrh.exe")
            return image.base();
        constexpr std::string_view libs[]={"kernel32","kernelbase","user32","ole32","oleaut32",
            "advapi32","shell32","ws2_32","iphlpapi","dbghelp","baselib","unityplayer","bcrypt","ntdll"};
        static_assert(std::size(libs)==std::tuple_size_v<decltype(modules)>);
        if(name.ends_with(".dll")) name.resize(name.size()-4);
        for(size_t i=0;i<std::size(libs);++i)
            if(name==libs[i]) return uintptr_t(&modules[i]);
        current->error(126);
        return 0;
    }
    uintptr_t procedure(uintptr_t handle, const char *name) const {
        if (uintptr_t(name)<65536 || !handle) return 0;
        if(handle==image.base()) return image.symbol(name);
        for(size_t i=0;i<importCount;++i) if(names[i]==name) return Machine::gate(firstImport+i);
        return 0;
    }
    static pthread_mutex_t *critical(void *addr) {
        return *static_cast<pthread_mutex_t **>(addr);
    }
    static void initCritical(void *addr) {
        auto *p=new pthread_mutex_t();
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_settype(&attr,PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(p,&attr);
        pthread_mutexattr_destroy(&attr);
        *static_cast<pthread_mutex_t **>(addr)=p;
    }
    static pthread_rwlock_t *srw(void *addr) {
        auto *p=static_cast<pthread_rwlock_t **>(addr);
        auto *existing=__atomic_load_n(p,__ATOMIC_ACQUIRE);
        if(existing) return existing;
        auto *created=new pthread_rwlock_t();
        pthread_rwlock_init(created,nullptr);
        if(__atomic_compare_exchange_n(p,&existing,created,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            return created;
        pthread_rwlock_destroy(created);
        delete created;
        return existing;
    }
    static constexpr size_t firstImport = 8;
    static bool host(void *owner, size_t id, HostCall &call) {
        auto &self = *static_cast<WinRuntime *>(owner);
        if (id >= 1024) return self.native && self.native(self.nativeOwner,id,call);
        if (id < firstImport || id >= firstImport+self.importCount) return false;
        auto name = self.names[id-firstImport];
        if (self.win(name,call)) return true;
        if(current->managedException) return false;
        self.lastUnsupported=name;
        guestNote("unhandled %.*s at +%lx (%lx, %lx, %lx, %lx)",int(name.size()),name.data(),
                  call.caller-self.image.base(),call[0],call[1],call[2],call[3]);
        return false;
    }
    bool win(std::string_view name,HostCall &a);
public:
    static inline thread_local std::string_view lastUnsupported{};
    Machine::Handler native = nullptr;
    void *nativeOwner = nullptr;
    Image image;
    void setMemory(MemoryCallbacks cb) {
        main.machine.memory=cb;
        if(current) current->machine.memory=cb;
    }
    bool enter() {
        if(current) return current->machine.user==this;
        // Unity creates native threads outside CreateThread. Give the Windows
        // runtime its normal notifications while the TEB and guest stack are
        // still present. DllMain removes the thread from IL2CPP's live list.
        struct NativeThread {
            std::unique_ptr<WinThread> state;
            ~NativeThread() {
                if (!state) return;
                auto &cpu = state->machine;
                auto &owner = *static_cast<WinRuntime *>(cpu.user);
                if (!cpu.call(owner.image.entry(), {owner.image.base(), 3})) {
                    guestNote("DLL_THREAD_DETACH failed");
                    owner.workerFailed = true;
                }
                WinRuntime::current = nullptr;
            }
        };
        static thread_local NativeThread attached;
        if (attached.state) return false;
        auto t = std::make_unique<WinThread>();
        if (!t->machine.attach(main.machine)) return false;
        t->start(uintptr_t(peb));
        current = t.get();
        if (!t->machine.call(image.entry(), {image.base(), 2})) {
            current = nullptr;
            return false;
        }
        attached.state = std::move(t);
        return true;
    }
    bool failed() const { return workerFailed; }
    void beforePlayerLoad() { main.machine.beforePlayerLoad(); }
    bool afterPlayerLoad() { return main.machine.afterPlayerLoad(); }
    void flushDiskCache() { main.machine.flushDiskCache(); }
    inline static thread_local WinThread *current = nullptr;
    ~WinRuntime() {
        for(auto &worker:workers) if(worker.joinable()) worker.join();
        for(auto &region:regions) if(region.own) munmap(reinterpret_cast<void *>(region.addr),region.size);
        if (current==&main) current = nullptr;
    }
    bool open(std::span<const uint8_t> snapshot, const char *directory, const char *cacheDir = nullptr) {
        if (current || !directory) return false;
        if (!image.map(snapshot, cacheDir) || image.imports!=227) {
            guestNote("map failed counts=%u:%u:%u errno=%d",image.relocations,image.imports,image.apiCount,errno);
            return false;
        }
        // Deterministic ID derived from the pinned GameAssembly.dll SHA-256 (e28041c9de2a36f8).
        static constexpr uint64_t assemblyFileId = 0xe28041c9de2a36f8ULL;
        if (!main.machine.open(cacheDir, image.base(), image.size(), 0x2bfc000, assemblyFileId)) {
            guestNote("FEX startup failed page=%ld errno=%d", sysconf(_SC_PAGESIZE),errno);
            return false;
        }
        root = directory;
        if(!image.bind([this](std::string_view module, std::string_view name) {
            if (module=="baselib.dll" && name.starts_with("?Baselib_"))
                name = name.substr(1,name.find('@')-1);
            names[importCount] = name;
            return Machine::gate(firstImport + importCount++);
        })) { guestNote("import binding failed at %zu",importCount); return false; }
        for (auto name: {"NtQueryDirectoryFile","RtlNtStatusToDosError",
                         "BCryptGenRandom","RegOpenKeyExW","RegCloseKey","RegQueryValueExW",
                         "EnumDynamicTimeZoneInformation","GetTimeZoneInformationForYear",
                         "GetDynamicTimeZoneInformationEffectiveYears"})
            names[importCount++]=name;
        regions.push_back({image.base(),image.size(),4,0x1000,0x1000000,false});
        peb[2] = image.base();
        peb[6] = uintptr_t(&peb);
        main.start(uintptr_t(peb));
        main.machine.user = this;
        main.machine.handler = host;
        current = &main;
        return true;
    }
    bool boot() {
        guestNote("Loading game runtime (base=0x%lx)", static_cast<unsigned long>(image.base()));
        if (!main.machine.call(image.entry(), {image.base(),1}) || !uint32_t(main.machine.rax)) return false;
        guestNote("DLL_PROCESS_ATTACH complete");
        return true;
    }
    void detachPrepThread() {
        if (current == &main) current = nullptr;
    }
    // Refresh host roots before entering managed code or allocating a
    // managed object. Leaf metadata lookups can retain the previous frame.
    static bool needsRoots(std::string_view api) {
        if (api == "il2cpp_gc_wbarrier_set_field") return false;
        if (api.starts_with("il2cpp_")) api.remove_prefix(7);
        return api.starts_with("runtime_") || api.starts_with("object_new") ||
               api.starts_with("string_new") || api.starts_with("array_new") ||
               api.starts_with("gc_collect") || api.starts_with("gc_start_") ||
               api.starts_with("gchandle_new") || api.starts_with("exception_") ||
               api.ends_with("_object") || api=="value_box" || api=="init" ||
               api=="init_utf16" || api=="thread_attach" || api=="gc_enable" ||
               api=="gc_alloc_fixed" || api=="thread_detach" || api=="shutdown";
    }
    bool invoke(std::string_view key,const Args &args, uintptr_t &value) {
        if (!current || current->machine.user!=this) return false;
        Machine &m = current->machine;
        if (!m.call(image.symbol(key),args,needsRoots(key))) return false;
        value = m.rax;
        return true;
    }
};

#include "winmemory.inl"
#include "winfiles.inl"
#include "winapi.inl"
} // namespace fusion64
