#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <sys/mman.h>
#include <unistd.h>

namespace fusion64 {

// PE32+ view of the verified 4.2 GameAssembly. Guest code is read as data.
// The Android linker never sees this image and the loader never invokes
// DllMain, TLS callbacks or an unresolved Windows import during mapping.
class Image {
    using Bytes = std::span<const uint8_t>;
    static bool fits(Bytes b, size_t at, size_t n) {
        return at <= b.size() && n <= b.size() - at;
    }
    template<class T = uint32_t> static T read(Bytes b, size_t at) {
        T result{};
        if (fits(b, at, sizeof(T))) std::memcpy(&result, b.data() + at, sizeof(T));
        return result;
    }
    std::span<uint8_t> memory;
    uint32_t exports = 0;
    uint32_t exportBytes = 0;
    static constexpr uint64_t preferred = 0x180000000ull;
    static constexpr size_t imageSize = 65515520;

    bool relocate(size_t pos, size_t length) {
        if (!length || !fits(memory, pos, length)) return false;
        const auto end = pos + length;
        while (pos < end) {
            if (end - pos < 8) return false;
            const size_t page = read(memory, pos);
            const size_t n = read(memory, pos + 4);
            if (n < 8 || n % 4 || n > end - pos || page % 4096) return false;
            for (size_t i = pos + 8; i < pos + n; i += 2) {
                const auto item = read<uint16_t>(memory, i);
                if (!(item >> 12)) continue;
                const auto offset = page + (item & 4095);
                if (item >> 12 != 10 || !fits(memory, offset, 8)) return false;
                const uint64_t adjusted = read<uint64_t>(memory, offset) + base() - preferred;
                std::memcpy(memory.data() + offset, &adjusted, 8);
                ++relocations;
            }
            pos += n;
        }
        return relocations != 0;
    }

    std::string_view text(uint32_t rva) const {
        if (!rva || rva >= memory.size()) return {};
        const auto *p = reinterpret_cast<const char *>(memory.data() + rva);
        const auto *end = static_cast<const char *>(std::memchr(p, 0, std::min<size_t>(memory.size()-rva, 512)));
        return end ? std::string_view(p, end-p) : std::string_view{};
    }

    static std::string_view ordinal(std::string_view module, uint16_t index) {
        if (module=="OLEAUT32.dll") {
            switch (index) {
            case 4: return "SysAllocStringLen";
            case 6: return "SysFreeString";
            case 7: return "SysStringLen";
            case 15: return "SafeArrayCreate";
            case 16: return "SafeArrayDestroy";
            case 17: return "SafeArrayGetDim";
            case 19: return "SafeArrayGetUBound";
            case 20: return "SafeArrayGetLBound";
            case 23: return "SafeArrayAccessData";
            case 24: return "SafeArrayUnaccessData";
            case 77: return "SafeArrayGetVartype";
            }
        } else if (module=="WS2_32.dll") {
            constexpr std::string_view baseNames[] = {
                "", "accept", "bind", "closesocket", "connect", "getpeername","getsockname",
                "getsockopt","htonl","htons","ioctlsocket","inet_addr","inet_ntoa","listen",
                "ntohl","ntohs","","recvfrom","select","send","","setsockopt","shutdown","socket"};
            if (index<24) return baseNames[index];
            switch (index) {
            case 51: return "gethostbyaddr";
            case 57: return "gethostname";
            case 111: return "WSAGetLastError";
            case 115: return "WSAStartup";
            case 116: return "WSACleanup";
            case 151: return "__WSAFDIsSet";
            }
        }
        return {};
    }
    size_t importDirectory = 0, importSize = 0;
    template<class F> bool scanImports(size_t rva, size_t n, F bind) {
        unsigned count = 0;
        if (!fits(memory, rva, n) || n % 20) return false;
        for (size_t i = rva; i < rva + n; i += 20) {
            size_t thunk = read(memory, i);
            const auto name = read(memory, i + 12);
            size_t slot = read(memory, i + 16);
            if (!name && !thunk && !slot) {
                if (i + 20 != rva + n || (imports && imports != count)) return false;
                imports = count;
                return true;
            }
            if (text(name).empty() || !slot || !thunk) return false;
            for (;; thunk += 8, slot += 8) {
                if (!fits(memory, thunk, 8) || !fits(memory, slot, 8)) return false;
                const auto target = read<uint64_t>(memory, thunk);
                if (!target) break;
                if (!(target>>63) && target >= memory.size()) return false;
                auto key = target>>63 ? ordinal(text(name),uint16_t(target)) : text(uint32_t(target)+2);
                if (key.empty() || slot < 0x2bfc000 || ++count > 4096) return false;
                if (!bind(text(name), key, memory.data()+slot)) return false;
            }
        }
        return false;
    }

