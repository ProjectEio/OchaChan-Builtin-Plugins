#include "engine.hpp"
#include "detection.hpp"
#include "elf_loader.hpp"
#include "frame_buffer.hpp"
#include "tlv.hpp"
#include <ocha.h>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ocha {
using namespace std;

namespace {

void require(bool ok, const string &error) {
    if (!ok)
        throw runtime_error(error);
}

string clean(string s) {
    for (char &ch : s)
        if (static_cast<unsigned char>(ch) < 32)
            ch = ' ';
    return s;
}

bool validPluginId(string_view name) {
    return !name.empty() && name.size() <= 60 && name[0] >= 'a' && name[0] <= 'z' &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == string::npos &&
           name != "auto" && name != "direct";
}

bool hasAllowedBinaryExt(const string &entry) {
    const auto l = detection::fold(entry);
#ifdef _WIN32
    return l.ends_with(".so") || l.ends_with(".dll");
#else
    return l.ends_with(".so");
#endif
}

filesystem::path fsPath(const string &utf8) {
    return filesystem::path(reinterpret_cast<const char8_t *>(utf8.c_str()));
}

string toUtf8(const filesystem::path &p) {
    auto u8 = p.u8string();
    return string(reinterpret_cast<const char *>(u8.data()), u8.size());
}

string detectBuiltinLibDir() {
#ifdef _WIN32
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&detectBuiltinLibDir), &self) ||
        !self)
        return {};
    wchar_t buf[4096];
    DWORD n = GetModuleFileNameW(self, buf, 4096);
    if (!n || n >= 4096)
        return {};
    return toUtf8(filesystem::path(buf).parent_path());
#else
    Dl_info info{};
    if (!::dladdr(reinterpret_cast<const void *>(&detectBuiltinLibDir), &info) ||
        !info.dli_fname || !*info.dli_fname)
        return {};
    return toUtf8(filesystem::path(info.dli_fname).parent_path());
#endif
}

bool validLibName(const string &name) {
    if (name.empty() || name.size() > 128)
        return false;
    if (name.find("..") != string::npos || name.find_first_of("/\\:") != string::npos)
        return false;
    for (unsigned char c : name)
        if (c < 32)
            return false;
    return true;
}

bool readLine(istream &input, string &line) {
    while (getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) return true;
    }
    return false;
}

Fields manifestFields(const string &path) {
    ifstream input(fsPath(path), ios::binary);
    require(input.good(), "无法打开 " + path);
    Fields result;
    for (string line; readLine(input, line);) {
        if (result.empty() && line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        if (line.empty()) continue;
        const auto i = line.find('=');
        if (!i || i == string::npos) throw runtime_error("插件清单格式错误");
        const auto key = line.substr(0, i);
        if (static_cast<unsigned char>(key.front()) <= ' ' || static_cast<unsigned char>(key.back()) <= ' ' ||
            !result.emplace(key, clean(line.substr(i + 1))).second)
            throw runtime_error("插件清单字段无效或重复「" + key + "」");
    }
    return result;
}

Fields readIndex(const string &root, detection::Scan &scan) {
    ifstream index(fsPath(root + "/index.tsv"), ios::binary);
    require(index.good(), "无法打开 " + root + "/index.tsv");
    unsigned long long count = 0, size = 0;
    for (string line; readLine(index, line);) {
        const auto sep = line.find('\t');
        if (sep == string::npos) continue;
        unsigned long long bytes;
        auto [end, error] = from_chars(line.data(), line.data() + sep, bytes);
        if (error != errc{} || end != line.data() + sep || bytes > UINT64_MAX - size)
            throw runtime_error("无效的 index.tsv 文件大小");
        ++count;
        size += bytes;
        line.erase(0, sep + 1);
        scan.visit(line);
    }
    scan.finish();

    ifstream titles(fsPath(root + "/title.txt"), ios::binary);
    require(titles.good(), "无法打开 " + root + "/title.txt");
    string title;
    return {{"title", readLine(titles, title) ? clean(title) : "本地游戏"},
            {"count", to_string(count)}, {"size", to_string(size)},
            {"engine", "未识别"}, {"engine_id", ""}, {"playable", "no"},
            {"runtime", "未知"}, {"entry", ""}, {"binary", ""}, {"metadata", ""}, {"version", ""}};
}

} // namespace

struct Module {
    string dir, soPath, id, name, description, version;
    ElfModule binary;
    OchaPlugin api{};
    OchaHost session{};

    bool hasEvents() const {
        return any_of(api.events + 1, api.events + OCHA_EVENT_COUNT, [](auto fn) { return fn != nullptr; });
    }

    string_view kind() const { return api.kind == OCHA_ENGINE ? "engine" : "plugin"; }

    void release() noexcept {
        if (session.instance) api.destroy(session.instance);
        session = {};
    }
    ~Module() { release(); }
    vector<pair<string, string>> formats;

    vector<detection::Detector> detectors;
    struct RegisteredConfig {
        unsigned scope = 0;
        int slot = OCHA_UI_SLOT_ENGINE;
        int kind = 0, id = 0, value = 0, min = 0, max = 0, step = 1;
        string label;
        vector<string> options;
    };
    vector<RegisteredConfig> configs;

