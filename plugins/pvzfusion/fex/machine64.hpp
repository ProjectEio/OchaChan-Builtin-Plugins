#pragma once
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
    decltype(FEX::DummyHandlers::CreateSignalDelegator()) signals;
    decltype(FEXCore::Context::Context::CreateNewContext(FEXCore::HostFeatures{})) context;
    FEXCore::Core::InternalThreadState *cpu = nullptr;
    State::gdt_segment segments[8]{};
    Stack stack, shadow;
    bool owned = false;
    bool syscall = false;
    // int f2 is private to this build. The guest address selects a specific
    // callback, never an arbitrary host function pointer.
    alignas(16) const uint32_t gates[8] = {
        0x0b0ff2cd, 0x0b0ff2cd, 0x0b0ff2cd, 0x0b0ff2cd,
        0x0b0ff2cd, 0x0b0ff2cd, 0x0b0ff2cd, 0x0b0ff2cd};
    uintptr_t gate(size_t n) const { return reinterpret_cast<uintptr_t>(gates+n); }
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
        if (cpu) context->DestroyThread(cpu);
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
        if (!stack.allocate(1 << 20) ||
            !shadow.allocate(FEXCore::Core::InternalThreadState::CALLRET_STACK_SIZE)) return false;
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
        if (!context->InitCore()) return false;
        cpu = context->CreateThread();
        if (!cpu) return false;
        cpu->CallRetStackBase = shadow.data;
        auto &s = cpu->CurrentFrame->State;
        s.segment_arrays[0] = s.segment_arrays[1] = segments;
        segments[6].L = 1;
        s.cs_idx = 0x33;
        return true;
    }

    MemoryCallbacks memory{};
    std::array<uint64_t, 7> memoryCallbacks() const {
        return {gate(1), gate(2), gate(3), gate(4), gate(5), gate(6), gate(7)};
    }
    bool dispatch(State &s) {
        const auto x = s.gregs[1], y = s.gregs[2], z = s.gregs[8];
        auto *p = reinterpret_cast<void *>(x);
        auto &r = s.gregs[0];
        if (s.rip == gate(1) && memory.allocate) r = uintptr_t(memory.allocate(x));
        else if (s.rip == gate(2) && memory.allocateAligned) r = uintptr_t(memory.allocateAligned(x,y));
        else if (s.rip == gate(3) && memory.release) memory.release(p);
        else if (s.rip == gate(4) && memory.releaseAligned) memory.releaseAligned(p);
        else if (s.rip == gate(5) && memory.allocateZeroed) r = uintptr_t(memory.allocateZeroed(x,y));
        else if (s.rip == gate(6) && memory.resize) r = uintptr_t(memory.resize(p,y));
        else if (s.rip == gate(7) && memory.resizeAligned) r = uintptr_t(memory.resizeAligned(p,y,z));
        else return false;
        return true;
    }
    bool call(uintptr_t fn, const Args &a = {}) {
        if (!cpu || !fn || syscall) return false;
        auto &s = cpu->CurrentFrame->State;
        // Space for the return address and Win64's compulsory home area.
        auto *sp = reinterpret_cast<uint64_t *>(stack.data + stack.size) - 5;
        sp[0] = gate(0);
        s.gregs[4] = uintptr_t(sp);
        s.gregs[1] = a.rcx;
        s.gregs[2] = a.rdx;
        s.gregs[8] = a.r8;
        s.gregs[9] = a.r9;
        __uint128_t fp[State::NUM_XMMS] = {
            std::bit_cast<uint32_t>(a.xmm0), std::bit_cast<uint32_t>(a.xmm1),
            std::bit_cast<uint32_t>(a.xmm2), std::bit_cast<uint32_t>(a.xmm3)};
        context->SetXMMRegistersFromState(cpu, fp, nullptr);
        s.callret_sp = uintptr_t(shadow.data) + shadow.size / 2;
        std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
        s.rip = fn;
        for (unsigned transitions = 0; transitions < 16; ++transitions) {
            context->ExecuteThread(cpu);
            if (syscall) return false;
            if (s.rip == gate(0)) {
                if (s.gregs[4] != uintptr_t(sp+1)) return false;
                rax = s.gregs[0];
                context->ReconstructXMMRegisters(cpu, fp, nullptr);
                xmm0 = uint32_t(fp[0]);
                return true;
            }
            // Follow the guest return address after servicing a callback.
            const auto rsp = s.gregs[4];
            if (rsp < uintptr_t(stack.data) || rsp > uintptr_t(sp) || rsp % 8) return false;
            if (!dispatch(s)) return false;
            ++callbacks;
            std::memcpy(&s.rip, reinterpret_cast<const void *>(rsp), 8);
            s.gregs[4] += 8;
        }
        return false;
    }
};
} // namespace fusion64
