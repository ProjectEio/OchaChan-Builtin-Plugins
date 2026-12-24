#pragma once
#include "alignment.hpp"
#include "nativeroots.hpp"
#include <FEXCore/Config/Config.h>
#include <FEXCore/Core/Context.h>
#include <FEXCore/Core/HostFeatures.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/Utils/Threads.h>
#include <CommonTools/DummyHandlers.h>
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
    // Only reentrant calls need a saved register file. Keep one per used
    // depth, so that e.g. repeated getters during Update do not allocate.
    std::array<std::unique_ptr<State>,64> savedFrames{};
    unsigned depth = 0;
    State::gdt_segment segments[8]{};
    Stack stack, shadow;
    NativeRoots roots;
    uintptr_t lastSnapshot = 0;
    bool owned = false;
    bool syscall = false;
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
    void HandleSyscall(FEXCore::Core::CpuStateFrame *frame) override {
        syscall = true;
        frame->State.rip = gate(0);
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
    bool open() {
        if (owned || sysconf(_SC_PAGESIZE) != Stack::page || busy.test_and_set()) return false;
        owned = true;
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
        FEXCore::HostFeatures features{};
        features.DCacheLineLog2 = 4;
        features.ProcessPID = getpid();
        features.CPUMIDRs.push_back(0);
#if FEX_HAS_PRESERVE_ALL_ATTR
        features.SupportsPreserveAllABI = true;
#endif
        signals = FEX::DummyHandlers::CreateSignalDelegator();
        context = FEXCore::Context::Context::CreateNewContext(features);
        if (!signals || !context) return false;
        context->SetSignalDelegator(signals.get());
        context->SetSyscallHandler(this);
        if (!context->InitCore() || !alignment.install()) return false;
        engine = context.get();
        return start();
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
    bool dispatch(State &s,std::unique_lock<std::mutex> &guard, bool &transferred) {
        const auto x = s.gregs[1], y = s.gregs[2], z = s.gregs[8];
        auto *p = reinterpret_cast<void *>(x);
        uint64_t r = 0;
        guard.unlock();
        if (s.rip == gate(1) && memory.allocate) r = uintptr_t(memory.allocate(x));
        else if (s.rip == gate(2) && memory.allocateAligned) r = uintptr_t(memory.allocateAligned(x,y));
        else if (s.rip == gate(3) && memory.release) memory.release(p);
        else if (s.rip == gate(4) && memory.releaseAligned) memory.releaseAligned(p);
        else if (s.rip == gate(5) && memory.allocateZeroed) r = uintptr_t(memory.allocateZeroed(x,y));
        else if (s.rip == gate(6) && memory.resize) r = uintptr_t(memory.resize(p,y));
        else if (s.rip == gate(7) && memory.resizeAligned) r = uintptr_t(memory.resizeAligned(p,y,z));
        else if (handler && s.rip >= gate(8) && s.rip <= gate(gates.size()-1) && !(s.rip % 4)) {
            HostCall h{{x, y, z, s.gregs[9]}};
            const auto rsp = s.gregs[4];
            std::memcpy(&h.caller, reinterpret_cast<const void *>(rsp), 8);
            if (rsp+40 < stackHigh())
                std::memcpy(h.args+4, reinterpret_cast<const void *>(rsp+40),
                            std::min<size_t>(20*8, stackHigh()-rsp-40));
            // FEX's low-only register API uses the SSE layout here. Only
            // exception unwinding needs a separate copy of the other slots.
            static_assert(sizeof(s.xmm.sse.data)==State::NUM_XMMS*sizeof(__uint128_t));
            for (size_t i=0;i<4;++i) h.fp[i]=s.xmm.sse.data[i][0];
            HostCall::Transfer resume;
            h.resume=&resume;
            __uint128_t fp[State::NUM_XMMS];
            h.vectors=fp;
            bool ok=handler(user, (s.rip - gate(0))/4, h);
            guard=token->resume();
            if(!ok) return false;
            if(resume.rip) {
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
            guard=token->resume();
            return false;
        }
        if(!guard.owns_lock()) guard=token->resume();
        s.gregs[0]=r;
        return true;
    }
    bool call(uintptr_t fn, const Args &a = {}, bool collect = false) {
        if (!cpu || !fn || syscall || depth >= savedFrames.size() || a.more.size() > 12) return false;
        auto guard=token->resume();
        auto &s = cpu->CurrentFrame->State;
        auto top = depth ? ((s.gregs[4] - 256) & ~uint64_t(15)) : stackHigh();
        if (top < stackLow()+4096 || top > stackHigh()) return false;
        struct Restore {
            State &state;
            unsigned &depth;
            State *saved;
            ~Restore() {
                --depth;
                if (saved) std::memcpy(&state, saved, sizeof(state));
            }
        } restore{s, depth, {}};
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
        std::memset(s.xmm.sse.data,0,sizeof(s.xmm.sse.data));
        s.xmm.sse.data[0][0]=std::bit_cast<uint32_t>(a.xmm0);
        s.xmm.sse.data[1][0]=std::bit_cast<uint32_t>(a.xmm1);
        s.xmm.sse.data[2][0]=std::bit_cast<uint32_t>(a.xmm2);
        s.xmm.sse.data[3][0]=std::bit_cast<uint32_t>(a.xmm3);
        // Nested guest entries keep the outer return stack intact.
        s.callret_sp = restore.saved ? restore.saved->callret_sp - 32 :
                       uintptr_t(shadow.data) + shadow.size / 2;
        std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
        s.rip = fn;
        for (;;) {
            AlignmentHandler::execute(cpu);
            if (syscall) return false;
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