    static int addDetector(void *context, const OchaDetector *rule) {
        auto &m = *static_cast<Module *>(context);
        if (!ocha_valid_detector(rule) || m.detectors.size() >= OCHA_MAX_FORMATS) return -1;
        auto &d = m.detectors.emplace_back(*rule);
        if (rule->preview) {
            auto hint = make_pair(detection::fold(rule->preview), d.prefix);
            if (find(m.formats.begin(), m.formats.end(), hint) == m.formats.end())
                m.formats.push_back(std::move(hint));
        }
        return 0;
    }

    static int addConfig(void *context, unsigned scope, int slot, const OchaControl *item) {
        auto &m = *static_cast<Module *>(context);
        if (!item || m.configs.size() >= OCHA_MAX_CONTROLS) return -1;
        if ((scope & (OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER)) == 0) return -1;
        if (item->id <= 0 || !item->label || !*item->label || strlen(item->label) > 1024) return -1;
        if (any_of(m.configs.begin(), m.configs.end(),
                   [id = item->id](const auto &c) { return c.id == id; }))
            return -1;
        RegisteredConfig cfg{};
        cfg.scope = scope & (OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER);
        cfg.slot = slot;
        cfg.kind = item->kind;
        cfg.id = item->id;
        cfg.value = item->value;
        cfg.min = item->min;
        cfg.max = item->max;
        cfg.step = item->step;
        cfg.label = item->label;
        switch (item->kind) {
        case OCHA_TOGGLE:
            if (item->count || item->min != 0 || item->max != 1 || item->step != 1) return -1;
            if (item->value < 0 || item->value > 1) return -1;
            break;
        case OCHA_SLIDER:
            if (item->count || item->min >= item->max || item->step <= 0) return -1;
            if (item->value < item->min || item->value > item->max) return -1;
            break;
        case OCHA_SELECT:
            if (!item->options || !item->count || item->count > OCHA_MAX_CONTROLS ||
                item->min != 0 || item->max != int(item->count) - 1 || item->step != 1)
                return -1;
            if (item->value < 0 || item->value >= int(item->count)) return -1;
            cfg.options.reserve(item->count);
            for (unsigned i = 0; i < item->count; ++i) {
                if (!item->options[i] || strlen(item->options[i]) > 512) return -1;
                cfg.options.emplace_back(item->options[i]);
            }
            break;
        default:
            return -1;
        }
        m.configs.push_back(std::move(cfg));
        return 0;
    }

    string catalogRow() const {
        return string(kind()) + "s\t" + id + "\t" + name + "\t" + description + "\t" + version + "\t" + clean(soPath);
    }

    Fields readManifest(const string &path) {
        auto m = manifestFields(path);
        name = m["name"];
        version = m["version"];
        description = m["description"];
        require(m["abi"] == to_string(OCHA_ABI) && validPluginId(m["id"]) &&
                    (m["kind"] == "engine" || m["kind"] == "plugin") &&
                    name.find_first_not_of(' ') != string::npos && version.find_first_not_of(' ') != string::npos,
                "无效清单 " + path);
        return m;
    }

    void loadAndVerify(const string &expectedId, const string &expectedKind) {
        // A plugin entry always names a file. Keep bare SONAME lookup for runtime libraries.
        if (soPath.find_first_of("/\\:") == string::npos) soPath.insert(0, "./");
        binary.load(soPath);
        auto init = binary.symbolAs<OchaModuleInit>("ocha_module_register");
        require(init != nullptr, soPath + " 缺少插件注册入口 ocha_module_register");
        const OchaModuleEnv env{OCHA_ABI, sizeof(OchaModuleEnv), this, addDetector, addConfig};
        if (init(&env, &api) != 0) throw runtime_error(soPath + " 注册失败");
        require(ocha_valid_exports(&api) && api.id,
                "插件 ABI 版本不匹配 (需要 v" + to_string(OCHA_ABI) + ") " + soPath);
        require(validPluginId(api.id), "插件导出 ID 无效 " + string(api.id));
        if (!expectedId.empty())
            require(expectedId == api.id, "插件 ID 不匹配 " + expectedId);
        id = api.id;
        require(bool(api.create) == bool(api.destroy), id + " 必须同时注册创建和销毁回调");
        const bool valid = api.kind == OCHA_ENGINE
            ? api.runtime && *api.runtime && api.parse && !detectors.empty()
            : api.kind == OCHA_EXTENSION && detectors.empty() && (api.text || hasEvents());
        require(valid, "插件类型或必需回调无效 " + id);
        if (!expectedKind.empty())
            require(expectedKind == kind(), "插件类型与清单不匹配 " + id);
    }

    Module(const string &base, const string &key) : dir(base + "/plugins/" + key), id(key) {
        require(validPluginId(id), "无效插件 ID");
        auto m = readManifest(dir + "/ocha.ini");
        require(m["id"] == id, "清单 ID 不匹配 " + id);
        require(m.contains("entry") != m.contains("path"), "插件清单必须指定唯一入口 " + id);
        if (auto it = m.find("path"); it != m.end()) {
            require(hasAllowedBinaryExt(it->second), "插件路径必须是动态库 " + it->second);
            soPath = it->second;
        } else {
            const auto &entry = m.at("entry");
            require(hasAllowedBinaryExt(entry) && ocha_valid_path_n(entry.data(), entry.size()),
                    "无效插件入口 " + id);
            soPath = dir + "/" + entry;
        }
        loadAndVerify(id, m["kind"]);
    }

