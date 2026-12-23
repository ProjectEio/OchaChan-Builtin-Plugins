#pragma once
#include "pfz_remill.hpp"
#include "pfz_remill.h"
#include <csetjmp>
#include <cstdlib>

namespace {
thread_local std::jmp_buf *trap;
struct Entry {
    uint32_t rva;
    void (*fn)(State &);
};
#include "entries.inc"
}

// Remill signals exceptional operations (e.g. an unsupported NaN condition)
// explicitly. Discard the call and return a failed status to the test host.
extern "C" Memory *__remill_error(State &, addr_t, Memory *) {
    if (!trap) std::abort();
    std::longjmp(*trap, 1);
}

extern "C" __attribute__((visibility("default")))
int pfz_remill_run(uint32_t rva, PfzCall *call) {
    if (!call || trap) return -1;
    const Entry *end = entries + sizeof(entries) / sizeof(entries[0]);
    auto at = std::lower_bound(entries, end, rva, [](const Entry &e, uint32_t key) { return e.rva < key; });
    if (at == end || at->rva != rva) return -2;
    State s{};
    alignas(16) uint64_t stack[512]{};
    // Return address, 32 bytes of caller home space, remaining arguments.
    auto top = stack + 481;
    constexpr uint64_t exit_pc = 0xfffffffffffffff0ULL;
    *top = exit_pc;
    std::memcpy(top + 5, call->stack, sizeof(call->stack));
    s.gpr.rsp.qword = addr_t(top);
    s.gpr.rip.qword = 0x180000000ULL + rva;
    s.gpr.rcx.qword = call->gp[0];
    s.gpr.rdx.qword = call->gp[1];
    s.gpr.r8.qword = call->gp[2];
    s.gpr.r9.qword = call->gp[3];
    for (int i = 0; i < 4; ++i) std::memcpy(&s.vec[i].xmm, call->xmm[i], 16);
    std::jmp_buf buf;
    if (setjmp(buf)) {
        trap = nullptr;
        return -3;
    }
    trap = &buf;
    at->fn(s);
    trap = nullptr;
    if (s.gpr.rip.qword != exit_pc || s.gpr.rsp.qword != addr_t(top + 1)) return -4;
    call->rax = s.gpr.rax.qword;
    std::memcpy(call->xmm0, &s.vec[0].xmm, 16);
    return 0;
}
