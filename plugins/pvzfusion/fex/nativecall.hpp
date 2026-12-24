#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace fusion64 {
// Unity exports scalar icalls with Windows positional slots, including
// pointers to Unity's injected structure arguments. AAPCS64 allocates
// integer and SIMD slots independently and spills overflow in source order.
struct NativeCall {
    uint64_t function=0, result=0, fpResult=0, unused=0;
    uint64_t gpr[8]{};
    uint64_t vector[8]{};
    uint64_t stack[16]{};
    void prepare(const HostCall &from, uint32_t fpMask) {
        if(!fpMask) {
            std::memcpy(gpr,from.args,sizeof(gpr));
            std::memcpy(stack,from.args+8,sizeof(stack));
            return;
        }
        unsigned gi=0, vi=0, sp=0;
        for (size_t i=0;i<24;++i) {
            const bool fp=(fpMask>>i)&1;
            const auto value=fp && i<4?from.fp[i]:from.args[i];
            if(fp && vi<8) vector[vi++]=value;
            else if(!fp && gi<8) gpr[gi++]=value;
            else if(sp<16) stack[sp++]=value;
        }
    }
};
static_assert(offsetof(NativeCall,gpr)==32 && offsetof(NativeCall,vector)==96 &&
              offsetof(NativeCall,stack)==160);

__attribute__((naked,noinline)) static void invokeNative(NativeCall *) {
    __asm__ volatile(
        "sub sp, sp, #144\n"
        "stp x19, x30, [sp, #128]\n"
        "mov x19, x0\n"
        "ldp q0, q1, [x19, #160]\n"
        "ldp q2, q3, [x19, #192]\n"
        "ldp q4, q5, [x19, #224]\n"
        "ldp q6, q7, [x19, #256]\n"
        "stp q0, q1, [sp]\n"
        "stp q2, q3, [sp, #32]\n"
        "stp q4, q5, [sp, #64]\n"
        "stp q6, q7, [sp, #96]\n"
        "ldr x16, [x19]\n"
        "ldp d0, d1, [x19, #96]\n"
        "ldp d2, d3, [x19, #112]\n"
        "ldp d4, d5, [x19, #128]\n"
        "ldp d6, d7, [x19, #144]\n"
        "ldp x0, x1, [x19, #32]\n"
        "ldp x2, x3, [x19, #48]\n"
        "ldp x4, x5, [x19, #64]\n"
        "ldp x6, x7, [x19, #80]\n"
        "blr x16\n"
        "str x0, [x19, #8]\n"
        "str d0, [x19, #16]\n"
        "ldp x19, x30, [sp, #128]\n"
        "add sp, sp, #144\n"
        "ret\n");
}
inline uint32_t fpSlots(std::string_view name) {
    struct Shape { std::string_view key; uint32_t mask; };
    static constexpr Shape shapes[]={
#include "icalls.inl"
    };
    auto *it=std::lower_bound(std::begin(shapes),std::end(shapes),name,
        [](const Shape &item,std::string_view key) { return item.key<key; });
    return it!=std::end(shapes) && it->key==name ? it->mask : 0;
}
} // namespace fusion64