    static unique_ptr<Module> fromPath(const string &path) {
        require(hasAllowedBinaryExt(path), "插件路径必须是动态库 " + path);
        auto m = unique_ptr<Module>(new Module());
        m->soPath = path;
        auto parent = fsPath(path).parent_path();
        m->dir = toUtf8(parent);

        const auto manifest = parent / "ocha.ini";
        if (filesystem::is_regular_file(manifest)) {
            auto fields = m->readManifest(toUtf8(manifest));
            m->loadAndVerify(fields["id"], fields["kind"]);
        } else {
            m->loadAndVerify({}, {});
            m->name = m->id;
            m->version = "direct";
        }
        if (m->description.empty()) m->description = clean(path);
        return m;
    }

  private:
    Module() = default;
};

OchaHost *Engine::sessionFor(Module *m) {
    auto &s = m->session;
    if (s.context) return &s;
    s = host;
    s.data_dir = dataDir_.c_str();
    s.save_dir = root.c_str();
    s.plugin_dir = m->dir.c_str();
    if (m->api.create) {
        s.instance = m->api.create(&s);
        if (!s.instance) {
            s = {};
            throw runtime_error(m->id + " 创建会话失败");
        }
    }
    return &s;
}

OchaEvent Engine::surfaceEvent(int type) const noexcept {
    OchaEvent event{};
    event.type = type;
    event.window = host.window;
    event.width = static_cast<float>(host.view_width);
    event.height = static_cast<float>(host.view_height);
    return event;
}

void Engine::setSurface(void *window, unsigned width, unsigned height) {
    host.window = window;
    if (width) host.view_width = width;
    if (height) host.view_height = height;
    if (!runner) return;
    auto refresh = [this](OchaHost &session) {
        if (!session.context) return;
        session.window = host.window;
        session.view_width = host.view_width;
        session.view_height = host.view_height;
    };
    refresh(runner->session);
    for (auto *m : effects) refresh(m->session);
    dispatch(surfaceEvent(OCHA_SURFACE));
}

void Engine::clearBindings() {
    bindings_.clear();
    bindingIndex_.fill(0);
}

size_t Engine::bindingSlot(string_view code, int device) const {
    static_assert(OCHA_MAX_CONTROLS <= 255 && !(OCHA_MAX_CONTROLS & (OCHA_MAX_CONTROLS - 1)));
    constexpr size_t mask = 2 * OCHA_MAX_CONTROLS - 1;
    size_t slot = (hash<string_view>{}(code) ^ size_t(device)) & mask;
    while (auto index = bindingIndex_[slot]) {
        const auto &b = bindings_[index - 1];
        if (b.device == device && b.code == code) break;
        slot = (slot + 1) & mask;
    }
    return slot;
}

int Engine::bindInput(int action, int device, string_view code, string_view label) {
    if (action <= 0 || !ocha_valid_input_device(device) ||
        code.empty() || code.size() > 64 || label.size() > 512)
        return OCHA_API_ERROR;
    auto &index = bindingIndex_[bindingSlot(code, device)];
    if (index) {
        auto &b = bindings_[index - 1];
        if (b.action == action && b.label == label) return 0;
        b.action = action;
        b.label = label;
    } else {
        if (bindings_.size() >= OCHA_MAX_CONTROLS) return OCHA_API_ERROR;
        bindings_.push_back({action, device, string(code), string(label)});
        index = static_cast<uint8_t>(bindings_.size());
    }
    panelChange_ = PanelChanged;
    return 0;
}

void Engine::unbindInput(int action) {
    if (!erase_if(bindings_, [action](const auto &b) { return b.action == action; })) return;
    bindingIndex_.fill(0);
    for (size_t i = 0; i < bindings_.size(); ++i) {
        const auto &b = bindings_[i];
        bindingIndex_[bindingSlot(b.code, b.device)] = static_cast<uint8_t>(i + 1);
    }
    panelChange_ = PanelChanged;
}

int Engine::resolveAction(string_view code, int device) const {
    if (code.empty() || !ocha_valid_input_device(device)) return OCHA_ACT_NONE;
    const auto index = bindingIndex_[bindingSlot(code, device)];
    return index ? bindings_[index - 1].action : OCHA_ACT_NONE;
}

bool Engine::dispatchInput(const string &code, int phase, float x, float y, int device) {
    if (!ocha_valid_input_device(device) ||
        phase < OCHA_PHASE_DOWN || phase > OCHA_PHASE_MOVE ||
        (code.empty() && (device != OCHA_DEV_POINTER || phase != OCHA_PHASE_MOVE)))
        return false;
    OchaEvent ev{};
    ev.type = OCHA_INPUT;
    ev.device = device;
    if (!code.empty()) {
        ev.code = code.c_str();
        ev.action = resolveAction(code, ev.device);
    }
    ev.phase = phase;
    ev.x = x * static_cast<float>(OCHA_LOGICAL_WIDTH);
    ev.y = y * static_cast<float>(OCHA_LOGICAL_HEIGHT);
    ev.width = static_cast<float>(OCHA_LOGICAL_WIDTH);
    ev.height = static_cast<float>(OCHA_LOGICAL_HEIGHT);
    return dispatch(ev);
}

