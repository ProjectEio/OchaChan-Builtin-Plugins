#include "elf_loader.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <filesystem>
#else
#include <dlfcn.h>
#endif

namespace ocha {

ElfModule::~ElfModule() { unload(); }

ElfModule::ElfModule(ElfModule &&other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

ElfModule &ElfModule::operator=(ElfModule &&other) noexcept {
    if (this != &other) {
        unload();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

void ElfModule::load(const std::string &path) {
    if (path.empty() || path.find('\0') != std::string::npos)
        throw std::runtime_error("无效的动态库路径");
#ifdef _WIN32
    const auto file = std::filesystem::absolute(
        std::filesystem::path(reinterpret_cast<const char8_t *>(path.c_str())));
    auto *next = LoadLibraryExW(file.c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!next) {
        const auto error = GetLastError();
        throw std::runtime_error("无法加载动态库 " + path + " (Win32 " + std::to_string(error) + ")");
    }
#else
    auto *next = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!next) {
        const char *error = ::dlerror();
        throw std::runtime_error("无法加载动态库 " + path + ": " + (error ? error : "dlopen failed"));
    }
#endif
    unload();
    handle_ = next;
}

void ElfModule::unload() noexcept {
    if (auto *handle = std::exchange(handle_, nullptr)) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(handle));
#else
        ::dlclose(handle);
#endif
    }
}

void *ElfModule::symbol(const char *name) const noexcept {
    if (!handle_ || !name || !*name) return nullptr;
#ifdef _WIN32
    return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(handle_), name));
#else
    return ::dlsym(handle_, name);
#endif
}

} // namespace ocha
