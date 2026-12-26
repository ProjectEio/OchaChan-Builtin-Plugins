#pragma once
#include <ocha.h>
#include "frame_buffer.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ocha {
using Fields = std::map<std::string, std::string, std::less<>>;
struct Module;
namespace detection { struct Plan; struct Match; class Scan; }
class ElfModule;

struct InputBindingEntry {
    int action = OCHA_ACT_NONE;
    int device = OCHA_DEV_KEY;
    std::string code;
    std::string label;
};

struct PanelControl {
    int kind, id, value, min, max, step;
    std::string label;
    std::vector<std::string> options;
    bool accepts(int next) const {
        return step > 0 && min <= next && next <= max && (int64_t(next) - min) % step == 0;
    }
};

struct TextCommand {
    bool centered = false;
    uint8_t changed = 0x7f; // New rows send all seven fields.
    float x = 0, y = 0, size = 0, maxW = 0;
    unsigned argb = 0xffffffffu;
    std::string text;
};

struct FontSpec {
    std::string file;
    std::uint64_t offset = 0;
    unsigned length = 0;
};

struct Notification {
    OchaNotice kind;
    std::string value;
};

// Plugins render to the platform surface. The host sends only UI deltas to Flutter.
class Engine {
    std::vector<std::unique_ptr<Module>> modules;
    std::vector<Module *> effects;
    std::array<std::vector<Module *>, OCHA_EVENT_COUNT> listeners_;
    std::vector<const char *(*)(const char *)> filters_;
    Module *runner = nullptr;
    bool startingRunner_ = false;
    std::string root;
    std::string dataDir_;
    std::unique_ptr<detection::Plan> detectors_;
    bool hasHtml_ = false, webRunner_ = false;
    std::map<std::string, std::string> fileIndex_;
    std::string libDir_;
    std::map<std::string, std::string> libPaths_;
    std::map<void *, std::unique_ptr<ElfModule>> libHandles_;
    Fields fields;
    OchaHost host{};
    void loadModules(const std::string &code, const std::string *enabled);
    void bindResources();
    void bindSession();
    void bindControls();
    void notify(OchaNotice notice, const char *value);
    void setFont(const char *file, std::uint64_t offset, unsigned length);
    void drawText(bool centered, float x, float y, float size, float maxW, unsigned argb, const char *utf8);

    std::vector<InputBindingEntry> bindings_;
    // One-based indices keep pointers valid across vector reallocations.
    std::array<uint8_t, 2 * OCHA_MAX_CONTROLS> bindingIndex_{};
    size_t bindingSlot(std::string_view code, int device) const;
    void clearBindings();

    std::vector<PanelControl> controls_;
    std::vector<std::pair<int, int>> heldActions_;
    bool hasAction(int id) const;
    int panelChange_ = 0;
    unsigned revision_ = 0;
    int publishControls(const OchaControl *, unsigned);
    std::vector<TextCommand> texts_;
    std::vector<Notification> notifications_;
    FontSpec font_{};
    size_t textCount_ = 0;
    int frameFlags_ = 0;
    int timerMs_ = 0;
    void updateFrame(float dt);
    void finishFrame();
    void writePanel(FrameBuffer &) const;

    OchaEvent surfaceEvent(int type) const noexcept;
    OchaHost *sessionFor(Module *);
    bool tryEntry(Module *, const detection::Match &, const Fields &);
    Module *selectModule(const detection::Scan &, const Fields &);
    void selectRunner(const std::string &path, bool rescan);
    void releaseSession() noexcept;
    [[noreturn]] void moduleError(const Module &, const char *stage) const;
    int call(Module *, ocha_stage_fn);

  public:
    explicit Engine(const std::string &code, const std::string *enabled = nullptr);
    ~Engine();

    static std::string inspectPlugin(const std::string &soPath);

    // Built-in runtime library directory, lookup, and unified ElfModule loader.
    const std::string &builtinLibDir() const noexcept { return libDir_; }
    std::string resolveLib(const std::string &name) const;
    void *openLib(const std::string &nameOrPath);
    void *libSymbol(void *handle, const char *sym) const noexcept;
    void closeLib(void *handle) noexcept;

    std::string catalog() const;
    void writeFormatsTlv(FrameBuffer &out) const;
    void writeConfigsTlv(FrameBuffer &out) const;
    std::string analyze(const std::string &path, bool rescan);
    void open(const std::string &path);
    bool dispatch(const OchaEvent &event);

    // Zero-copy native window surface handoff (ANativeWindow* on Android, HWND on Windows).
    void setSurface(void *window, unsigned width, unsigned height);
    unsigned viewWidth() const noexcept { return host.view_width; }
    unsigned viewHeight() const noexcept { return host.view_height; }

    // Native SDK input binding control.
    int bindInput(int action, int device, std::string_view code, std::string_view label = {});
    void unbindInput(int action);
    int resolveAction(std::string_view code, int device) const;
    bool dispatchInput(const std::string &code, int phase, float x, float y, int device);
    bool dispatchControl(int id, int phase, int value, unsigned revision, int device);

    // Live sessions and tests share the same binary delta packet format.
    int framePacket(FrameBuffer &out, float dt = 0.0f);
    unsigned eventMask() const noexcept;
};

// Session surface control hooks used by the thin Android Surface bridge.
void setSessionSurface(std::int64_t sessionId, std::shared_ptr<void> window, unsigned width, unsigned height);

} // namespace ocha