    template<class F> bool visit(F visitor) const {
        if (exportBytes < 40 || !fits(memory, exports, exportBytes)) return false;
        const auto count = read(memory, exports + 20), names = read(memory, exports + 24);
        const auto functions = read(memory, exports + 28), strings = read(memory, exports + 32);
        const auto ordinals = read(memory, exports + 36);
        if (!count || names > count || count > 4096 || !fits(memory, functions, count * 4) ||
            !fits(memory, strings, names * 4) || !fits(memory, ordinals, names * 2)) return false;
        for (uint32_t i = 0; i < names; ++i) {
            auto name = text(read(memory, strings + i * 4));
            const auto ordinal = read<uint16_t>(memory, ordinals + i * 2);
            if (name.empty() || ordinal >= count) return false;
            if (!name.starts_with("il2cpp_")) continue;
            const auto rva = read(memory, functions + ordinal * 4);
            if (rva < 0x1000 || rva >= 0x2bfc000) return false;
            visitor(name, rva);
        }
        return true;
    }

public:
    uint32_t relocations = 0, apiCount = 0, imports = 0, tlsCallbacks = 0;
    std::span<const uint8_t> exceptions;
    Image() = default;
    Image(const Image &) = delete;
    Image &operator=(const Image &) = delete;
    ~Image() { if (!memory.empty()) munmap(memory.data(), memory.size()); }
    uintptr_t base() const { return reinterpret_cast<uintptr_t>(memory.data()); }
    size_t size() const { return memory.size(); }
    uintptr_t entry() const { return base() + 0x3c4560; }
    template<class F> bool bind(F resolver) {
        return scanImports(importDirectory, importSize, [&](auto module, auto name, auto slot) {
            const uintptr_t address = resolver(module, name);
            if (!address) return false;
            std::memcpy(slot, &address, sizeof(address));
            return true;
        });
    }
    template<class F> bool forEachExport(F visitor) const { return visit(visitor); }
    uintptr_t symbol(std::string_view key) const {
        uintptr_t result = 0;
        if (!visit([&](auto name, uint32_t rva) { if (key == name) result = base() + rva; })) return 0;
        return result;
    }
    bool map(Bytes file) {
        if (!memory.empty() || file.size() != 62642176 || read<uint16_t>(file, 0) != 0x5a4d) return false;
        const size_t pe = read(file, 60);
        const size_t opt = pe + 24, dir = opt + 112;
        if (read(file, pe) != 0x4550 || read<uint16_t>(file, pe+4) != 0x8664 ||
            read<uint16_t>(file, pe+6) != 6 || read<uint16_t>(file, pe+20) != 240 ||
            read<uint16_t>(file, opt) != 0x20b || read<uint64_t>(file, opt+24) != preferred ||
            read(file, opt+56) != imageSize || read(file, opt+60) != 1024 ||
            read(file, opt+108) != 16 || opt+240+6*40 > 1024) return false;
        void *data = mmap(nullptr, imageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (data == MAP_FAILED) return false;
        memory = {static_cast<uint8_t *>(data), imageSize};
        std::memcpy(data, file.data(), 1024);
        size_t last = 4096;
        for (unsigned i = 0; i < 6; ++i) {
            const size_t s = opt + 240 + i*40;
            const size_t rva = read(file, s+12), raw = read(file, s+20), length = read(file, s+16);
            const auto size = std::max<size_t>(read(file, s+8), length);
            if (rva < last || rva % 4096 || !fits(file, raw, length) || !fits(memory, rva, size)) return false;
            std::memcpy(memory.data()+rva, file.data()+raw, length);
            last = rva + size;
        }
        const auto pdata=read(file,dir+24), pdataSize=read(file,dir+28);
        if(pdataSize%12 || !fits(memory,pdata,pdataSize)) return false;
        exceptions=memory.subspan(pdata,pdataSize);
        importDirectory = read(file, dir+8);
        importSize = read(file, dir+12);
        if (read(file, opt+16) != 0x3c4560 ||
            !relocate(read(file, dir+40), read(file, dir+44)) ||
            !scanImports(importDirectory, importSize, [](auto, auto, auto) { return true; })) return false;
        const auto tls = read(file, dir+72);
        if (read(file, dir+76) != 40 || !fits(memory, tls, 40)) return false;
        const auto callbacks = read<uint64_t>(memory, tls+24) - base();
        if (!fits(memory, callbacks, 8)) return false;
        for (size_t i = callbacks;; i += 8) {
            if (!fits(memory, i, 8)) return false;
            const auto fn = read<uint64_t>(memory, i);
            if (!fn) break;
            if (fn < base()+0x1000 || fn >= base()+0x2bfc000 || ++tlsCallbacks > 32) return false;
        }
        exports = read(file, dir);
        exportBytes = read(file, dir+4);
        if (!visit([&](auto, uint32_t) { ++apiCount; }) || apiCount != 241) return false;
        return mprotect(data, 0x2bfc000, PROT_READ) == 0;
    }
};
} // namespace fusion64
