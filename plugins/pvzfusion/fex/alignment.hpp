#pragma once

#include <FEXCore/Core/Context.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/Utils/ArchHelpers/Arm64.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <sys/ucontext.h>

namespace fusion64 {

// FEX generates acquire/release accesses with patch slots. Physical ARM64
// CPUs can fault on unaligned operands even when the Android emulator does
// not. Keep x86 memory ordering and let FEX repair just the faulting site.
class AlignmentHandler {
    using Thread = FEXCore::Core::InternalThreadState;
    static_assert(std::atomic<Thread *>::is_always_lock_free);
    static inline thread_local constinit std::atomic<Thread *> running{nullptr};
    static inline struct sigaction previous{};
    bool installed = false;

    static void onBus(int sig, siginfo_t *info, void *opaque) {
        const int savedErrno = errno;
        if (sig == SIGBUS && info && info->si_code == BUS_ADRALN && opaque) {
            auto &regs = static_cast<ucontext_t *>(opaque)->uc_mcontext;
            auto *thread = running.load(std::memory_order_relaxed);
            if (thread && thread->CTX->IsAddressInCodeBuffer(thread, regs.pc)) {
                using namespace FEXCore::ArchHelpers::Arm64;
                auto offset = HandleUnalignedAccess(thread, UnalignedHandlerType::HalfBarrier,
                                                     regs.pc, reinterpret_cast<uint64_t *>(regs.regs));
                if (offset.has_value()) {
                    // A backpatched load retries at +0. A store may rewind to
                    // its barrier. Other atomics can advance by several ops.
                    regs.pc += *offset;
                    errno = savedErrno;
                    return;
                }
            }
        }
        errno = savedErrno;
        // Preserve Android / Unity diagnostics for every unrelated fault.
        if (previous.sa_handler == SIG_IGN) return;
        if (previous.sa_handler == SIG_DFL) {
            sigaction(sig, &previous, nullptr);
            raise(sig);
        } else if (previous.sa_flags & SA_SIGINFO) {
            previous.sa_sigaction(sig, info, opaque);
        } else {
            previous.sa_handler(sig);
        }
    }

public:
    // Only the owning Machine installs this, after acquiring its process
    // lock. Worker threads publish their own CPU only while inside FEX.
    bool install() {
        struct sigaction action{};
        if (sigaction(SIGBUS, nullptr, &action)) return false;
        if ((action.sa_flags & SA_SIGINFO) && action.sa_sigaction == onBus) return false;
        previous = action;
        action.sa_sigaction = onBus;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | (previous.sa_flags & SA_RESTART);
        installed = sigaction(SIGBUS, &action, nullptr) == 0;
        return installed;
    }
    void restore() {
        if (!installed) return;
        struct sigaction action{};
        if (!sigaction(SIGBUS, nullptr, &action) && (action.sa_flags & SA_SIGINFO) &&
            action.sa_sigaction == onBus) sigaction(SIGBUS, &previous, nullptr);
        installed = false;
    }
    static void execute(Thread *thread) {
        Thread *outer = running.exchange(thread, std::memory_order_relaxed);
        thread->CTX->ExecuteThread(thread);
        running.store(outer, std::memory_order_relaxed);
    }
};

} // namespace fusion64