namespace {
bool sameDefinition(const PanelControl &stored, const OchaControl &item) {
    if (item.kind != stored.kind || item.id != stored.id || !item.label || stored.label != item.label ||
        item.min != stored.min || item.max != stored.max || item.step != stored.step ||
        item.count != stored.options.size()) return false;
    if (!item.count) return true;
    if (!item.options) return false;
    return equal(stored.options.begin(), stored.options.end(), item.options,
                 [](const string &saved, const char *label) { return label && saved == label; });
}

bool validRange(const OchaControl &item) {
    switch (item.kind) {
    case OCHA_BUTTON:
        return !item.count;
    case OCHA_TOGGLE:
        return !item.count && item.min == 0 && item.max == 1 && item.step == 1;
    case OCHA_SLIDER:
        return !item.count && item.min < item.max;
    case OCHA_SELECT:
        return item.options && item.count && item.count <= 128 && item.min == 0 &&
               item.max == int(item.count) - 1 && item.step == 1;
    default:
        return false;
    }
}

optional<PanelControl> readControl(const OchaControl &item) {
    if (item.id <= 0 || !item.label || !*item.label || strlen(item.label) > 1024 || !validRange(item))
        return nullopt;
    PanelControl control{item.kind, item.id, item.value, item.min, item.max, item.step, item.label, {}};
    if (item.kind != OCHA_BUTTON && (!control.accepts(item.value) || !control.accepts(item.max)))
        return nullopt;
    control.options.reserve(item.count);
    for (unsigned i = 0; i < item.count; ++i) {
        const char *label = item.options[i];
        if (!label || strlen(label) > 512) return nullopt;
        control.options.emplace_back(label);
    }
    return control;
}
} // namespace

int Engine::publishControls(const OchaControl *items, unsigned count) {
    if (count > OCHA_MAX_CONTROLS || (count && !items)) return OCHA_API_ERROR;
    // Declarations repeated on every draw should not allocate or rebuild bindings.
    if (count == controls_.size() && equal(controls_.begin(), controls_.end(), items, sameDefinition)) {
        bool changed = false;
        for (unsigned i = 0; i < count; ++i) {
            const auto &control = controls_[i];
            if (control.value == items[i].value) continue;
            if (control.kind != OCHA_BUTTON && !control.accepts(items[i].value)) return OCHA_API_ERROR;
            changed = true;
        }
        if (!changed) return 0;
        // Only commit after every new value has passed validation.
        for (unsigned i = 0; i < count; ++i) controls_[i].value = items[i].value;
        if (!panelChange_) panelChange_ = PanelValues;
        return 0;
    }

    vector<PanelControl> next;
    next.reserve(count);
    unordered_set<int> ids;
    for (unsigned i = 0; i < count; ++i) {
        auto control = readControl(items[i]);
        if (!control || !ids.insert(control->id).second) return OCHA_API_ERROR;
        next.push_back(std::move(*control));
    }
    controls_ = std::move(next);
    panelChange_ = PanelChanged;
    return 0;
}

bool Engine::hasAction(int id) const {
    return any_of(controls_.begin(), controls_.end(),
                  [id](const auto &c) { return c.id == id && c.kind == OCHA_BUTTON; }) ||
           any_of(bindings_.begin(), bindings_.end(), [id](const auto &b) { return b.action == id; });
}

bool Engine::dispatchControl(int id, int phase, int value, unsigned revision, int device) {
    if (!runner || id <= 0 || !ocha_valid_input_device(device)) return false;
    OchaEvent event{};
    event.action = id;
    event.device = device;
    if (!phase) {
        if (revision != revision_ || !runner->api.events[OCHA_CONFIG]) return false;
        const auto found = find_if(controls_.begin(), controls_.end(),
                                   [id](const auto &c) { return c.id == id; });
        if (found == controls_.end() || found->kind == OCHA_BUTTON || !found->accepts(value))
            return false;
        event.type = OCHA_CONFIG;
        event.value = value;
        return dispatch(event);
    }

    const auto key = pair{id, device};
    switch (phase) {
    case OCHA_PHASE_DOWN:
        if (revision != revision_ || !hasAction(id) ||
            find(heldActions_.begin(), heldActions_.end(), key) != heldActions_.end())
            return false;
        heldActions_.push_back(key);
        break;
    case OCHA_PHASE_UP:
    case OCHA_PHASE_CANCEL:
        if (!erase(heldActions_, key)) return false;
        if (revision != revision_ || !hasAction(id)) phase = OCHA_PHASE_CANCEL;
        break;
    default:
        return false;
    }
    event.type = OCHA_INPUT;
    event.phase = phase;
    return dispatch(event);
}

void Engine::updateFrame(float dt) {
    textCount_ = 0;
    if (runner) {
        auto ev = surfaceEvent(OCHA_FRAME);
        ev.dt = clamp(dt, 0.f, .1f);
        dispatch(ev);
    }

    // Retiring a pressed command must balance its down event even if the
    // widget disappears before the user lifts their finger.
    if (panelChange_ == PanelChanged) {
        erase_if(heldActions_, [&](const auto &key) {
            if (hasAction(key.first)) return false;
            OchaEvent cancel{};
            cancel.type = OCHA_INPUT;
            cancel.phase = OCHA_PHASE_CANCEL;
            cancel.action = key.first;
            cancel.device = key.second;
            dispatch(cancel);
            return true;
        });
    }
    if (texts_.size() != textCount_) {
        texts_.resize(textCount_);
        frameFlags_ |= TextChanged;
    }
    if (panelChange_ && runner) ++revision_;
}

