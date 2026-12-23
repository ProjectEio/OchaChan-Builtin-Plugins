#pragma once
#include "project.hpp"
#include "session.hpp"
#include "image.hpp"
#include "../vendor/duktape/duktape.h"
#include <chrono>
#include <cstddef>

namespace srpgstudio {
// Heap and instruction limits are per instance, including when a save is replayed.
struct Budget {
    using Clock = chrono::steady_clock;
    size_t used = 0;
    unsigned interrupts = 0;
    Clock::time_point until;
    struct alignas(max_align_t) Block {
        size_t bytes;
    };
    static void release(void *data, void *ptr) {
        if (!ptr)
            return;
        auto b = static_cast<Block *>(ptr) - 1;
        static_cast<Budget *>(data)->used -= b->bytes;
        free(b);
    }
    static void *resize(void *data, void *ptr, duk_size_t n) {
        if (!n) {
            release(data, ptr);
            return nullptr;
        }
        auto &used = static_cast<Budget *>(data)->used;
        auto old = ptr ? static_cast<Block *>(ptr) - 1 : nullptr;
        size_t previous = old ? old->bytes : 0;
        if (n > (48u << 20) - used + previous)
            return nullptr;
        auto b = static_cast<Block *>(realloc(old, n + sizeof(Block)));
        if (!b)
            return nullptr;
        used = used - previous + n;
        b->bytes = n;
        return b + 1;
    }
    static void *allocate(void *data, duk_size_t n) { return resize(data, nullptr, n); }
};
extern "C" int srpg_expired(void *data) {
    auto &b = *static_cast<Budget *>(data);
    return !b.interrupts || !--b.interrupts || Budget::Clock::now() > b.until;
}

struct Controls {
    uint16_t held = 0, pressed = 0, x = 0, y = 0;
    bool operator==(const Controls &) const = default;
};
struct Label {
    int x, y, w;
    u32 argb;
    bool center;
    string text;
};

// Only its actual ScriptCall entry points can advance the game.
struct Machine {
    static constexpr int width = 640, height = 480;
    struct Owner : Budget {
        Machine *owner = nullptr;
    } budget;
    duk_context *ctx = nullptr;
    int scene = 0, interruption = 0;
    Controls input;
    int mouseX = 0, mouseY = 0;
    bool mouseVisible = false;
    u32 random = 1;
    size_t pixelsLeft = 0;
    vector<u32> pixels;
    vector<Label> labels;
    string error;
    const Project *project = nullptr;
    bool drawing = false, drawn = false, ended = false, replay = false;
    Machine() = default;
    Machine(const Machine &) = delete;
    ~Machine() {
        if (ctx) {
            budget.interrupts = 0;
            duk_destroy_heap(ctx);
        }
    }
    static Machine &self(duk_context *c) {
        duk_memory_functions funcs;
        duk_get_memory_functions(c, &funcs);
        auto &budget = *static_cast<Budget *>(funcs.udata);
        return *static_cast<Owner &>(budget).owner;
    }
    static int coordinate(duk_context *c, int index) {
        return clamp(duk_require_int(c, index), -32768, 32768);
    }
    int focusX = -1, focusY = -1;
    int target = -1;
    int drawWidth() const { return target < 0 ? width : int(images[target].second.w); }
    int drawHeight() const { return target < 0 ? height : int(images[target].second.h); }
    vector<u32> &surface() { return target < 0 ? pixels : images[target].second.rgba; }
    static duk_ret_t rectangle(duk_context *c) {
        auto &vm = self(c);
        if (!vm.drawing)
            return DUK_RET_ERROR;
        int width = vm.drawWidth(), height = vm.drawHeight();
        bool full = duk_get_current_magic(c) == 1;
        int x = full ? 0 : coordinate(c, 0), y = full ? 0 : coordinate(c, 1);
        int right = full ? width : min(width, x + coordinate(c, 2));
        int bottom = full ? height : min(height, y + coordinate(c, 3));
        x = max(x, 0);
        y = max(y, 0);
        u32 color = duk_require_uint(c, full ? 0 : 4);
        unsigned alpha = clamp(duk_get_int_default(c, full ? 1 : 5, 255), 0, 255);
        if (!alpha || right <= x || bottom <= y)
            return 0;
        size_t count = size_t(right - x) * (bottom - y);
        if (count > vm.pixelsLeft)
            return DUK_RET_RANGE_ERROR;
        vm.pixelsLeft -= count;
        if (vm.target < 0)
            vm.drawn = true;
        if (vm.replay && vm.target < 0)
            return 0;
        u32 rgba = 0xff000000 | ((color & 255) << 16) | (color & 0xff00) | ((color >> 16) & 255);
        if (alpha == 255 && vm.target < 0)
            erase_if(vm.labels, [&](const Label &v) {
                return x <= v.x && y <= v.y && bottom >= v.y + 16 && right >= v.x + v.w;
            });
        for (int row = y; row < bottom; ++row) {
            auto p = vm.surface().data() + row * width;
            if (alpha == 255)
                fill(p + x, p + right, rgba);
            else
                for (int i = x; i < right; ++i) {
                    auto mix = [&](int shift) {
                        return (((rgba >> shift & 255) * alpha +
                                 (p[i] >> shift & 255) * (255 - alpha) + 127) /
                                255)
                               << shift;
                    };
                    p[i] = mix(24) | mix(0) | mix(8) | mix(16);
                }
        }
        return 0;
    }
    // Duktape represents supplementary characters as two CESU-8 units.
    // Join them before handing strings to the UTF-8 host.
    static string labelText(const char *data, size_t length) {
        string result;
        auto p = reinterpret_cast<const u8 *>(data);
        auto unit = [&](size_t i) -> unsigned {
            if (i + 2 >= length || p[i] != 0xed || p[i + 1] < 0xa0 || p[i + 1] > 0xbf ||
                (p[i + 2] & 0xc0) != 0x80)
                return 0;
            return 0xd000u | ((p[i + 1] & 63) << 6) | (p[i + 2] & 63);
        };
        for (size_t i = 0; i < length;) {
            unsigned high = unit(i);
            if (!high) {
                result.push_back(data[i++]);
                continue;
            }
            i += 3;
            unsigned low = unit(i);
            if (high >= 0xdc00 || low < 0xdc00) {
                result += "\xef\xbf\xbd";
                continue;
            }
            i += 3;
            auto cp = 0x10000u + ((high - 0xd800) << 10) + low - 0xdc00;
            result.push_back(char(0xf0 | (cp >> 18)));
            for (int shift : {12, 6, 0})
                result.push_back(char(0x80 | ((cp >> shift) & 63)));
        }
        return result;
    }
    static duk_ret_t text(duk_context *c) {
        auto &vm = self(c);
        if (!vm.drawing || vm.labels.size() >= 256)
            return DUK_RET_RANGE_ERROR;
        bool range = duk_get_current_magic(c) == 1;
        int x = coordinate(c, 0), y = coordinate(c, 1), i = range ? 5 : 2;
        int w = range ? coordinate(c, 2) : width - x;
        int align = range ? duk_require_int(c, 4) : 0;
        if (range)
            y += (coordinate(c, 3) - 16) / 2;
        duk_size_t size = 0;
        auto value = duk_require_lstring(c, i, &size);
        if (size > 4096 || memchr(value, 0, size))
            return DUK_RET_RANGE_ERROR;
        int length = duk_require_int(c, i + 1);
        if (length >= 0)
            w = min(w, length);
        u32 color = duk_require_uint(c, i + 2) & 0xffffffu;
        u32 alpha = clamp(duk_get_int_default(c, i + 3, 255), 0, 255);
        if (!size || !alpha || w <= 0 || x >= width || x + w <= 0 || y >= height || y + 16 <= 0)
            return 0;
        if (align == 2) {
            int extent = min(w, int(duk_get_length(c, i)) * 8);
            x += w - extent;
            w = extent;
        }
        vm.drawn = true;
        vm.labels.push_back({x, y, w, color | (alpha << 24), align == 1, labelText(value, size)});
        return 0;
    }
    static duk_ret_t query(duk_context *c) {
        auto &vm = self(c);
        auto &in = vm.input;
        int id = duk_get_current_magic(c);
        switch (id) {
        case 1:
            duk_push_int(c, width);
            break;
        case 2:
            duk_push_int(c, height);
            break;
        case 3:
        case 4:
        case 5: {
            int k = duk_require_int(c, 0);
            auto keys = id == 4 ? (in.held | in.pressed) : in.pressed;
            duk_push_boolean(c, k >= 0 && k < (id == 5 ? 4 : 12) &&
                                    (keys & (1u << (k + (id == 5 ? 12 : 0)))));
            break;
        }
        case 6:
            duk_push_int(c, vm.mouseX);
            break;
        case 7:
            duk_push_int(c, vm.mouseY);
            break;
        case 23:
            vm.mouseVisible = true;
            vm.mouseX = clamp(coordinate(c, 0), 0, width - 1);
            vm.mouseY = clamp(coordinate(c, 1), 0, height - 1);
            return 0;
        case 27:
            // The host draws the keyboard focus indicator outside the game's art.
            if (!vm.replay && vm.drawing) {
                int x = coordinate(c, 0), y = coordinate(c, 1);
                vm.focusX = x;
                vm.focusY = y;
            }
            return 0;
        case 26:
            vm.interruption = duk_require_int(c, 0);
            return 0;
        case 24:
            duk_push_boolean(c, !vm.project->saveFolder.empty());
            break;
        case 25: {
            const char *name = duk_require_string(c, 0);
            auto it = vm.project->textFiles.find(lower(name));
            if (it == vm.project->textFiles.end())
                return DUK_RET_REFERENCE_ERROR;
            duk_push_lstring(c, it->second.data(), it->second.size());
            return 1;
        }
        case 8:
        case 9:
            vm.random = vm.random * 1664525u + 1013904223u;
            if (id == 8)
                duk_push_int(c, vm.random >> 17);
            else
                duk_push_number(c, double(vm.random) / 4294967296.);
            break;
        case 10:
            duk_push_uint(c, vm.project->version);
            break;
        case 19:
        case 20:
            duk_push_heap_stash(c);
            duk_get_prop_string(c, -1, id == 19 ? "config" : "user");
            break;
        case 22:
            duk_push_heap_stash(c);
            duk_get_prop_string(c, -1, "material");
            break;
        case 11:
            duk_push_heap_stash(c);
            duk_get_prop_string(c, -1, "graphics");
            break;
        case 12:
            return 0;
        case 18:
            duk_push_true(c);
            break;
        case 15:
            duk_push_int(c, 64);
            break;
        case 16:
            duk_push_int(c, 24);
            break;
        case 17:
            duk_push_int(c, 32);
            break;
        case 13:
            duk_push_int(c, 16);
            break;
        case 14:
            duk_push_uint(c, min<duk_size_t>(duk_get_length(c, 0), 4096) * 8);
            break;
        default:
            duk_push_int(c, 0);
            break;
        }
        return 1;
    }
    static void bind(duk_context *c, const char *name, int op, duk_c_function fn = query) {
        duk_push_c_function(c, fn, DUK_VARARGS);
        duk_set_magic(c, -1, op);
        duk_put_prop_string(c, -2, name);
    }
    // Material handles address only files listed by the import host. A JS
    // property is an integer index, never an address or a host path.
    static duk_ret_t picture(duk_context *c) {
        auto &vm = self(c);
        int op = duk_get_current_magic(c);
        if (op == 8) {
            if (!vm.drawing || vm.target >= 0)
                return DUK_RET_ERROR;
            duk_get_prop_string(c, 0,
                                "\xff"
                                "id");
            u32 id = duk_require_uint(c, -1);
            if (id >= vm.images.size() || !vm.images[id].first.empty())
                return DUK_RET_RANGE_ERROR;
            vm.target = int(id);
            auto &target = vm.images[id].second.rgba;
            fill(target.begin(), target.end(), 0u);
            return 0;
        }
        if (op == 9) {
            if (vm.target < 0)
                return DUK_RET_ERROR;
            vm.target = -1;
            return 0;
        }
        if (op == 0 || op == 7 || op == 11) {
            int id;
            if (op == 7) {
                int w = coordinate(c, 0), h = coordinate(c, 1);
                if (w <= 0 || h <= 0 || vm.images.size() >= 256 ||
                    u32(w * h) > (8u << 20) - vm.imagePixels)
                    return DUK_RET_RANGE_ERROR;
                id = int(vm.images.size());
                vm.images.emplace_back(string{}, Image{u32(w), u32(h), vector<u32>(w * h)});
                vm.imagePixels += w * h;
            } else {
                duk_size_t a = 0, b = 0;
                auto folder = duk_require_lstring(c, 0, &a);
                auto name = duk_require_lstring(c, 1, &b);
                if (a > 512 || b > 512 || !b || memchr(folder, 0, a) || memchr(name, 0, b))
                    return DUK_RET_RANGE_ERROR;
                id = vm.findImage(folder, name, op == 11);
            }
            if (id < 0)
                return DUK_RET_REFERENCE_ERROR;
            duk_push_object(c);
            duk_push_int(c, id);
            duk_put_prop_string(c, -2,
                                "\xff"
                                "id");
            if (op == 7)
                bind(c, "isCacheAvailable", 10, picture);
            bind(c, "getWidth", 1, picture);
            bind(c, "getHeight", 2, picture);
            bind(c, "setAlpha", 3, picture);
            bind(c, "draw", 4, picture);
            bind(c, "drawParts", 5, picture);
            bind(c, "drawStretchParts", 6, picture);
            return 1;
        }
        duk_push_this(c);
        duk_get_prop_string(c, -1,
                            "\xff"
                            "id");
        auto id = duk_require_uint(c, -1);
        if (id >= vm.images.size())
            return DUK_RET_RANGE_ERROR;
        duk_pop(c);
        if (op == 10) {
            duk_push_boolean(c, 1);
            return 1;
        }
        if (vm.target == int(id))
            return DUK_RET_ERROR;
        int width = vm.drawWidth(), height = vm.drawHeight();
        auto &img = vm.images[id].second;
        if (op == 1 || op == 2) {
            duk_push_uint(c, op == 1 ? img.w : img.h);
            return 1;
        }
        if (op == 3) {
            duk_push_int(c, clamp(duk_require_int(c, 0), 0, 255));
            duk_put_prop_string(c, -2,
                                "\xff"
                                "alpha");
            return 0;
        }
        if (!vm.drawing)
            return DUK_RET_ERROR;
        duk_get_prop_string(c, -1,
                            "\xff"
                            "alpha");
        u32 opacity = duk_get_uint_default(c, -1, 255);
        duk_pop_2(c);
        int x = coordinate(c, 0), y = coordinate(c, 1), sx = 0, sy = 0, sw = int(img.w),
            sh = int(img.h);
        if (op != 4) {
            int start = op == 5 ? 2 : 4;
            sx = coordinate(c, start);
            sy = coordinate(c, start + 1);
            sw = coordinate(c, start + 2);
            sh = coordinate(c, start + 3);
        }
        int w = op == 6 ? coordinate(c, 2) : sw, h = op == 6 ? coordinate(c, 3) : sh;
        if (sx < 0 || sy < 0 || sw < 1 || sh < 1 || sx + sw > int(img.w) || sy + sh > int(img.h) ||
            w < 1 || h < 1)
            return DUK_RET_RANGE_ERROR;
        int x0 = max(0, x), x1 = min(width, x + w), y0 = max(0, y), y1 = min(height, y + h);
        if (x1 <= x0 || y1 <= y0 || !opacity)
            return 0;
        size_t count = size_t(x1 - x0) * (y1 - y0);
        if (count > vm.pixelsLeft)
            return DUK_RET_RANGE_ERROR;
        vm.pixelsLeft -= count;
        if (vm.target < 0)
            vm.drawn = true;
        if (vm.replay && vm.target < 0)
            return 0;
        for (int row = y0; row < y1; ++row) {
            size_t src = size_t(sy + int64_t(row - y) * sh / h) * img.w + sx;
            for (int col = x0; col < x1; ++col) {
                u32 s = img.rgba[src + int64_t(col - x) * sw / w];
                auto &dest = vm.surface()[row * width + col];
                u32 alpha = (s >> 24) * opacity / 255;
                // Native decoders return premultiplied RGBA.
                auto mix = [&](int shift) {
                    return min(255u, (((s >> shift & 255) * opacity +
                                       (dest >> shift & 255) * (255 - alpha) + 127) /
                                      255))
                           << shift;
                };
                dest = mix(24) | mix(0) | mix(8) | mix(16);
            }
        }
        return 0;
    }
    vector<pair<string, Image>> images;
    u32 imagePixels = 0;
    int findImage(string folder, string name, bool graphics) {
        auto key = lower(folder.empty() ? name : folder + "/" + name);
        if (!graphics)
            key = "material/" + key;
        auto file = project->materials.find(key);
        if (file == project->materials.end())
            return -1;
        for (size_t i = 0; i < images.size(); ++i)
            if (images[i].first == key)
                return int(i);
        if (images.size() >= 256 || imagePixels >= 8u << 20)
            return -1;
        auto raw = file->second.read(16u << 20);
        Image img;
        if (!(key.ends_with(".bmp") ? loadBitmap(raw, img) : decodePicture(raw, img)))
            return -1;
        if (img.rgba.size() > (8u << 20) - imagePixels)
            return -1;
        imagePixels += u32(img.rgba.size());
        images.emplace_back(std::move(key), std::move(img));
        return int(images.size() - 1);
    }
    static duk_ret_t settings(duk_context *c) {
        auto &cfg = self(c).project->config;
        int op = duk_get_current_magic(c);
        if (op >= 0 && op < 5) {
            int n = duk_require_int(c, 0);
            constexpr int limits[] = {8, 7, 11, 4, 27};
            if (n < 0 || n >= limits[op])
                return DUK_RET_RANGE_ERROR;
            if (op == 4)
                duk_push_boolean(c, cfg.extension[Config::options[n]] != 0);
            else if (op == 0)
                duk_push_boolean(c, cfg.values[n] != 0);
            else {
                constexpr int starts[] = {0, 8, 15, 27};
                duk_push_uint(c, cfg.values[starts[op] + n]);
            }
        } else if (op == 5)
            duk_push_uint(c, cfg.values[26]);
        else if (op >= 6 && op <= 9) {
            const auto &v = op == 9 ? cfg.voice : cfg.titles[op - 6];
            duk_push_lstring(c, v.data(), v.size());
        } else if (op == 10)
            duk_push_boolean(c, cfg.extension[9] != 0);
        else
            duk_push_int(c, int(cfg.extension[op - 20]));
        return 1;
    }
    static void installConfig(duk_context *c) {
        duk_push_object(c);
        bind(c, "isGameOptionOn", 0, settings);
        bind(c, "getMaxValue", 1, settings);
        bind(c, "getMaxParameter", 2, settings);
        bind(c, "getBattleValue", 3, settings);
        bind(c, "getResolutionIndex", 5, settings);
        bind(c, "getWindowTitle", 6, settings);
        bind(c, "getGameTitle", 7, settings);
        bind(c, "getStaffRollString", 8, settings);
        duk_put_prop_string(c, -2, "config");
        duk_push_object(c);
        bind(c, "isUserOptionOn", 4, settings);
        bind(c, "getVoiceCategoryName", 9, settings);
        bind(c, "isDemoMapSoundEnabled", 10, settings);
        bind(c, "getVoiceExtIndex", 20, settings);
        bind(c, "getCriticalFactor", 25, settings);
        bind(c, "getEffectiveFactor", 26, settings);
        bind(c, "getSupportRange", 28, settings);
        bind(c, "getDemoMapId", 37, settings);
        bind(c, "getLowExperienceFactor", 48, settings);
        bind(c, "getHighExperienceFactor", 49, settings);
        duk_put_prop_string(c, -2, "user");
    }
    static void install(duk_context *c) {
        duk_push_heap_stash(c);
        duk_push_object(c);
        bind(c, "createCacheGraphics", 7, picture);
        bind(c, "setRenderCache", 8, picture);
        bind(c, "resetRenderCache", 9, picture);
        bind(c, "fill", 1, rectangle);
        bind(c, "fillRange", 0, rectangle);
        bind(c, "drawText", 0, text);
        bind(c, "drawTextRange", 1, text);
        bind(c, "getTextHeight", 13);
        bind(c, "getTextWidth", 14);
        duk_put_prop_string(c, -2, "graphics");
        duk_push_object(c);
        bind(c, "createImage", 0, picture);
        duk_put_prop_string(c, -2, "material");
        bool config = self(c).project->config.present;
        if (config)
            installConfig(c);
        duk_pop(c);
        duk_push_object(c);
        if (config) {
            bind(c, "getConfigInfo", 19);
            bind(c, "getUserExtension", 20);
        }
        bind(c, "getCurrentScene", 0);
        bind(c, "getViewportX", 0);
        bind(c, "getViewportY", 0);
        bind(c, "getGameAreaWidth", 1);
        bind(c, "getGameAreaHeight", 2);
        bind(c, "isInputAction", 3);
        bind(c, "isInputState", 4);
        bind(c, "isMouseAction", 5);
        bind(c, "setMousePos", 23);
        bind(c, "getMouseX", 6);
        bind(c, "getMouseY", 7);
        bind(c, "getRandomNumber", 8);
        bind(c, "getScriptVersion", 10);
        // Standard dimensions from the Script/constants GraphicsFormat defaults.
        bind(c, "isHighPerfMode", 18); // The host advances at 60 Hz.
        bind(c, "getCharChipWidth", 15);
        bind(c, "getCharChipHeight", 15);
        bind(c, "getIconWidth", 16);
        bind(c, "getIconHeight", 16);
        bind(c, "getMapChipWidth", 17);
        bind(c, "getMapChipHeight", 17);
        bind(c, "getMaterialManager", 22);
        bind(c, "getGraphicsManager", 11);
        bind(c, "drawAsyncEventData", 12);
        duk_put_global_string(c, "root");
    }
    static duk_ret_t boot(duk_context *c, void *ptr) {
        auto &vm = *static_cast<Machine *>(ptr);
        duk_push_global_object(c);
        for (auto key : {"Duktape", "Date"})
            duk_del_prop_string(c, -1, key);
        duk_pop(c);
        duk_get_global_string(c, "Math");
        bind(c, "random", 9);
        duk_pop(c);
        for (auto &file : vm.project->scripts) {
            duk_push_string(c, file.path.c_str());
            duk_compile_lstring_filename(c, 0, file.source.data(), file.source.size());
            duk_call(c, 0);
            duk_pop(c);
        }
        if (duk_get_global_string(c, "ScriptCall_Initialize")) {
            duk_push_object(c);
            duk_call(c, 1);
        }
        duk_pop(c);
        install(c);
        installSession(c, vm.project->db, query, picture);
        duk_get_global_string(c, "ScriptCall_Setup");
        duk_call(c, 0);
        duk_pop(c);
        sessionTransition(c);
        duk_get_global_string(c, "ScriptCall_Enter");
        duk_push_int(c, 0);
        duk_push_int(c, -1);
        duk_call(c, 2);
        if (!duk_require_boolean(c, -1))
            return DUK_RET_ERROR;
        return 0;
    }
    static duk_ret_t step(duk_context *c, void *ptr) {
        auto &vm = *static_cast<Machine *>(ptr);
        int command = sessionTransition(c, -2);
        duk_get_global_string(c, "ScriptCall_Move");
        duk_push_int(c, command < 0 ? vm.scene : 10);
        duk_push_int(c, command);
        duk_call(c, 2);
        // TitleScene._moveFlow advances the cycle without an explicit return.
        int result = duk_is_undefined(c, -1) ? 200 : duk_require_int(c, -1);
        if (result != 200 && result != 800)
            return DUK_RET_RANGE_ERROR;
        duk_pop(c);
        int transition = sessionTransition(c);
        vm.ended = transition == -2 || (result == 800 && transition == -1 && command < 0);
        if (transition >= 0) {
            vm.scene = transition;
            duk_get_global_string(c, "ScriptCall_Enter");
            duk_push_int(c, vm.scene);
            duk_push_int(c, -1);
            duk_call(c, 2);
            if (!duk_require_boolean(c, -1))
                return DUK_RET_ERROR;
            duk_pop(c);
        }
        vm.focusX = vm.focusY = -1;
        vm.drawing = true;
        for (int layer = 0; layer < 2; ++layer) {
            duk_get_global_string(c, "ScriptCall_Draw");
            duk_push_int(c, vm.scene);
            duk_push_int(c, layer);
            duk_push_int(c, -1);
            duk_call(c, 3);
            duk_pop(c);
            if (vm.target >= 0)
                return DUK_RET_ERROR;
            sessionTransition(c, layer);
        }
        vm.drawing = false;
        return 0;
    }
    bool checked(duk_safe_call_function fn, int ms, unsigned limit) {
        budget.until = Budget::Clock::now() + chrono::milliseconds(ms);
        budget.interrupts = limit;
        auto code = duk_safe_call(ctx, fn, this, 0, 1);
        if (code != DUK_EXEC_SUCCESS) {
            drawing = false;
            const char *message = duk_safe_to_string(ctx, -1);
            for (size_t i = 0; i < 192 && message[i]; ++i)
                error.push_back(message[i] >= 32 && message[i] <= 126 ? message[i] : '?');
        }
        duk_pop(ctx);
        return code == DUK_EXEC_SUCCESS && budget.interrupts &&
               Budget::Clock::now() <= budget.until;
    }
    bool start(const Project &data) {
        project = &data;
        random = data.fingerprint;
        budget.owner = this;
        ctx = duk_create_heap(Budget::allocate, Budget::resize, Budget::release,
                              static_cast<Budget *>(&budget), nullptr);
        pixels.resize(width * height);
        return ctx && checked(boot, 1800, 128) && tick({}) && drawn && !ended;
    }
    bool tick(Controls state, bool skip = false) {
        if (ended)
            return false;
        interruption = 0;
        input = state;
        if (state.pressed & 0x3000) {
            mouseX = state.x;
            mouseY = state.y;
        }
        replay = skip;
        pixelsLeft = width * height * 16;
        drawn = false;
        labels.clear();
        if (!skip)
            fill(pixels.begin(), pixels.end(), 0xff000000);
        return checked(step, 150, 12);
    }
};
} // namespace srpgstudio
