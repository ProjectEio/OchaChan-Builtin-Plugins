#pragma once
#include "alignment.hpp"
#include "hostfeatures.hpp"
#include "nativeroots.hpp"
#include <FEXCore/Config/Config.h>
#include <FEXCore/Core/Context.h>
#include <FEXCore/Core/DiskCacheFileMapper.h>
#include <FEXCore/Core/HostFeatures.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/Utils/Threads.h>
#include <CommonTools/DummyHandlers.h>
#include <android/log.h>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <span>
#include <string>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

namespace fusion64 {

class Worker final : public FEXCore::Threads::Thread {
    pthread_t thread{};
    bool started;
public:
    Worker(FEXCore::Threads::ThreadFunc fn, void *arg) : started(!pthread_create(&thread, nullptr, fn, arg)) {}
    bool joinable() override { return started; }
    bool join(void **out) override {
        if (!started || pthread_join(thread, out)) return false;
        started = false;
        return true;
    }
    bool detach() override {
        if (!started || pthread_detach(thread)) return false;
        started = false;
        return true;
    }
    bool IsSelf() override { return started && pthread_equal(thread, pthread_self()); }
    ~Worker() override { if (started) join(nullptr); }
};

// FEX translates in the caller's address space. Only validated, trusted
// guest images may be used. These guard pages protect the two stacks only.
struct Stack {
    uint8_t *data = nullptr;
    size_t size = 0;
    static constexpr size_t page = 4096;
    bool allocate(size_t n) {
        void *p = mmap(nullptr, n + 2*page, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) return false;
        data = static_cast<uint8_t *>(p) + page;
        size = n;
        return !mprotect(data, size, PROT_READ | PROT_WRITE);
    }
    ~Stack() { if (data) munmap(data - page, size + 2*page); }
};

struct Args {
    // Win64 has four positional register slots. Floating point arguments use
    // the XMM register at the same position rather than a separate counter.
    uint64_t rcx = 0, rdx = 0, r8 = 0, r9 = 0;
    float xmm0 = 0, xmm1 = 0, xmm2 = 0, xmm3 = 0;
    std::span<const uint64_t> more{};
};

struct HostCall {
    uint64_t args[24]{};
    uintptr_t caller = 0;
    uint64_t result = 0;
    uint64_t fp[4]{};
    uint64_t fpResult = 0;
    __uint128_t *vectors = nullptr;
    struct Transfer {
        uint64_t rip=0, registers[16]{};
        size_t discarded=0;
    };
    Transfer *resume=nullptr;
    uint64_t operator[](size_t n) const { return args[n]; }
    template<class T> T *ptr(size_t n) const { return reinterpret_cast<T *>(args[n]); }
};

struct MemoryCallbacks {
    void *(*allocate)(size_t);
    void *(*allocateAligned)(size_t, size_t);
    void (*release)(void *);
    void (*releaseAligned)(void *);
    void *(*allocateZeroed)(size_t, size_t);
    void *(*resize)(void *, size_t);
    void *(*resizeAligned)(void *, size_t, size_t);
};

class Machine final : public FEX::DummyHandlers::DummySyscallHandler {
    using State = FEXCore::Core::CPUState;
    static inline std::atomic_flag busy = ATOMIC_FLAG_INIT;
    AlignmentHandler alignment;
    decltype(FEX::DummyHandlers::CreateSignalDelegator()) signals;
    decltype(FEXCore::Context::Context::CreateNewContext(FEXCore::HostFeatures{})) context;
    FEXCore::Context::Context *engine = nullptr;
    FEXCore::Core::InternalThreadState *cpu = nullptr;
    FEXCore::ExecutableFileInfo imageFileInfo{};
    uintptr_t imageBase = 0;
    size_t imageExecSize = 0;
    // Only reentrant calls need a saved register file. Keep one per used
    // depth, so that e.g. repeated getters during Update do not allocate.
    std::array<std::unique_ptr<State>,64> savedFrames{};
    unsigned depth = 0;
    State::gdt_segment segments[8]{};
    Stack stack, shadow;
    NativeRoots roots;
    uintptr_t lastSnapshot = 0;
    uintptr_t activeCallSp = 0;
    std::unique_lock<std::mutex> *activeGuard = nullptr;
    bool owned = false;
    bool syscall = false;
    bool trampolineFailed = false;
    static inline thread_local Machine *activeMachine = nullptr;
    // int f2 is private to this build. The guest address selects a specific
    // callback, never an arbitrary host function pointer.
    alignas(64) static inline constexpr auto gates = [] {
        std::array<uint32_t, 16384> values{};
        values.fill(0x0b0ff2cd);
        return values;
    }();
public:
    static uintptr_t gate(size_t n) {
        return n < gates.size() ? reinterpret_cast<uintptr_t>(gates.data()+n) : 0;
    }
    // A guest thread can be stopped for IL2CPP collection only while FEX
    // has materialized the register file. OS waits are host calls and do
    // not hold this lock. The token outlives duplicate Windows handles.
    struct Safepoint {
        std::mutex execution;
        std::condition_variable ready;
        Machine *machine=nullptr;
        uint32_t suspended=0;
        auto resume() {
            std::unique_lock guard(execution);
            ready.wait(guard,[this]{return suspended==0;});
            return guard;
        }
    };
    std::shared_ptr<Safepoint> token=std::make_shared<Safepoint>();
    using Handler = bool (*)(void *, size_t, HostCall &);
    Handler handler = nullptr;
    void *user = nullptr;
    State *state() { return cpu ? &cpu->CurrentFrame->State : nullptr; }
    uintptr_t stackLow() const { return uintptr_t(stack.data); }
    uintptr_t stackHigh() const { return stackLow()+stack.size; }
private:
    static void *diskCacheFileMapper(FEXCore::File::File::FileHandleType handle, uint64_t mapSize) {
        if (!mapSize) return nullptr;
        int mapFD = dup(handle);
        if (mapFD < 0) return nullptr;
        void *result = mmap(nullptr, mapSize, PROT_READ, MAP_SHARED | MAP_NORESERVE, mapFD, 0);
        close(mapFD);
        return result == MAP_FAILED ? nullptr : result;
    }
    void HandleSyscall(FEXCore::Core::CpuStateFrame *frame) override {
        syscall = true;
        frame->State.rip = gate(0);
    }
    FEXCore::HLE::ExecutableRangeInfo QueryGuestExecutableRange(
        FEXCore::Core::InternalThreadState *, uint64_t address) override {
        if (imageBase && address >= imageBase && address < imageBase + imageExecSize) {
            return {imageBase, imageExecSize, false};
        }
        return {0, UINT64_MAX, true};
    }
    std::optional<FEXCore::ExecutableFileSectionInfo> LookupExecutableFileSection(
        FEXCore::Core::InternalThreadState *, uint64_t address) override {
        if (imageBase && address >= imageBase + 0x1000 && address < imageBase + imageExecSize) {
            return FEXCore::ExecutableFileSectionInfo{
                imageFileInfo, imageBase, imageBase + 0x1000, imageBase + imageExecSize};
        }
        return std::nullopt;
    }

public:
    uint64_t rax = 0;
    uint32_t xmm0 = 0;
    uint32_t callbacks = 0;
    Machine() = default;
    Machine(const Machine &) = delete;
    Machine &operator=(const Machine &) = delete;
    ~Machine() override {
        auto guard=token->resume();
        token->machine=nullptr;
        if (owned) alignment.restore();
        if (cpu) engine->DestroyThread(cpu);
        context.reset();
        signals.reset();
        if (owned) {
            FEXCore::Config::Shutdown();
            busy.clear();
        }
    }
    bool open(const char *cacheDir = nullptr, uintptr_t guestBase = 0,
              size_t guestSize = 0, size_t guestExecSize = 0, uint64_t guestFileId = 0) {
        if (owned || sysconf(_SC_PAGESIZE) != Stack::page || busy.test_and_set()) return false;
        owned = true;
        imageBase = guestBase;
        imageExecSize = guestExecSize;
        if (guestBase && guestExecSize && guestFileId) {
            imageFileInfo.FileId = guestFileId;
            imageFileInfo.Filename = "GameAssembly.dll";
            imageFileInfo.MappedSize = guestSize;
        }
        static const FEXCore::Threads::Pointers threads{
            .CreateThread = [](FEXCore::Threads::ThreadFunc fn, void *arg, FEXCore::Threads::Flags,
                               const char *) -> fextl::unique_ptr<FEXCore::Threads::Thread> {
                return fextl::make_unique<Worker>(fn, arg);
            },
            .CleanupAfterFork = [] {},
        };
        FEXCore::Threads::Thread::SetInternalPointers(threads);
        FEXCore::Config::Initialize();
        FEXCore::Config::Load();
        FEXCore::Config::Set(FEXCore::Config::CONFIG_IS64BIT_MODE, "1");
        // Completely disable TSO emulation, x87 80-bit SoftFloat, telemetry, and SMC tracking.
        FEXCore::Config::Set(FEXCore::Config::CONFIG_TSOENABLED, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_VECTORTSOENABLED, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_MEMCPYSETTSOENABLED, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_HALFBARRIERTSOENABLED, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_VOLATILEMETADATA, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_STRICTINPROCESSSPLITLOCKS, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_X87REDUCEDPRECISION, "1");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_DISABLETELEMETRY, "1");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_SMCCHECKS, "0");
        // Keep full L1 and L2 lookup caches enabled for fast block dispatch.
        FEXCore::Config::Set(FEXCore::Config::CONFIG_DISABLEL2CACHE, "0");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_DYNAMICL1CACHE, "0");
        const bool diskCacheEnabled = cacheDir && cacheDir[0] != '\0';
        if (diskCacheEnabled) {
            std::string path(cacheDir);
            if (path.back() != '/') path.push_back('/');
            FEXCore::DiskCache::SetFileMapper(diskCacheFileMapper);
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHE, "1");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEPATH, path);
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEFILEMAPPING, "1");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEANONCACHING, "0");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEMAXFILESIZE, "268435456");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEPRUNESTALEENTRIES, "0");
        }
        FEXCore::HostFeatures features = detectHostFeatures();
        __android_log_print(
            ANDROID_LOG_INFO, "Fusion64",
            "HostFeatures: cores=%zu midr=0x%x lse=%d rcpc=%d lrcpc2=%d flagm=%d/%d afp=%d rpres=%d frint=%d aes=%d crc=%d sha=%d dp=%d i8mm=%d rng=%d clzero=%d fexc=%d cache=%d",
            features.CPUMIDRs.size(),
            features.CPUMIDRs.empty() ? 0u : features.CPUMIDRs[0],
            features.SupportsAtomics, features.SupportsRCPC, features.SupportsTSOImm9,
            features.SupportsFlagM, features.SupportsFlagM2, features.SupportsAFP,
            features.SupportsRPRES, features.SupportsFRINTTS, features.SupportsAES,
            features.SupportsCRC, features.SupportsSHA, features.SupportsDotProd,
            features.SupportsI8MM, features.SupportsRAND, features.SupportsCLZERO,
            features.SupportsFloatExceptions, diskCacheEnabled ? 1 : 0);
        signals = FEX::DummyHandlers::CreateSignalDelegator();
        context = FEXCore::Context::Context::CreateNewContext(features);
        if (!signals || !context) return false;
        context->SetSignalDelegator(signals.get());
        context->SetSyscallHandler(this);
        if (!context->InitCore() || !alignment.install()) return false;
        engine = context.get();
        if (diskCacheEnabled) {
            __android_log_print(ANDROID_LOG_INFO, "Fusion64",
                "DiskCache ready: loaded=%zu entries path=%s",
                engine->GetDiskCacheEntryCount(), cacheDir);
        }
        return start();
    }
    void flushDiskCache() {
        if (owned && engine) {
            engine->FlushDiskCache();
            __android_log_print(ANDROID_LOG_INFO, "Fusion64",
                "DiskCache flushed: entries=%zu", engine->GetDiskCacheEntryCount());
        }
    }
    void beforePlayerLoad() { if (owned) alignment.restore(); }
    bool afterPlayerLoad() { return owned && alignment.install(); }
    bool attach(Machine &parent) {
        if (engine || !parent.engine) return false;
        engine = parent.engine;
        handler = parent.handler;
        user = parent.user;
        memory = parent.memory;
        return start();
    }