void Engine::finishFrame() {
    notifications_.clear();
    timerMs_ = 0;
    if (frameFlags_ & TextChanged)
        for (auto &t : texts_) t.changed = 0;
    frameFlags_ = 0;
    panelChange_ = 0;
}

void Engine::writePanel(FrameBuffer &out) const {
    out.text(runner->id);
    out.number(revision_);
    out.number(static_cast<uint32_t>(bindings_.size()));
    for (const auto &b : bindings_) {
        out.integer(b.action);
        out.integer(b.device);
        out.text(b.code);
        out.text(b.label);
    }
    out.number(static_cast<uint32_t>(controls_.size()));
    for (const auto &c : controls_) {
        out.integer(c.id);
        out.integer(c.kind);
        out.text(c.label);
        out.integer(c.value);
        out.integer(c.min);
        out.integer(c.max);
        out.integer(c.step);
        out.number(static_cast<uint32_t>(c.options.size()));
        for (const auto &option : c.options) out.text(option);
    }
}

int Engine::framePacket(FrameBuffer &out, float dt) {
    out.length = 0;
    updateFrame(dt);
    int flags = frameFlags_ | (timerMs_ << TimerShift);
    if (flags & TextChanged) {
        out.number(static_cast<uint32_t>(texts_.size()));
        for (const auto &t : texts_) {
            out.append(&t.changed, 1);
            if (t.changed & 1) out.integer(t.centered);
            if (t.changed & 2) out.scalar(t.x);
            if (t.changed & 4) out.scalar(t.y);
            if (t.changed & 8) out.scalar(t.size);
            if (t.changed & 16) out.scalar(t.maxW);
            if (t.changed & 32) out.number(t.argb);
            if (t.changed & 64) out.text(t.text);
        }
    }
    if (flags & FontChanged) {
        out.append(&font_.offset, sizeof(font_.offset));
        out.number(font_.length);
        out.text(font_.file);
    }
    if (runner && panelChange_) {
        flags |= panelChange_;
        if (panelChange_ == PanelValues) {
            out.number(revision_);
            for (const auto &control : controls_) out.integer(control.value);
        } else {
            writePanel(out);
        }
    }
    if (!notifications_.empty()) {
        flags |= Notices;
        out.number(static_cast<uint32_t>(notifications_.size()));
        for (const auto &n : notifications_) {
            out.text(ocha_notice_name(n.kind));
            out.text(n.value);
            if (n.kind == OCHA_NOTICE_OPEN_PLAYER) out.text(runner->id);
        }
    }
    finishFrame();
    return flags;
}

unsigned Engine::eventMask() const noexcept {
    unsigned events = 0;
    static_assert(OCHA_EVENT_COUNT <= 32);
    for (int i = 1; i < OCHA_EVENT_COUNT; ++i)
        if ((runner && !webRunner_ && runner->api.events[i]) || !listeners_[i].empty())
            events |= 1u << i;
    return events;
}

string Engine::inspectPlugin(const string &soPath) {
    return Module::fromPath(soPath)->catalogRow();
}

string Engine::resolveLib(const string &name) const {
    if (libDir_.empty() || !validLibName(name))
        return {};
    // Short SDK names select the platform filename. Explicit filenames are exact.
    string file = name;
    if (name.find('.') == string::npos) {
#ifdef _WIN32
        file += ".dll";
#else
        file = "lib" + name + ".so";
#endif
    }
    const auto full = fsPath(libDir_) / fsPath(file);
    error_code ec;
    return filesystem::is_regular_file(full, ec) ? toUtf8(full) : string{};
}

void *Engine::openLib(const string &nameOrPath) {
    const bool path = nameOrPath.find_first_of("/\\:") != string::npos;
    string target = path ? nameOrPath : resolveLib(nameOrPath);
#ifndef _WIN32
    // A system SONAME such as libc.so is resolved by the linker, outside libDir_.
    if (target.empty() && nameOrPath.ends_with(".so") && validLibName(nameOrPath))
        target = nameOrPath;
#endif
    if (target.empty()) return nullptr;
    try {
        auto mod = make_unique<ElfModule>();
        mod->load(target);
        void *handle = mod.get();
        libHandles_.emplace(handle, std::move(mod));
        return handle;
    } catch (...) {
        return nullptr;
    }
}

void *Engine::libSymbol(void *handle, const char *sym) const noexcept {
    auto it = libHandles_.find(handle);
    return it != libHandles_.end() ? it->second->symbol(sym) : nullptr;
}

void Engine::closeLib(void *handle) noexcept {
    libHandles_.erase(handle);
}

