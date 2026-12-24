#include "image64.hpp"
#include "machine64.hpp"
#include "unity.hpp"
#include <android/log.h>
#include <cerrno>
#include <memory>

using namespace fusion64;
#define FUSION_API extern "C" __attribute__((visibility("default")))

// Only the thread which opened a guest can enter it. Never call a host
// address with the Windows ABI. Independent of player startup and DllMain.
namespace {
struct Bridge {
    Image image;
    Machine machine;
    uint32_t calls = 0;
    bool entered = false, failed = false, allocatorReady = false;
    uint64_t invoke(const char *name, uint64_t arg) {
        if (entered || failed) {
            errno = EBUSY;
            failed = true;
            return 0;
        }
        entered = true;
        bool ok = machine.call(image.symbol(name), {arg});
        entered = false;
        if (!ok || failed) {
            failed = true;
            errno = EIO;
            return 0;
        }
        ++calls;
        return machine.rax;
    }
};
thread_local Bridge *active = nullptr;
uint64_t forward(const char *symbol, uint64_t arg) {
    if (!active) { errno = ENODEV; return 0; }
    return active->invoke(symbol, arg);
}
}

// The verified snapshot belongs to the caller and is copied before return.
// This interface does not claim il2cpp_init or enable game launch.
FUSION_API int pvzfusion_guest_open(const uint8_t *verified, size_t length) {
    if (!verified || active) return 1;
    auto next = std::make_unique<Bridge>();
    if (!next->image.map({verified, length})) return 2;
    if (!next->machine.open()) return 3;
    active = next.release();
    return 0;
}
FUSION_API int pvzfusion_guest_close() {
    if (!active || active->entered) return 1;
    std::unique_ptr<Bridge> old(active);
    active = nullptr;
    return old->failed ? 2 : 0;
}

FUSION_API void il2cpp_set_memory_callbacks(MemoryCallbacks *callbacks) {
    if (player.load()) { unityCall(__func__,{uintptr_t(callbacks)}); return; }
    if (!active || !callbacks || active->entered) { errno = EINVAL; return; }
    auto table = active->machine.memoryCallbacks();
    active->machine.memory = *callbacks;
    active->invoke(__func__, uintptr_t(table.data()));
    active->allocatorReady = !active->failed;
}
FUSION_API void *il2cpp_alloc(size_t size) {
    if (player.load()) return reinterpret_cast<void *>(unityCall(__func__,{size}));
    if (!active || !active->allocatorReady) { errno = ENODEV; return nullptr; }
    return reinterpret_cast<void *>(forward(__func__, size));
}
FUSION_API void il2cpp_free(void *p) {
    if (player.load()) { unityCall(__func__,{uintptr_t(p)}); return; }
    if (!active || !active->allocatorReady) { errno = ENODEV; return; }
    forward(__func__, uintptr_t(p));
}
FUSION_API int32_t il2cpp_string_length(const void *str) {
    if (player.load() && str) return loadAt<int32_t>(uintptr_t(str),16);
    return int32_t(forward(__func__, uintptr_t(str)));
}
FUSION_API uint32_t il2cpp_array_length(const void *array) {
    if (player.load() && array) return loadAt<uint32_t>(uintptr_t(array),24);
    return uint32_t(forward(__func__, uintptr_t(array)));
}
FUSION_API uint32_t il2cpp_method_get_param_count(const void *method) {
    if (player.load() && method) {
        if (MobileAudio::owns(uintptr_t(method))) return uint32_t(unityCall(__func__,{uintptr_t(method)}));
        return loadAt<uint8_t>(uintptr_t(method),0x52);
    }
    return uint32_t(forward(__func__, uintptr_t(method)));
}

// Invoked explicitly by the Android integration test. The caller must verify
// the pinned SHA-256 over its private copy. No guest code runs on import.
FUSION_API int pvzfusion_fex_check(const uint8_t *verified, size_t length, uint32_t *out, size_t capacity) {
    if (!verified || !out || capacity != 8 + 128*8) return 1;
    std::fill_n(out, capacity, 0u);
    out[7] = sysconf(_SC_PAGESIZE);
    if (int error = pvzfusion_guest_open(verified, length)) return error;
    struct Guard { ~Guard() { pvzfusion_guest_close(); } } guard;
    auto &image = active->image;
    auto &machine = active->machine;
    out[0] = image.apiCount;
    out[1] = image.imports;
    out[2] = image.relocations;
    out[3] = image.tlsCallbacks;
    __android_log_print(ANDROID_LOG_INFO, "Fusion64", "PE32+ mapped, %u exports", out[0]);
    __android_log_print(ANDROID_LOG_INFO, "Fusion64", "FEXCore x64 initialized");
    MemoryCallbacks table{.allocate = std::malloc, .release = std::free};
    il2cpp_set_memory_callbacks(&table);
    if (!active->allocatorReady) return 4;
    auto *blob = static_cast<uint8_t *>(il2cpp_alloc(512));
    if (!blob || machine.callbacks != 1) return 5;
    std::unique_ptr<uint8_t, decltype(&std::free)> cleanup(blob, std::free);
    const auto object = uintptr_t(blob);
    std::memset(blob, 0, 512);
    // No fabricated game or Unity objects. Use storage to check the public
    // IL2CPP layout accessors and to pass controlled values to scalar methods.
    uint32_t n = 123;
    std::memcpy(blob + 16, &n, 4);
    if (il2cpp_string_length(blob) != int32_t(n)) return 6;
    std::memcpy(blob + 24, &n, 4);
    if (il2cpp_array_length(blob) != n) return 7;
    blob[0x52] = 5;
    if (il2cpp_method_get_param_count(blob) != 5) return 8;
    __android_log_print(ANDROID_LOG_INFO, "Fusion64", "Win64 exports and allocation callback returned");
    for (int i = -64; i < 64; ++i) {
        auto *v = out + 8 + (i + 64)*8;
        const int damage = i*17;
        const uint32_t status = uint32_t(i) & 3;
        const float cooldown = i / 8.f;
        const float release = i / 16.f;
        const float end = release + ((i+64)%3-1) / 8.f + 0.1f;
        std::memcpy(blob+208, &damage, 4);
        std::memcpy(blob+120, &status, 4);
        std::memcpy(blob+36, &cooldown, 4);
        if (!machine.call(image.base()+0x8c2870, {uint32_t(i)})) return 10;
        v[0] = machine.xmm0;
        if (!machine.call(image.base()+0x479700, {object})) return 11;
        v[1] = machine.xmm0;
        if (!machine.call(image.base()+0x479830, {object})) return 12;
        v[2] = machine.xmm0;
        if (!machine.call(image.base()+0x702b00, {object})) return 13;
        v[3] = uint32_t(machine.rax);
        if (!machine.call(image.base()+0x6b3ba0, {object})) return 14;
        v[4] = uint32_t(machine.rax);
        if (!machine.call(image.base()+0x73a060, {object, uint32_t(i)})) return 15;
        std::memcpy(&v[5], blob+120, 4);
        const Args timed{.rcx = object, .xmm1 = release, .xmm2 = end};
        if (!machine.call(image.base()+0x8322d0, timed)) return 16;
        v[6] = machine.xmm0;
        if (!machine.call(image.base()+0x99dfb0, timed)) return 17;
        v[7] = uint8_t(machine.rax);
        ++out[5];
    }
    il2cpp_free(cleanup.release());
    if (active->failed) return 18;
    out[4] = machine.callbacks;
    out[6] = active->calls;
    return out[4] == 2 ? 0 : 19;
}
