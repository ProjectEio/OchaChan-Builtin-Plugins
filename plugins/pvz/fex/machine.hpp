#pragma once
#include "image.hpp"
#include "strings90.hpp"
#include <FEXCore/Config/Config.h>
#include <FEXCore/Core/Context.h>
#include <FEXCore/Core/HostFeatures.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/Utils/Threads.h>
#include <CommonTools/DummyHandlers.h>
#include <pthread.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <asm/hwcap.h>
#endif

namespace pvzfex {
using Word = uint32_t;
using State = FEXCore::Core::CPUState;
enum Call : Word {
#define IMPORT(dll, name, count) name,
#include "imports.inc"
#undef IMPORT
#define STRING_OP(op, n, name, a, w) StringA##op,
#include "msvc90.inc"
#undef STRING_OP
#define STRING_OP(op, n, name, a, w) StringW##op,
#include "msvc90.inc"
#undef STRING_OP
    Release,
    CreateSurface,
    SetCooperativeLevel,
    SetDisplayMode,
    Blt,
    Lock,
    Unlock,
    SurfaceDesc,
    PixelFormat,
    IsLost,
    Restore,
    SurfaceCaps,
    Attached,
    Flip,
    FastBlt,
    SurfaceDC,
    ReleaseDC2,
    GetBltStatus,
    GetFlipStatus,
    SetClipper,
    SetColorKey,
    SurfaceAddRef,
    DDCaps,
    GetMode,
    RestoreDisplayMode,
    WaitVBlank,
    GetFrequency,
    DDAddRef,
    DDQuery,
    SurfaceQuery,
    CreateClipper,
    ClipHwnd,
    ClipGetHwnd,
    VBlankStatus,
    ScanLine,
    DD7Query,
    DD7SetDisplayMode,
    DD7GetAvailableVidMem,
    DD7TestCooperativeLevel,
    DD7GetDeviceIdentifier,
    DD7RestoreAllSurfaces,
    D3D7Query,
    D3D7AddRef,
    D3D7Release,
    D3D7EnumDevices,
    D3D7CreateDevice,
    D3D7CreateVertexBuffer,
    D3D7EnumZBufferFormats,
    D3D7EvictManagedTextures,
    D3DDevQuery,
    D3DDevAddRef,
    D3DDevRelease,
    D3DDevGetCaps,
    D3DDevEnumTextureFormats,
    D3DDevBeginScene,
    D3DDevEndScene,
    D3DDevGetDirect3D,
    D3DDevSetRenderTarget,
    D3DDevGetRenderTarget,
    D3DDevClear,
    D3DDevSetTransform,
    D3DDevGetTransform,
    D3DDevSetViewport,
    D3DDevGetViewport,
    D3DDevSetRenderState,
    D3DDevGetRenderState,
    D3DDevDrawPrimitive,
    D3DDevDrawIndexedPrimitive,
    D3DDevGetTexture,
    D3DDevSetTexture,
    D3DDevGetTextureStageState,
    D3DDevSetTextureStageState,
    D3DDevValidateDevice,
    D3DDevSetClipStatus,
    D3DDevGetClipStatus,
    D3DDevSetMaterial,
    D3DDevSetLight,
    D3DDevLightEnable,
    D3DDevLoad,
    D3DDevPreLoad,
    D3D8Query,
    D3D8AddRef,
    D3D8Release,
    D3D8GetAdapterCount,
    D3D8GetAdapterIdentifier,
    D3D8Stub,
    DllReturn,
    Unsupported,
    Count
};
static_assert(std::size(Image::api) == Release);
constexpr Word argumentCount[] = {
#define IMPORT(dll, name, count) count,
#include "imports.inc"
#undef IMPORT
#define STRING_OP(op, n, name, a, w) n,
#include "msvc90.inc"
#undef STRING_OP
#define STRING_OP(op, n, name, a, w) n,
#include "msvc90.inc"
#undef STRING_OP
    1, 4, 3, 4, 6, 5, 2, 2, 2, 1, 1, 2, 3, 3, 6, 2, 2, 2, 2,
    2, 3, 1, 3, 2, 1, 3, 2, 1, 3, 3, 4, 3, 2, 2, 2,
    // DD7 (6)
    3, 6, 4, 1, 3, 1,
    // D3D7 (8)
    3, 1, 1, 3, 4, 4, 4, 1,
    // D3DDev (31)
    3, 1, 1, 2, 3, 1, 1, 2, 3, 2, 7, 3, 3, 2, 2, 3, 3, 6, 8, 3, 3, 4, 4, 2, 2, 2, 2, 3, 3, 6, 2,
    // D3D8 (6)
    3, 1, 1, 1, 4, 0,
    // DllReturn, Unsupported
    0, 0};
static_assert(sizeof(argumentCount) / sizeof(Word) == Count);
constexpr bool yields(Call c) {
    return c == ResumeThread || c == CreateProcessA || c == ExitThread || c == WaitForSingleObject ||
           c == MsgWaitForMultipleObjects || c == _exit || c == ExitProcess || c == GetMessageA ||
           c == Sleep || c == Flip || c == FastBlt || c == Blt || c == Unlock || c == Unsupported;
}

// This is a translator for trusted programs, not a memory sandbox. Never
// replace an existing mapping. Guest instructions are read as data by FEX.
struct Machine : FEX::DummyHandlers::DummySyscallHandler {
    static constexpr Word width = 800, height = 600;
    static constexpr Word heapSize = 192u << 20;
    Word heapBase = 0;
    static constexpr Word stackSize = 1 << 20, pixelsSize = width * height * 4;
    static inline std::atomic_flag active = ATOMIC_FLAG_INIT;
    Word base = 0, bytes = 0, gates = 0, surface = 0, dd = 0, dd7 = 0, d3d7 = 0, d3dDev7 = 0, d3d8 = 0, pixels = 0;
    State::gdt_segment gdt[32]{};
    decltype(FEX::DummyHandlers::CreateSignalDelegator()) signals;
    decltype(FEXCore::Context::Context::CreateNewContext(FEXCore::HostFeatures{})) ctx;
    FEXCore::Core::InternalThreadState *cpu = nullptr;
    static constexpr auto shadowSize = FEXCore::Core::InternalThreadState::CALLRET_STACK_SIZE;
    void *shadow = MAP_FAILED;
    bool owned = false, error = false, ended = false;

