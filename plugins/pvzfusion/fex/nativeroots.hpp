#pragma once
#include <cstdint>
#include <cstring>
#include <pthread.h>

namespace fusion64 {

// The guest's conservative collector sees the synthetic Windows stack, but
// a managed pointer may still be live only in the calling Android player.
// Spill the host's live stack range and callee-saved registers into the
// scanned part of the current guest frame. No handle survives its owner.
struct NativeRoots {
    uintptr_t low = 0;
    uintptr_t high = 0;

    bool initialize() {
        pthread_attr_t attr;
        if (pthread_getattr_np(pthread_self(), &attr)) return false;
        void *base = nullptr;
        size_t size = 0;
        int result = pthread_attr_getstack(&attr, &base, &size);
        pthread_attr_destroy(&attr);
        if (result || !base || !size) return false;
        low = uintptr_t(base);
        high = low + size;
        return high > low;
    }

    // Nested entries already have the caller's outer frames on the Win64
    // stack. Share that snapshot and add only the intervening host frames.
    struct Scope {
        NativeRoots &roots;
        uintptr_t savedHigh;
        explicit Scope(NativeRoots &r) : roots(r), savedHigh(r.high) {}
        ~Scope() { roots.high = savedHigh; }
    };

    bool spill(uintptr_t &top, uintptr_t bottom) {
        uintptr_t sp;
        constexpr size_t spillSize = 20 * sizeof(uintptr_t);
        if (top < bottom + spillSize) return false;
        top -= spillSize;
        __asm__ volatile(
            "mov %0, sp\n"
            "stp x19, x20, [%1]\n"
            "stp x21, x22, [%1, #16]\n"
            "stp x23, x24, [%1, #32]\n"
            "stp x25, x26, [%1, #48]\n"
            "stp x27, x28, [%1, #64]\n"
            "stp x29, x30, [%1, #80]\n"
            "stp d8, d9, [%1, #96]\n"
            "stp d10, d11, [%1, #112]\n"
            "stp d12, d13, [%1, #128]\n"
            "stp d14, d15, [%1, #144]\n"
            : "=&r"(sp) : "r"(top) : "memory");
        if (sp < low || sp > high) return false;
        const size_t length = high - sp;
        const size_t bytes = (length + 15) & ~size_t(15);
        if (bytes > top - bottom) return false;
        top -= bytes;
        std::memcpy(reinterpret_cast<void *>(top), reinterpret_cast<const void *>(sp), length);
        if (bytes > length) std::memset(reinterpret_cast<void *>(top + length), 0, bytes - length);
        high = sp;
        return true;
    }
};
} // namespace fusion64