void Engine::loadModules(const string &code, const string *enabled) {
    unordered_set<string> selected, loaded;
    vector<string> directPaths;
    if (enabled) {
        istringstream input(*enabled);
        for (string item; getline(input, item, ',');) {
            if (item.find_first_of("/\\") != string::npos || hasAllowedBinaryExt(item))
                directPaths.push_back(item);
            else if (!item.empty())
                selected.insert(item);
        }
    }
    auto add = [&](unique_ptr<Module> module) {
        if (!loaded.emplace(module->id).second) throw runtime_error("插件重复 " + module->id);
        if (enabled && module->api.kind == OCHA_EXTENSION) effects.push_back(module.get());
        modules.push_back(std::move(module));
    };
    if (!code.empty() && (!enabled || !selected.empty())) {
        ifstream active(fsPath(code + "/plugins/active.txt"), ios::binary);
        for (string id; readLine(active, id);) {
            if (enabled && !selected.erase(id)) continue;
            add(make_unique<Module>(code, id));
        }
    }
    for (const auto &path : directPaths) add(Module::fromPath(path));

    for (auto *m : effects) {
        if (m->api.text) filters_.push_back(m->api.text);
        for (int i = 1; i < OCHA_EVENT_COUNT; ++i)
            if (m->api.events[i]) listeners_[i].push_back(m);
    }
}

Engine::Engine(const string &code, const string *enabled) : libDir_(detectBuiltinLibDir()) {
    loadModules(code, enabled);
    host.abi = OCHA_ABI;
    host.size = sizeof(host);
    host.context = this;
    host.data_dir = "";
    host.save_dir = "";
    host.plugin_dir = "";
    host.lib_dir = libDir_.c_str();
    host.view_width = OCHA_LOGICAL_WIDTH;
    host.view_height = OCHA_LOGICAL_HEIGHT;
    bindResources();
    bindSession();
    bindControls();
}

void Engine::bindResources() {
    host.lib_path = [](void *p, const char *name) -> const char * {
        if (!name) return nullptr;
        auto &e = *static_cast<Engine *>(p);
        auto [it, inserted] = e.libPaths_.try_emplace(name);
        if (inserted) it->second = e.resolveLib(name);
        return it->second.empty() ? nullptr : it->second.c_str();
    };
    host.lib_open = [](void *p, const char *nameOrPath) -> void * {
        return nameOrPath ? static_cast<Engine *>(p)->openLib(nameOrPath) : nullptr;
    };
    host.lib_sym = [](void *p, void *handle, const char *symbol) -> void * {
        return static_cast<Engine *>(p)->libSymbol(handle, symbol);
    };
    host.lib_close = [](void *p, void *handle) { static_cast<Engine *>(p)->closeLib(handle); };
    host.has_capability = [](void *p, OchaCapability cap) -> int {
        const auto &e = *static_cast<Engine *>(p);
        switch (cap) {
        case OCHA_CAP_LOCAL_WEB:
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
            return e.hasHtml_ ? 1 : 0;
#else
            return 0;
#endif
        case OCHA_CAP_FILE_INDEX:
            return e.fileIndex_.empty() ? 0 : 1;
        default:
            return 0;
        }
    };
    host.list_files = [](void *p, const char *name) -> const char * {
        return detection::listFiles(static_cast<Engine *>(p)->fileIndex_, name);
    };
}

void Engine::bindSession() {
    host.get_field = [](void *p, OchaField field) -> const char * {
        const char *key = ocha_field_name(field);
        if (!key)
            return "";
        auto &f = static_cast<Engine *>(p)->fields;
        auto it = f.find(key);
        return it != f.end() ? it->second.c_str() : "";
    };
    host.set_field = [](void *p, OchaField field, const char *value) -> int {
        if (field == OCHA_FIELD_STAGE)
            return OCHA_API_ERROR;
        const char *key = ocha_field_name(field);
        if (!key || !value || (field == OCHA_FIELD_COVER && *value && !ocha_valid_path(value)))
            return OCHA_API_ERROR;
        static_cast<Engine *>(p)->fields[key] = clean(value);
        return 0;
    };
    host.notify = [](void *p, OchaNotice notice, const char *value) {
        static_cast<Engine *>(p)->notify(notice, value);
    };
    host.set_font = [](void *p, const char *file, unsigned long long offset, unsigned length) {
        static_cast<Engine *>(p)->setFont(file, offset, length);
    };
    host.draw_text = [](void *p, int centered, float x, float y, float size, float maxW,
                        unsigned argb, const char *utf8) {
        static_cast<Engine *>(p)->drawText(centered != 0, x, y, size, maxW, argb, utf8);
    };
}

void Engine::notify(OchaNotice notice, const char *value) {
    if (!ocha_notice_name(notice)) return;
    const char *text = value ? value : "";
    switch (notice) {
    case OCHA_NOTICE_ANIMATING:
        if (string_view(text) == "1") frameFlags_ |= Animating;
        else frameFlags_ &= ~Animating;
        return;
    case OCHA_NOTICE_MODAL:
        frameFlags_ |= Modal;
        return;
    case OCHA_NOTICE_TIMER: {
        int ms;
        const char *end = text + strlen(text);
        auto [pos, error] = from_chars(text, end, ms);
        timerMs_ = error == errc{} && pos == end ? clamp(ms, 50, 30000) : 0;
        return;
    }
    case OCHA_NOTICE_OPEN_PLAYER:
        // Only the selected engine may request its own platform player.
        if (!startingRunner_ || !ocha_valid_path(text)) return;
        break;
    default:
        break;
    }
    notifications_.push_back({notice, text});
}

void Engine::setFont(const char *file, uint64_t offset, unsigned length) {
    if (!file || !*file || !length) {
        if (!font_.length) return;
        font_ = {};
    } else {
        if (font_.length == length && font_.offset == offset && font_.file == file) return;
        font_ = {file, offset, length};
    }
    frameFlags_ |= FontChanged;
}

