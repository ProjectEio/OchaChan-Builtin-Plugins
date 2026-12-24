#pragma once
#include <string>

namespace ocha {

// One reference to a platform shared library. The system linker owns the
// dependency graph, relocations, symbol versions, TLS and init/fini calls.
class ElfModule {
  public:
    ElfModule() = default;
    ~ElfModule();
    ElfModule(const ElfModule &) = delete;
    ElfModule &operator=(const ElfModule &) = delete;
    ElfModule(ElfModule &&other) noexcept;
    ElfModule &operator=(ElfModule &&other) noexcept;

    void load(const std::string &path);
    void unload() noexcept;
    void *symbol(const char *name) const noexcept;

    template <typename T>
    T symbolAs(const char *name) const noexcept {
        return reinterpret_cast<T>(symbol(name));
    }

    bool loaded() const noexcept { return handle_ != nullptr; }

  private:
    void *handle_ = nullptr;
};

} // namespace ocha