private:
    bool start() {
        if (!roots.initialize() || !stack.allocate(4 << 20) ||
            !shadow.allocate(FEXCore::Core::InternalThreadState::CALLRET_STACK_SIZE)) return false;
        cpu = engine->CreateThread();
        if (!cpu) return false;
        cpu->CallRetStackBase = shadow.data;
        auto &s = cpu->CurrentFrame->State;
        cpu->CurrentFrame->OchaTrampoline = reinterpret_cast<uint64_t>(&Machine::trampoline);
        s.segment_arrays[0] = s.segment_arrays[1] = segments;
        segments[6].L = 1;
        s.cs_idx = 0x33;
        s.gregs[4] = stackHigh()-16;
        token->machine=this;
        return true;
    }

public:
    MemoryCallbacks memory{};
    std::array<uint64_t, 7> memoryCallbacks() const {
        return {gate(1), gate(2), gate(3), gate(4), gate(5), gate(6), gate(7)};
    }
    static uint64_t trampoline(void *framePtr) {
        Machine *self = activeMachine;
        if (__builtin_expect(!self || !framePtr || self->syscall, 0)) return 0;
        auto *frame = static_cast<FEXCore::Core::CpuStateFrame *>(framePtr);
        auto &s = frame->State;
        if (__builtin_expect(s.rip == gate(0), 0)) return 0;
        const auto rsp = s.gregs[4];
        if (__builtin_expect(rsp < uintptr_t(self->stack.data) || rsp > self->activeCallSp || (rsp % 8), 0)) return 0;
        // Release safepoint while running host code, then re-acquire before returning to JIT.
        auto *savedGuard = self->activeGuard;
        self->activeGuard = nullptr;
        if (savedGuard && savedGuard->owns_lock()) savedGuard->unlock();
        bool transferred = false;
        const bool ok = self->dispatchBody(s, transferred);
        auto nextGuard = self->token->resume();
        if (savedGuard) *savedGuard = std::move(nextGuard);
        self->activeGuard = savedGuard;
        if (__builtin_expect(!ok, 0)) {
            self->trampolineFailed = true;
            return 0;
        }
        if (__builtin_expect(transferred, 0)) return 1;
        ++self->callbacks;
        std::memcpy(&s.rip, reinterpret_cast<const void *>(rsp), 8);
        s.gregs[4] += 8;
        s.callret_sp += 16;
        return 1;
    }
    bool dispatchBody(State &s, bool &transferred) {
        const auto x = s.gregs[1], y = s.gregs[2], z = s.gregs[8];
        auto *p = reinterpret_cast<void *>(x);
        uint64_t r = 0;
        if (s.rip == gate(1) && memory.allocate) r = uintptr_t(memory.allocate(x));
        else if (s.rip == gate(2) && memory.allocateAligned) r = uintptr_t(memory.allocateAligned(x,y));
        else if (s.rip == gate(3) && memory.release) memory.release(p);
        else if (s.rip == gate(4) && memory.releaseAligned) memory.releaseAligned(p);
        else if (s.rip == gate(5) && memory.allocateZeroed) r = uintptr_t(memory.allocateZeroed(x,y));
        else if (s.rip == gate(6) && memory.resize) r = uintptr_t(memory.resize(p,y));
        else if (s.rip == gate(7) && memory.resizeAligned) r = uintptr_t(memory.resizeAligned(p,y,z));
        else if (handler && s.rip >= gate(8) && s.rip <= gate(gates.size()-1) && !(s.rip % 4)) {
            const size_t gateId = (s.rip - gate(0)) / 4;
            HostCall h{{x, y, z, s.gregs[9]}};
            const auto rsp = s.gregs[4];
            std::memcpy(&h.caller, reinterpret_cast<const void *>(rsp), 8);
            if (rsp+40 < stackHigh())
                std::memcpy(h.args+4, reinterpret_cast<const void *>(rsp+40),
                            std::min<size_t>(20*8, stackHigh()-rsp-40));
            static_assert(sizeof(s.xmm.sse.data)==State::NUM_XMMS*sizeof(__uint128_t));
            for (size_t i=0;i<4;++i) h.fp[i]=s.xmm.sse.data[i][0];
            HostCall::Transfer resume;
            h.resume=&resume;
            __uint128_t fp[State::NUM_XMMS];
            h.vectors=fp;
            if(!handler(user, gateId, h)) return false;
            if(__builtin_expect(resume.rip != 0, 0)) {
                s.rip=resume.rip;
                s.callret_sp+=16*resume.discarded;
                std::memcpy(s.gregs,resume.registers,sizeof(resume.registers));
                if(h.vectors) std::memcpy(s.xmm.sse.data,h.vectors,sizeof(s.xmm.sse.data));
                transferred=true;
                return true;
            }
            r = h.result;
            s.xmm.sse.data[0][0]=h.fpResult;
            s.xmm.sse.data[0][1]=0;
        } else {
            return false;
        }
        s.gregs[0]=r;
        return true;
    }
    bool dispatch(State &s, std::unique_lock<std::mutex> &guard, bool &transferred) {
        guard.unlock();
        bool ok = dispatchBody(s, transferred);
        guard = token->resume();
        return ok;
    }
    bool call(uintptr_t fn, const Args &a = {}, bool collect = false) {
        if (!cpu || !fn || syscall || depth >= savedFrames.size() || a.more.size() > 12) return false;
        auto guard=token->resume();
        auto &s = cpu->CurrentFrame->State;
        auto top = depth ? ((s.gregs[4] - 256) & ~uint64_t(15)) : stackHigh();
        if (top < stackLow()+4096 || top > stackHigh()) return false;
        struct Restore {
            State &state;
            uint64_t &retSpSlot;
            uint64_t savedRetSp;
            unsigned &depth;
            State *saved;
            ~Restore() {
                retSpSlot = savedRetSp;
                --depth;
                if (saved) std::memcpy(&state, saved, sizeof(state));
            }
        } restore{s, cpu->CurrentFrame->ReturningStackLocation, cpu->CurrentFrame->ReturningStackLocation, depth, {}};
        if (depth++) {
            // A managed object may be live only in a nonvolatile register
            // while Unity re-enters the VM. Include that register file in
            // the suspended guest's conservative stack scan.
            static_assert(sizeof(s.gregs)<=256);
            std::memcpy(reinterpret_cast<void *>(top),s.gregs,sizeof(s.gregs));
            auto &saved=savedFrames[depth-2];
            if(!saved) saved=std::make_unique<State>();
            restore.saved=saved.get();
            std::memcpy(restore.saved, &s, sizeof(s));
        }
        NativeRoots::Scope scope(roots);
        if (collect) {
            if (!roots.spill(top, stackLow() + 4096)) return false;
            if (!restore.saved) lastSnapshot = top;
        } else if (!restore.saved && lastSnapshot) {
            top = lastSnapshot;
        }
        auto *sp = reinterpret_cast<uint64_t *>(top) - 17;
        std::copy(a.more.begin(), a.more.end(), sp+5);
        sp[0] = gate(0);
        s.gregs[4] = uintptr_t(sp);
        s.gregs[1] = a.rcx;
        s.gregs[2] = a.rdx;
        s.gregs[8] = a.r8;
        s.gregs[9] = a.r9;
        std::memset(s.xmm.sse.data, 0, 4 * sizeof(s.xmm.sse.data[0]));
        s.xmm.sse.data[0][0]=std::bit_cast<uint32_t>(a.xmm0);
        s.xmm.sse.data[1][0]=std::bit_cast<uint32_t>(a.xmm1);
        s.xmm.sse.data[2][0]=std::bit_cast<uint32_t>(a.xmm2);
        s.xmm.sse.data[3][0]=std::bit_cast<uint32_t>(a.xmm3);
        // Nested guest entries keep the outer return stack intact.
        s.callret_sp = restore.saved ? restore.saved->callret_sp - 32 :
                       uintptr_t(shadow.data) + shadow.size / 2;
        std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
        s.rip = fn;
        struct ActiveScope {
            Machine *&slot;
            Machine *prev;
            uintptr_t &spSlot;
            uintptr_t prevSp;
            std::unique_lock<std::mutex> *&guardSlot;
            std::unique_lock<std::mutex> *prevGuard;
            ~ActiveScope() { slot = prev; spSlot = prevSp; guardSlot = prevGuard; }
        } activeScope{activeMachine, activeMachine, activeCallSp, activeCallSp, activeGuard, activeGuard};
        activeMachine = this;
        activeCallSp = uintptr_t(sp);
        activeGuard = &guard;
        trampolineFailed = false;
        for (;;) {
            AlignmentHandler::execute(cpu);
            if (syscall || trampolineFailed) return false;
            if (s.rip == gate(0)) {
                if (s.gregs[4] != uintptr_t(sp+1)) return false;
                rax = s.gregs[0];
                xmm0 = uint32_t(s.xmm.sse.data[0][0]);
                return true;
            }
            // Follow the guest return address after servicing a callback.
            const auto rsp = s.gregs[4];
            if (rsp < uintptr_t(stack.data) || rsp > uintptr_t(sp) || rsp % 8) return false;
            bool transferred=false;
            if (!dispatch(s,guard,transferred)) return false;
            if (transferred) continue;
            ++callbacks;
            std::memcpy(&s.rip, reinterpret_cast<const void *>(rsp), 8);
            s.gregs[4] += 8;
            // A callback returns in host code, bypassing FEX's x86 RET.
            // Consume the corresponding pair on the return prediction stack.
            s.callret_sp += 16;
        }
        return false;
    }
};
} // namespace fusion64
