#pragma once
#include <stdint.h>

struct alignas(16) PfzCall {
    uint64_t gp[4];      // RCX, RDX, R8, R9
    uint8_t xmm[4][16];  // Windows x64 floating arguments
    uint64_t stack[12];
    uint64_t rax;
    uint8_t xmm0[16];
};
extern "C" int pfz_remill_run(uint32_t rva, PfzCall *call);