void Engine::drawText(bool centered, float x, float y, float size, float maxW, unsigned argb, const char *utf8) {
    if (!utf8 || !*utf8) return;
    if (textCount_ == texts_.size()) texts_.emplace_back();
    auto &row = texts_[textCount_++];
    string filtered;
    for (auto filter : filters_) {
        if (const auto *out = filter(utf8)) {
            filtered = out;
            utf8 = filtered.c_str();
        }
    }
    auto update = [&](uint8_t bit, auto &field, const auto &value) {
        if (field == value) return;
        row.changed |= bit;
        field = value;
    };
    update(1, row.centered, centered);
    update(2, row.x, x);
    update(4, row.y, y);
    update(8, row.size, size);
    update(16, row.maxW, maxW);
    update(32, row.argb, argb);
    update(64, row.text, utf8);
    if (row.changed) frameFlags_ |= TextChanged;
}

void Engine::bindControls() {
    host.bind = [](void *p, const OchaInputBinding *b) -> int {
        if (!b || !b->code)
            return -1;
        return static_cast<Engine *>(p)->bindInput(b->action, b->device, b->code,
                                                   b->label ? b->label : "");
    };
    host.unbind = [](void *p, int action) { static_cast<Engine *>(p)->unbindInput(action); };
    host.ui = [](void *p, const OchaControl *items, unsigned count) {
        return static_cast<Engine *>(p)->publishControls(items, count);
    };
    host.input_action = [](void *p, int device, const char *code) -> int {
        return code ? static_cast<Engine *>(p)->resolveAction(code, device) : OCHA_ACT_NONE;
    };
    host.bindings = [](void *p, OchaInputBinding *out, unsigned cap) -> unsigned {
        auto &list = static_cast<Engine *>(p)->bindings_;
        unsigned count = 0;
        if (out) {
            for (; count < cap && count < list.size(); ++count) {
                out[count].action = list[count].action;
                out[count].device = list[count].device;
                out[count].code = list[count].code.c_str();
                out[count].label = list[count].label.c_str();
            }
        }
        return static_cast<unsigned>(list.size());
    };
}

void Engine::releaseSession() noexcept {
    for (auto &m : modules) m->release();
    clearBindings();
    heldActions_.clear();
    controls_.clear();
    fileIndex_.clear();
    webRunner_ = false;
    startingRunner_ = false;
    texts_.clear();
    textCount_ = 0;
    finishFrame();
    font_ = FontSpec{};
    runner = nullptr;
    host.window = nullptr;
}

Engine::~Engine() {
    releaseSession();
}

string Engine::catalog() const {
    string result;
    for (const auto &m : modules) result.append(m->catalogRow()).push_back('\n');
    return result;
}

void Engine::writeFormatsTlv(FrameBuffer &out) const {
    uint32_t total = 0;
    for (const auto &m : modules) total += static_cast<uint32_t>(m->formats.size());

    // Reserve the envelope and patch its length by offset, since append can reallocate.
    writeTlv(out, TlvFormats, {});
    const size_t start = out.length;
    out.number(total);
    for (const auto &m : modules) {
        for (const auto &[file, bytes] : m->formats) {
            writeTlv(out, TlvText, m->id);
            writeTlv(out, TlvText, m->name);
            writeTlv(out, TlvText, file);
            writeTlv(out, TlvBytes, bytes);
        }
    }
    if (out.length - start > UINT32_MAX) throw length_error("oversize format list");
    const auto size = static_cast<uint32_t>(out.length - start);
    std::memcpy(out.data + start - sizeof(size), &size, sizeof(size));
}

void Engine::writeConfigsTlv(FrameBuffer &out) const {
    uint32_t total = 0;
    for (const auto &m : modules) total += static_cast<uint32_t>(m->configs.size());

    writeTlv(out, TlvConfigs, {});
    const size_t start = out.length;
    out.number(total);
    for (const auto &m : modules) {
        for (const auto &c : m->configs) {
            out.text(m->id);
            out.integer(c.id);
            out.number(c.scope);
            out.integer(c.slot);
            out.integer(c.kind);
            out.text(c.label);
            out.integer(c.value);
            out.integer(c.min);
            out.integer(c.max);
            out.integer(c.step);
            out.number(static_cast<uint32_t>(c.options.size()));
            for (const auto &opt : c.options) out.text(opt);
        }
    }
    if (out.length - start > UINT32_MAX) throw length_error("oversize config list");
    const auto size = static_cast<uint32_t>(out.length - start);
    std::memcpy(out.data + start - sizeof(size), &size, sizeof(size));
}

void Engine::moduleError(const Module &module, const char *stage) const {
    string message = module.name + stage;
    if (auto it = fields.find("reason"); it != fields.end() && !it->second.empty())
        message.append("，").append(it->second);
    throw runtime_error(message);
}

int Engine::call(Module *m, ocha_stage_fn fn) {
    const int result = fn(sessionFor(m));
    if (result < 0) moduleError(*m, " 处理失败");
    return result;
}

