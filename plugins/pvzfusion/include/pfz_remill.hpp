#pragma once
// AMD64 guest semantics from the pinned Remill checkout. Only the selectors
// referenced by translated blocks need to survive in the Android image.
#include "remill/Arch/Runtime/Definitions.h"
#undef DEF_ISEL
#define DEF_ISEL(name) static constexpr auto ISEL_##name
#define __remill_state __attribute__((weak)) __remill_state
#include "lib/Arch/X86/Runtime/Instructions.cpp"
#undef __remill_state
#include <cstring>

static_assert(sizeof(addr_t) == 8 && sizeof(void *) == 8);
static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);
// Layout shared with the CPU differential test.
static_assert(sizeof(State) == 3504 && __builtin_offsetof(State, vec[1].xmm) == 80);
static_assert(__builtin_offsetof(State, gpr.rax.qword) == 2216 &&
              __builtin_offsetof(State, gpr.rcx.qword) == 2248 &&
              __builtin_offsetof(State, gpr.rdx.qword) == 2264 &&
              __builtin_offsetof(State, gpr.rsp.qword) == 2312 &&
              __builtin_offsetof(State, gpr.rip.qword) == 2472);

// Translated leaf methods use the process's native addresses. The caller
// owns all argument buffers. memcpy preserves unaligned x86 data accesses.
#define PFZ_MEMORY(width, type)                                             \
    extern "C" inline type __remill_read_memory_##width(Memory *, addr_t address) { \
        type value;                                                        \
        std::memcpy(&value, reinterpret_cast<const void *>(address), sizeof(value)); \
        return value;                                                      \
    }                                                                       \
    extern "C" inline Memory *__remill_write_memory_##width(Memory *mem, addr_t address, type value) { \
        std::memcpy(reinterpret_cast<void *>(address), &value, sizeof(value)); \
        return mem;                                                        \
    }
PFZ_MEMORY(8, uint8_t)
PFZ_MEMORY(16, uint16_t)
PFZ_MEMORY(32, uint32_t)
PFZ_MEMORY(64, uint64_t)
PFZ_MEMORY(f32, float32_t)
PFZ_MEMORY(f64, float64_t)
#undef PFZ_MEMORY

// These Remill annotations carry an already evaluated flag or comparison.
#define PFZ_FLAG(name) extern "C" inline bool __remill_flag_computation_##name(bool result, ...) { return result; }
PFZ_FLAG(zero)
PFZ_FLAG(sign)
PFZ_FLAG(carry)
PFZ_FLAG(overflow)
#undef PFZ_FLAG
#define PFZ_CMP(name) extern "C" inline bool __remill_compare_##name(bool result) { return result; }
PFZ_CMP(sle)
PFZ_CMP(slt)
PFZ_CMP(sge)
PFZ_CMP(sgt)
PFZ_CMP(ule)
PFZ_CMP(ult)
PFZ_CMP(uge)
PFZ_CMP(ugt)
PFZ_CMP(eq)
PFZ_CMP(neq)
#undef PFZ_CMP
extern "C" inline uint8_t __remill_undefined_8() {
    return __builtin_nondeterministic_value(uint8_t{});
}