    ~Machine() override {
        if (cpu)
            ctx->DestroyThread(cpu);
        if (shadow != MAP_FAILED)
            munmap(shadow, shadowSize + 8192);
        ctx.reset();
        signals.reset();
        if (heapBase)
            munmap(reinterpret_cast<void *>(uintptr_t(heapBase)), heapSize);
        if (base && owned)
            munmap(reinterpret_cast<void *>(uintptr_t(base)), capacity);
        if (owned) {
            FEXCore::Config::Shutdown();
            active.clear();
        }
    }
    uintptr_t threadShadow(size_t slot) const {
        return uintptr_t(cpu->CallRetStackBase) + shadowSize / 4 + slot * 0x30000;
    }
    void activateTeb(Word p) { State::SetGDTBase(&gdt[7], p); }
    Word remaining(Word p) const {
        if (p >= base && p - base < bytes)
            return bytes - (p - base);
        if (heapBase && p >= heapBase && p - heapBase < heapSize)
            return heapSize - (p - heapBase);
        return 0;
    }
    bool valid(Word p, size_t n) const { return remaining(p) >= std::max<size_t>(1, n); }
    void *address(Word p, size_t n) {
        if (valid(p, n))
            return reinterpret_cast<void *>(uintptr_t(p));
        error = true;
        return nullptr;
    }
    Word read(Word p) {
        Word value = 0;
        if (auto *src = address(p, 4))
            std::memcpy(&value, src, 4);
        return value;
    }
    void write(Word p, Word value) {
        if (auto *dst = address(p, 4))
            std::memcpy(dst, &value, 4);
    }
    Word gate(Call c) const { return gates + 4 * c; }
    Call operation(const State &s) const {
        auto n = s.rip - gates;
        return n < Count * 4 && n % 4 == 0 ? Call(n / 4) : Unsupported;
    }