bool Engine::tryEntry(Module *m, const detection::Match &match, const Fields &initial) {
    const auto &rule = *match.rule;
    auto setEntry = [&] {
        fields = initial;
        fields["engine"] = m->name;
        fields["engine_id"] = m->id;
        fields["entry"] = match.entry;
        fields["format"] = rule.tag;
    };
    setEntry();
    if (rule.page == OCHA_NATIVE) {
        fields["runtime"] = m->api.runtime;
        fields["metadata"] = rule.source ? "source" : match.entry;
    } else if (rule.page == OCHA_HTML_PARSE) {
        fields["stage"] = "page";
    }
    const int result = rule.page == OCHA_HTML ? OCHA_READY : call(m, m->api.parse);
    if (rule.page == OCHA_HTML_PARSE) fields.erase("stage");
    switch (result) {
    case OCHA_DECLINED:
        m->release();
        controls_.clear();
        clearBindings();
        return false;
    case OCHA_INDEX_ONLY:
        return true;
    case OCHA_READY:
        break;
    default:
        throw runtime_error(m->name + " 返回无效解析结果");
    }
    if (rule.page == OCHA_NATIVE) {
        if (m->hasEvents()) runner = m;
        return true;
    }
    // Keep the chosen artwork, but do not publish a native launch entry for a web page.
    if (rule.page == OCHA_HTML_PARSE) {
        auto cover = fields.extract("cover");
        setEntry();
        if (!cover.empty()) fields.insert(std::move(cover));
    }
    fields["runtime"] = "Android WebView";
    fields["metadata"] = "local-web/1";
    webRunner_ = true;
    runner = m;
    return true;
}

// A module's native entry takes precedence over its local HTML exports.
// OCHA_INDEX_ONLY is a selection too. Only a decline tries the next module.
Module *Engine::selectModule(const detection::Scan &scan, const Fields &initial) {
    for (size_t i = 0; i < modules.size(); ++i) {
        auto *module = modules[i].get();
        const auto &match = scan.matches[i];
        if (match.rule && tryEntry(module, match, initial)) return module;
        const auto pages = scan.pageMatches.find(i);
        if (pages == scan.pageMatches.end()) continue;
        for (const auto &page : pages->second)
            if (tryEntry(module, page, initial)) return module;
    }
    return nullptr;
}

void Engine::selectRunner(const string &path, bool rescan) {
    releaseSession();
    root = path;
    dataDir_ = path + "/data";
    if (!detectors_) {
        detectors_ = make_unique<detection::Plan>();
        for (size_t i = 0; i < modules.size(); ++i)
            detectors_->add(i, modules[i]->detectors);
    }
    detection::Scan scan(*detectors_, dataDir_, modules.size());
    const auto initial = readIndex(root, scan);
    hasHtml_ = scan.hasHtml;
    fileIndex_ = std::move(scan.fileIndex);

    auto *selected = selectModule(scan, initial);
    if (!selected) fields = initial;
    if (!runner) {
        controls_.clear();
        clearBindings();
    }
    if (!rescan && selected && selected->api.prepare)
        call(selected, selected->api.prepare);
    fileIndex_.clear();
    fields["playable"] = runner ? "yes" : "no";
}

string Engine::analyze(const string &path, bool rescan) {
    selectRunner(path, rescan);
    string output;
    for (const auto &[key, value] : fields)
        output.append(key).append("\t").append(value).append("\n");
    return output;
}

void Engine::open(const string &path) {
    try {
        selectRunner(path, true);
        require(!fields["engine_id"].empty(), "请为此容器启用匹配的引擎");
        require(runner != nullptr,
                fields["reason"].empty()
                    ? fields["engine"] + " 已识别游戏，但暂不支持此格式或场景"
                    : fields["reason"]);
        dispatch(surfaceEvent(OCHA_START));
    } catch (...) {
        releaseSession();
        throw;
    }
}

bool Engine::dispatch(const OchaEvent &event) {
    if (!runner) throw runtime_error("未启动容器");
    if (event.type <= 0 || event.type >= OCHA_EVENT_COUNT) return false;
    if (event.type == OCHA_DOWN || event.type == OCHA_TOUCH || event.type == OCHA_CANCEL) {
        const int phase = event.type == OCHA_DOWN ? OCHA_PHASE_DOWN :
                          event.type == OCHA_TOUCH ? OCHA_PHASE_UP : OCHA_PHASE_CANCEL;
        if (event.device != OCHA_DEV_POINTER || event.phase != phase) return false;
    }
    auto send = [&](Module *m) {
        if (m == runner && webRunner_) {
            if (event.type == OCHA_START)
                return ocha_notify(&host, OCHA_NOTICE_OPEN_WEB, fields.at("entry").c_str());
            return 0;
        }
        const auto handler = m->api.events[event.type];
        if (!handler) return 0;
        auto *session = sessionFor(m);
        if (event.type == OCHA_START) startingRunner_ = m == runner;
        const int result = handler(session, &event);
        if (event.type == OCHA_START) startingRunner_ = false;
        if (result < 0) moduleError(*m, " 运行失败");
        return result;
    };
    const bool input = event.type == OCHA_TOUCH || event.type == OCHA_INPUT;
    if (input || event.type == OCHA_START || event.type == OCHA_SURFACE) {
        for (auto *m : listeners_[event.type])
            if (send(m) > 0 && input)
                return true;
        send(runner);
    } else {
        send(runner);
        for (auto *m : listeners_[event.type])
            send(m);
    }
    if (event.type == OCHA_STOP) {
        releaseSession();
        return false;
    }
    return true;
}
} // namespace ocha