    std::vector<std::string> missing;
    std::vector<Resource> resources;
    Word teb = 0;
    static constexpr char guestPath[] = "C:\\PlantsVsZombies.exe";
    std::string failure;
    std::string data;
    std::string save;
    Word imageLen = 0;
    FEXCore::ExecutableFileInfo execInfo{};
    std::vector<Image::Module> gameModules;
    size_t moduleIndex = 0;
    std::optional<FEXCore::ExecutableFileSectionInfo>
    LookupExecutableFileSection(FEXCore::Core::InternalThreadState *, uint64_t GuestAddr) override {
        if (base && imageLen && GuestAddr >= base && GuestAddr < uint64_t(base) + imageLen)
            return FEXCore::ExecutableFileSectionInfo{execInfo, base, base, uint64_t(base) + imageLen};
        return std::nullopt;
    }
    struct PosixThread final : FEXCore::Threads::Thread {
        pthread_t handle{};
        bool active = false;
        explicit PosixThread(FEXCore::Threads::ThreadFunc fn, void *arg, const char *name) {
            if (pthread_create(&handle, nullptr, fn, arg) == 0) {
                active = true;
                if (name)
                    pthread_setname_np(handle, name);
            }
        }
        bool joinable() override { return active; }
        bool join(void **ret) override {
            if (!active)
                return false;
            active = false;
            return pthread_join(handle, ret) == 0;
        }
        bool detach() override {
            if (!active)
                return false;
            active = false;
            return pthread_detach(handle) == 0;
        }
        bool IsSelf() override { return active && pthread_equal(handle, pthread_self()) != 0; }
        ~PosixThread() override {
            if (active)
                pthread_join(handle, nullptr);
        }
    };
    static void registerThreads() {
        static const FEXCore::Threads::Pointers ptrs{
            .CreateThread = [](FEXCore::Threads::ThreadFunc fn, void *arg, FEXCore::Threads::Flags,
                               const char *name) -> fextl::unique_ptr<FEXCore::Threads::Thread> {
                return fextl::make_unique<PosixThread>(fn, arg, name);
            },
            .CleanupAfterFork = [] {},
        };
        FEXCore::Threads::Thread::SetInternalPointers(ptrs);
    }
    void startModule(State &s) {
        auto &mod = gameModules[moduleIndex++];
        Word sp = s.gregs[4] - 16;
        write(sp, gate(DllReturn));
        write(sp + 4, mod.address);
        write(sp + 8, 1);
        write(sp + 12, 0);
        s.gregs[4] = sp;
        s.rip = mod.init;
        s.callret_sp -= 16;
        std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
    }
    // Both PE files may require 0x400000. Swap the two small images only
    // at a host yield. Heaps, FEX contexts and thread stacks stay independent.
    // The launcher owns the range for the entire lifetime of its child.
    Word capacity = 0;
    std::vector<unsigned char> parked;
    std::string moduleName = guestPath, commandLine = guestPath;
    bool park() {
        if (!parked.empty() || !base)
            return false;
        auto p = reinterpret_cast<unsigned char *>(uintptr_t(base));
        if (mprotect(p, bytes, PROT_READ | PROT_WRITE))
            return false;
        parked.assign(p, p + bytes);
        return true;
    }
    bool unpark() {
        if (parked.size() != bytes || !base)
            return false;
        std::memcpy(reinterpret_cast<void *>(uintptr_t(base)), parked.data(), bytes);
        parked.clear();
        return !mprotect(address(gates, 0xa000), 0xa000, PROT_READ);
    }
    bool load(FILE *f, Machine *parent = nullptr) {
        Image image;
        if (!image.load(f) || !image.gameLibraries(data))
            return false;
        struct {
            Word start, entry, length;
        } h{image.base, image.entry, Word(image.bytes.size())};
        if (h.start < 0x10000 || h.start % 65536 || h.start >= 0x70000000 || h.length > (64u << 20) ||
            h.entry < 4096 || h.entry >= h.length || sysconf(_SC_PAGESIZE) != 4096 ||
            commandLine.size() > 1023 || (!parent && active.test_and_set()))
            return false;
        gameModules = std::move(image.modules);
        missing = std::move(image.missing);
        resources = std::move(image.resources);
        if (!parent) {
            owned = true;
            registerThreads();
            FEXCore::Config::Initialize();
            FEXCore::Config::Load();
            FEXCore::Config::Set(FEXCore::Config::CONFIG_IS64BIT_MODE, "0");
            // PvZ's water mesh and sprite transforms run through x87. Let the
            // ARM64 JIT emit FP64 arithmetic instead of calling SoftFloat for
            // each extended-precision operation. This option affects FEX's
            // code cache key and must be set before creating either context.
            const char *extended = std::getenv("OCHA_PVZ_X87_80");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_X87REDUCEDPRECISION,
                                 extended && *extended && *extended != '0' ? "0" : "1");
            // Cooperative guest threads never execute in parallel. Ordinary x86
            // loads may be unaligned, including across ARM acquire-load boundaries.
            FEXCore::Config::Set(FEXCore::Config::CONFIG_TSOENABLED, "0");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_VECTORTSOENABLED, "0");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_MEMCPYSETTSOENABLED, "0");
            FEXCore::Config::Set(FEXCore::Config::CONFIG_HALFBARRIERTSOENABLED, "0");
            if (!save.empty()) {
                std::error_code ec;
                std::string cacheDir = save + "/fex-cache/";
                std::filesystem::create_directories(cacheDir, ec);
                const char *nc = std::getenv("OCHA_NO_DISKCACHE");
                if (!ec && (!nc || !*nc)) {
                    FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHE, "1");
                    FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEPATH, cacheDir);
                    FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEANONCACHING, "1");
                    FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEFILEMAPPING, "0");
                    FEXCore::Config::Set(FEXCore::Config::CONFIG_DISKCACHEPRUNESTALEENTRIES, "1");
                }
            }
        }
        Word rounded = (h.length + 4095) & ~4095u;
        bytes = rounded + 0x10000 + pixelsSize + stackSize;
        void *block = nullptr;
        if (parent) {
            if (!parent->owned || parent->base != h.start || bytes > parent->capacity || !parent->park())
                return false;
            block = reinterpret_cast<void *>(uintptr_t(h.start));
            std::memset(block, 0, bytes);
        } else {
            capacity = gameModules.empty() ? bytes : std::max(bytes, 16u << 20);
            block = mmap(reinterpret_cast<void *>(uintptr_t(h.start)), capacity, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (block == MAP_FAILED)
                return false;
            if (uintptr_t(block) != h.start) {
                munmap(block, capacity);
                return false;
            }
        }
        base = h.start;
        imageLen = h.length;
        {
            // Stable 64-bit content hash for FEX DiskCache lookup bucket.
            uint64_t hash = 14695981039346656037ull;
            auto mix = [&](uint64_t v) {
                hash ^= v;
                hash *= 1099511628211ull;
            };
            mix(h.start);
            mix(h.entry);
            mix(h.length);
            for (unsigned char b : image.bytes)
                mix(b);
            execInfo.FileId = hash;
            execInfo.Filename = moduleName.c_str();
            execInfo.MappedSize = h.length;
        }
        // ART may reserve addresses between the image and a large heap.
        // Use hints only, and release any mapping above the guest address limit.
        for (uintptr_t hint : {0x20000000u, 0x40000000u, 0x60000000u, 0x80000000u, 0xa0000000u}) {
            void *arena = mmap(reinterpret_cast<void *>(hint), heapSize, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (arena == MAP_FAILED)
                continue;
            if (uintptr_t(arena) >= 65536 && uintptr_t(arena) <= 0xc0000000u - heapSize) {
                heapBase = Word(uintptr_t(arena));
                break;
            }
            munmap(arena, heapSize);
        }
        if (!heapBase) {
            failure = "Guest heap unavailable";
            return false;
        }
        std::memcpy(block, image.bytes.data(), h.length);
        gates = base + rounded;
        teb = gates + 0xa000;
        std::memcpy(address(teb + 0x2000, commandLine.size() + 1), commandLine.c_str(),
                    commandLine.size() + 1);
        write(teb + 0x3020, teb + 0x2000);
        pixels = gates + 0x10000;
        for (Word id = 0; id < Count; ++id)
            write(gate(Call(id)), yields(Call(id)) ? 0x0b0ff2cd : 0x0b0ff1cd);
        for (auto [off, id] : image.bindings) {
            if (off < 4096 || off > h.length - 4)
                return false;
            if (id < Release)
                write(base + off, gate(Call(id)));
            else {
                Word idx = id - 0x80000000u;
                if (idx >= missing.size())
                    return false;
                if (missing[idx].starts_with("msvcp90!?npos@?$basic_string@")) {
                    write(teb + 0x3028, ~0u);
                    write(base + off, teb + 0x3028);
                    continue;
                }
                // CRT data exports are addresses of variables, never call gates.
                if (missing[idx] == "msvcr90!_acmdln" || missing[idx] == "msvcr90!_adjust_fdiv") {
                    write(base + off, teb + (missing[idx] == "msvcr90!_acmdln" ? 0x3020 : 0x3024));
                    continue;
                }
                Word unmapped = gates + 4096 + idx * 4;
                write(unmapped, 0x0b0ff2cd);
                write(base + off, unmapped);
            }
        }
        // IDirectDraw and IDirectDrawSurface use the original 32-bit COM slots.
        static_assert(Count * 4 <= 4096);
        dd = gates + 0x9000;
        dd7 = gates + 0x9200;
        surface = gates + 0x9400;
        Word clipper = gates + 0x9800;
        d3d7 = gates + 0x9a00;
        d3dDev7 = gates + 0x9b00;
        d3d8 = gates + 0x9d00;
        for (Word object : {dd, dd7, surface, clipper, d3d7, d3dDev7, d3d8}) {
            write(object, object + 4);
            for (int i = 0; i < (object == d3dDev7 ? 52 : 40); ++i)
                write(object + 4 + 4 * i, gate(Unsupported));
            write(object + 4 + 4 * 2, gate(Release));
        }
        write(surface + 4 + 4 * 22, gate(SurfaceDesc));
        write(surface + 4 + 4 * 21, gate(PixelFormat));
        write(surface + 4 + 4 * 24, gate(IsLost));
        write(surface + 4 + 4 * 27, gate(Restore));
        write(surface + 4 + 4 * 14, gate(SurfaceCaps));
        write(surface + 4 + 4 * 12, gate(Attached));
        write(surface + 4 + 4 * 11, gate(Flip));
        write(surface + 4 + 4 * 7, gate(FastBlt));
        write(surface + 4 + 4 * 17, gate(SurfaceDC));
        write(surface + 4 + 4 * 26, gate(ReleaseDC2));
        write(surface + 4 + 4 * 13, gate(GetBltStatus));
        write(surface + 4 + 4 * 18, gate(GetFlipStatus));
        write(surface + 4 + 4 * 28, gate(SetClipper));
        write(surface + 4 + 4 * 29, gate(SetColorKey));
        write(surface + 4 + 4 * 1, gate(SurfaceAddRef));
        for (Word dObj : {dd, dd7}) {
            write(dObj + 4 + 4 * 11, gate(DDCaps));
            write(dObj + 4 + 4 * 12, gate(GetMode));
            write(dObj + 4 + 4 * 19, gate(RestoreDisplayMode));
            write(dObj + 4 + 4 * 22, gate(WaitVBlank));
            write(dObj + 4 + 4 * 15, gate(GetFrequency));
            write(dObj + 4 + 4 * 1, gate(DDAddRef));
            write(dObj + 4 + 4 * 0, gate(dObj == dd7 ? DD7Query : DDQuery));
            write(dObj + 4 + 4 * 4, gate(CreateClipper));
            write(dObj + 4 + 4 * 17, gate(VBlankStatus));
            write(dObj + 4 + 4 * 16, gate(ScanLine));
            write(dObj + 4 + 4 * 6, gate(CreateSurface));
            write(dObj + 4 + 4 * 20, gate(SetCooperativeLevel));
            write(dObj + 4 + 4 * 21, gate(dObj == dd7 ? DD7SetDisplayMode : SetDisplayMode));
        }
        write(dd7 + 4 + 4 * 23, gate(DD7GetAvailableVidMem));
        write(dd7 + 4 + 4 * 25, gate(DD7RestoreAllSurfaces));
        write(dd7 + 4 + 4 * 26, gate(DD7TestCooperativeLevel));
        write(dd7 + 4 + 4 * 27, gate(DD7GetDeviceIdentifier));
        write(surface + 4 + 4 * 0, gate(SurfaceQuery));
        write(clipper + 4 + 4 * 8, gate(ClipHwnd));
        write(clipper + 4 + 4 * 4, gate(ClipGetHwnd));
        write(surface + 4 + 4 * 5, gate(Blt));
        write(surface + 4 + 4 * 25, gate(Lock));
        write(surface + 4 + 4 * 32, gate(Unlock));
        // IDirect3D7
        write(d3d7 + 4 + 4 * 0, gate(D3D7Query));
        write(d3d7 + 4 + 4 * 1, gate(D3D7AddRef));
        write(d3d7 + 4 + 4 * 2, gate(D3D7Release));
        write(d3d7 + 4 + 4 * 3, gate(D3D7EnumDevices));
        write(d3d7 + 4 + 4 * 4, gate(D3D7CreateDevice));
        write(d3d7 + 4 + 4 * 5, gate(D3D7CreateVertexBuffer));
        write(d3d7 + 4 + 4 * 6, gate(D3D7EnumZBufferFormats));
        write(d3d7 + 4 + 4 * 7, gate(D3D7EvictManagedTextures));
        // IDirect3DDevice7
        write(d3dDev7 + 4 + 4 * 0, gate(D3DDevQuery));
        write(d3dDev7 + 4 + 4 * 1, gate(D3DDevAddRef));
        write(d3dDev7 + 4 + 4 * 2, gate(D3DDevRelease));
        write(d3dDev7 + 4 + 4 * 3, gate(D3DDevGetCaps));
        write(d3dDev7 + 4 + 4 * 4, gate(D3DDevEnumTextureFormats));
        write(d3dDev7 + 4 + 4 * 5, gate(D3DDevBeginScene));
        write(d3dDev7 + 4 + 4 * 6, gate(D3DDevEndScene));
        write(d3dDev7 + 4 + 4 * 7, gate(D3DDevGetDirect3D));
        write(d3dDev7 + 4 + 4 * 8, gate(D3DDevSetRenderTarget));
        write(d3dDev7 + 4 + 4 * 9, gate(D3DDevGetRenderTarget));
        write(d3dDev7 + 4 + 4 * 10, gate(D3DDevClear));
        write(d3dDev7 + 4 + 4 * 11, gate(D3DDevSetTransform));
        write(d3dDev7 + 4 + 4 * 12, gate(D3DDevGetTransform));
        write(d3dDev7 + 4 + 4 * 13, gate(D3DDevSetViewport));
        write(d3dDev7 + 4 + 4 * 14, gate(D3DDevSetTransform));
        write(d3dDev7 + 4 + 4 * 15, gate(D3DDevGetViewport));
        write(d3dDev7 + 4 + 4 * 16, gate(D3DDevSetMaterial));
        write(d3dDev7 + 4 + 4 * 18, gate(D3DDevSetLight));
        write(d3dDev7 + 4 + 4 * 20, gate(D3DDevSetRenderState));
        write(d3dDev7 + 4 + 4 * 21, gate(D3DDevGetRenderState));
        write(d3dDev7 + 4 + 4 * 24, gate(D3DDevPreLoad));
        write(d3dDev7 + 4 + 4 * 25, gate(D3DDevDrawPrimitive));
        write(d3dDev7 + 4 + 4 * 26, gate(D3DDevDrawIndexedPrimitive));
        write(d3dDev7 + 4 + 4 * 27, gate(D3DDevSetClipStatus));
        write(d3dDev7 + 4 + 4 * 28, gate(D3DDevGetClipStatus));
        write(d3dDev7 + 4 + 4 * 34, gate(D3DDevGetTexture));
        write(d3dDev7 + 4 + 4 * 35, gate(D3DDevSetTexture));
        write(d3dDev7 + 4 + 4 * 36, gate(D3DDevGetTextureStageState));
        write(d3dDev7 + 4 + 4 * 37, gate(D3DDevSetTextureStageState));
        write(d3dDev7 + 4 + 4 * 38, gate(D3DDevValidateDevice));
        write(d3dDev7 + 4 + 4 * 43, gate(D3DDevLoad));
        write(d3dDev7 + 4 + 4 * 44, gate(D3DDevLightEnable));
        // IDirect3D8 (adapter info query)
        write(d3d8 + 4 + 4 * 0, gate(D3D8Query));
        write(d3d8 + 4 + 4 * 1, gate(D3D8AddRef));
        write(d3d8 + 4 + 4 * 2, gate(D3D8Release));
        write(d3d8 + 4 + 4 * 4, gate(D3D8GetAdapterCount));
        write(d3d8 + 4 + 4 * 5, gate(D3D8GetAdapterIdentifier));
        if (mprotect(address(gates, 0xa000), 0xa000, PROT_READ))
            return false;

        FEXCore::HostFeatures features{};
        features.DCacheLineLog2 = 4;
#if FEX_HAS_PRESERVE_ALL_ATTR
        features.SupportsPreserveAllABI = true;
#endif
#if defined(__aarch64__)
        const unsigned long hwcap = getauxval(AT_HWCAP);
        const unsigned long hwcap2 = getauxval(AT_HWCAP2);
        features.SupportsAES = (hwcap & HWCAP_AES) != 0;
        features.SupportsCRC = (hwcap & HWCAP_CRC32) != 0;
        features.SupportsSHA = (hwcap & (HWCAP_SHA1 | HWCAP_SHA2)) == (HWCAP_SHA1 | HWCAP_SHA2);
        features.SupportsAtomics = (hwcap & HWCAP_ATOMICS) != 0;
        features.SupportsPMULL_128Bit = (hwcap & HWCAP_PMULL) != 0;
        features.SupportsRCPC = (hwcap & HWCAP_LRCPC) != 0;
        features.SupportsFlagM = (hwcap & HWCAP_FLAGM) != 0;
        features.SupportsFCMA = (hwcap & HWCAP_FCMA) != 0;
        features.SupportsDotProd = (hwcap & HWCAP_ASIMDDP) != 0;
#ifdef HWCAP2_FLAGM2
        features.SupportsFlagM2 = (hwcap2 & HWCAP2_FLAGM2) != 0;
#endif
#ifdef HWCAP2_FRINT
        features.SupportsFRINTTS = (hwcap2 & HWCAP2_FRINT) != 0;
#endif
#ifdef HWCAP2_I8MM
        features.SupportsI8MM = (hwcap2 & HWCAP2_I8MM) != 0;
#endif
#ifdef HWCAP2_BF16
        features.SupportsBF16 = (hwcap2 & HWCAP2_BF16) != 0;
#endif
#ifdef HWCAP2_CSSC
        features.SupportsCSSC = (hwcap2 & HWCAP2_CSSC) != 0;
#endif
        uint64_t ctr = 0;
        asm volatile("mrs %0, ctr_el0" : "=r"(ctr));
        if (auto line = uint32_t((ctr >> 16) & 0xf))
            features.DCacheLineLog2 = line;
#endif
        features.ProcessPID = getpid();
        features.CPUMIDRs.push_back(0);
        signals = FEX::DummyHandlers::CreateSignalDelegator();
        ctx = FEXCore::Context::Context::CreateNewContext(features);
        ctx->SetSignalDelegator(signals.get());
        ctx->SetSyscallHandler(this);
        if (!ctx->InitCore())
            return false;
        cpu = ctx->CreateThread();
        if (!cpu)
            return false;
        auto &s = cpu->CurrentFrame->State;
        // The Linux frontend normally owns FEX's return prediction stack.
        // Our host supplies it, with a guard page at both ends.
        shadow = mmap(nullptr, shadowSize + 8192, PROT_NONE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
        if (shadow == MAP_FAILED)
            return false;
        cpu->CallRetStackBase = static_cast<char *>(shadow) + 4096;
        if (mprotect(cpu->CallRetStackBase, shadowSize, PROT_READ | PROT_WRITE))
            return false;
        s.callret_sp = uintptr_t(cpu->CallRetStackBase) + shadowSize / 4;
        s.segment_arrays[0] = s.segment_arrays[1] = gdt;
        s.cs_idx = 0x23;
        gdt[4].D = 1;
        // 32-bit thread-local data, stack bounds and the process image base.
        s.fs_idx = 0x3b;
        s.fs_cached = teb;
        State::SetGDTBase(&gdt[7], teb);
        write(teb, ~0u);
        write(teb + 4, base + bytes);
        write(teb + 8, base + bytes - stackSize);
        write(teb + 0x18, teb);
        write(teb + 0x30, teb + 4096);
        write(teb + 4096 + 8, base);
        s.gregs[4] = base + bytes - 20;
        write(s.gregs[4], gate(ExitProcess));
        s.rip = base + h.entry;
        if (!gameModules.empty()) {
            write(s.gregs[4] - 4, s.rip);
            s.gregs[4] -= 4;
            startModule(s);
        }
        return true;
    }

    virtual void service(State &, Call) = 0;
    void HandleSyscall(FEXCore::Core::CpuStateFrame *f) final {
        auto &s = f->State;
        auto c = operation(s);
        if (yields(c))
            error = true;
        else
            service(s, c);
        if (error)
            s.rip = gate(Unsupported);
    }
    void resume() {
        if (ended || error || !cpu)
            return;
        ctx->ExecuteThread(cpu);
        auto &s = cpu->CurrentFrame->State;
        Call c = operation(s);
        if (!yields(c) || c == Unsupported) {
            auto index = (s.rip - gates - 4096) / 4;
            if (failure.empty()) {
                if (index < missing.size())
                    failure = "缺少接口 " + missing[index];
                else {
                    char detail[128];
                    Word sp = s.gregs[4];
                    Word ret = valid(sp, 4) ? read(sp) : 0;
                    Word obj = valid(sp + 4, 4) ? read(sp + 4) : 0;
                    std::snprintf(detail, sizeof(detail),
                                  "未支持的运行时调用 c=%u rip=0x%x ret=0x%x obj=0x%x (gates=0x%x)",
                                  unsigned(c), Word(s.rip), ret, obj, gates);
                    failure = detail;
                }
            }
            if (index < missing.size() && missing[index] == "kernel32!UnhandledExceptionFilter" &&
                valid(s.gregs[4] + 4, 4)) {
                Word ep = read(s.gregs[4] + 4);
                if (valid(ep, 4) && valid(read(ep), 16)) {
                    Word er = read(ep);
                    char detail[96];
                    std::snprintf(detail, sizeof(detail), " code=0x%08x addr=0x%08x",
                                  read(er), read(er + 12));
                    failure += detail;
                }
            }
            if (index < missing.size() && missing[index] == "kernel32!RaiseException" &&
                valid(s.gregs[4], 20)) {
                char detail[80];
                std::snprintf(detail, sizeof(detail), " code=0x%08x flags=%u argc=%u", read(s.gregs[4] + 4),
                              read(s.gregs[4] + 8), read(s.gregs[4] + 12));
                failure += detail;
            }
            error = true;
        }
        if (!error)
            service(s, c);
    }
};
} // namespace pvzfex
