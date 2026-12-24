#pragma once
#include "audio_state.hpp"
#include "sprites.hpp"
#include "string_ops.hpp"
#include "console.hpp"
#include "dimensions.hpp"
#include "config_streams.hpp"
#include "fontout.hpp"
#include "settings.hpp"
#include <bit>
#include <cmath>
#include <span>
#include <utility>

namespace ocha::majiro {

// MajiroObj format (MajiroTools, Format: Mjo script). X1 and V1 have the
// same instruction layout. X1 serializes words with the fixed CRC32 table.
struct Program {
    Bytes data;
    unordered_map<u32, u32> functions;
    size_t pos = 0;
    bool load(const Archive &arc, const string &name) {
        data = arc.read(name, 8u << 20);
        if (data.size() < 32 || scriptKind(data.data()).empty())
            return false;
        u32 count = le(data.data() + 24);
        if (count > (data.size() - 32) / 8 || count > 65536)
            return false;
        size_t start = 32 + 8 * count;
        u32 n = le(data.data() + start - 4);
        if (!n || n > data.size() - start)
            return false;
        pos = le(data.data() + 16);
        functions.clear();
        for (u32 i = 0; i < count; ++i) {
            auto row = data.data() + 28 + 8 * i;
            if (le(row + 4) < n)
                functions[le(row)] = le(row + 4);
        }
        if (pos >= n)
            return false;
        bool x1 = data[9] == 'X';
        data.erase(data.begin(), data.begin() + start);
        data.resize(n);
        if (x1) {
            static constexpr auto table = [] {
                array<u32, 256> t{};
                for (u32 i = 0; i < 256; ++i) {
                    u32 v = i;
                    for (int b = 0; b < 8; ++b)
                        v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
                    t[i] = v;
                }
                return t;
            }();
            for (u32 i = 0; i < n; ++i)
                data[i] ^= u8(table[(i / 4) & 255] >> (8 * (i % 4)));
        }
        return true;
    }
};

struct Script {
    shared_ptr<const Program> program;
    span<const u8> data;
    size_t pos = 0;
    bool valid = true;
    bool load(const Archive &arc, const string &name, u32 function = 0) {
        if (auto it = arc.programs.find(name); it != arc.programs.end())
            program = it->second;
        else {
            auto item = make_shared<Program>();
            if (!item->load(arc, name))
                return false;
            // Bound the idle library cache. A live frame retains its code even
            // when eviction occurs in a nested call.
            size_t cost = item->data.capacity() + item->functions.size() * 40;
            if (arc.codeBytes + cost > (24u << 20) || arc.programs.size() >= 192) {
                arc.programs.clear();
                arc.codeBytes = 0;
            }
            arc.codeBytes += cost;
            arc.programs.emplace(name, item);
            program = std::move(item);
        }
        pos = program->pos;
        if (function) {
            auto it = program->functions.find(function);
            if (it == program->functions.end())
                return false;
            pos = it->second;
        }
        data = program->data;
        return valid = pos < data.size();
    }
    bool skip(size_t n) {
        if (n > data.size() - pos)
            return valid = false;
        pos += n;
        return true;
    }
    u32 word() { return skip(2) ? le16(&data[pos - 2]) : 0; }
    u32 dword() { return skip(4) ? le(&data[pos - 4]) : 0; }
    string str() {
        u32 n = word();
        if (!n || !skip(n))
            return {};
        return utf8({reinterpret_cast<const char *>(&data[pos - n]), n - (data[pos - 1] == 0)});
    }
    void jump(int32_t delta) {
        int64_t p = int64_t(pos) + delta;
        if (p < 0 || p >= int64_t(data.size()))
            valid = false;
        else
            pos = size_t(p);
    }
};

using Elements = map<array<u32, 5>, Value>;
struct Frame {
    Script code;
    string file;
    vector<Value> stack;
    vector<Value> args;
    Elements elements;
    unordered_map<u32, Value> locals;
    int selector = 0;
    static constexpr size_t unset = SIZE_MAX;
    struct Handler {
        size_t pc = unset, depth = 0;
    };
    array<Handler, 3> clicks{};
    size_t cleanup = unset, branch = unset;
    bool returns = false, exiting = false, unwind = false;
    Value exitValue;
    bool initialize = false;
    Value pop() {
        if (stack.empty())
            return {};
        Value a = std::move(stack.back());
        stack.pop_back();
        return a;
    }
};

struct MovieCommand {
    string name;
    int x = 0, y = 0, w = 0, h = 0;
    int volume = 1000;
    bool waiting = false;

    bool playing() const { return !name.empty(); }
    void stop() {
        name.clear();
        waiting = false;
    }
};

struct Player {
    const Archive *arc = nullptr;
    vector<Frame> frames;
    unordered_map<u32, Value> globals;
    Elements elements;
    Dimensions dimensions;
    ConfigStreams streams;
    Settings settings;
    set<string> viewed;
    struct SavePoint {
        string text, file;
        size_t offset = 0;
        Bookmark mark;
    } checkpoint;
    unordered_map<int, string> saveInfo;
    u32 unsupported = 0;
    bool presentWait = false;
    bool keyWait = false, keyResult = false, releaseWait = false;
    bool sendKey(int mask) {
        if (!keyWait || mask < 1 || mask > 63 || mark.count + 2 > mark.answers.size() ||
            frames.empty())
            return false;
        // Button number 3 is reserved for a raw mk_wait response.
        mark.answers[mark.count++] = 0xe0;
        mark.answers[mark.count++] = u8(mask);
        if (keyResult)
            frames.back().stack.emplace_back(mask);
        settings.pressed = 0;
        keyWait = keyResult = false;
        return true;
    }
    FontOut lettering;
    set<string> libraries;
    string origin;
    bool initialized = false;
    string text;
    Picture scene;
    Console console;
    vector<Choice> choices, regions;
    enum class Menu { None, Load, Save, Config, Confirm, Exit };
    Menu request = Menu::None;
    string highlight, pushed, prompt, transfer;
    MovieCommand movie;
    AudioState audio;
    Sprites sprites;
    int waitMs = 0, waitElapsed = 0;
    unsigned clock = 0;
    u32 randomState = 1;
    int effectSpeed = 1000;
    bool inputWait = false, saveEnabled = true, saveMenu = true;
    // These are script contexts on the VM clock. They share drawing pages,
    // ordinary globals and audio, but keep their own stack and thread variables.
    struct Context {
        int parent = 0, delay = 0;
        bool cancelled = false, done = false;

        vector<Frame> calls;
        unordered_map<u32, Value> vars;
        Elements cells;
        FontOut lettering;
        string cleanupScript;
        u32 cleanup = 0;
    };
    unordered_map<u32, Value> threadVars, persistent;
    Elements threadCells;
    map<int, Context> contexts;
    int current = 1, serial = 1;
    bool yielded = false;
    bool exists(int id) const {
        if (id == 1)
            return !ended;
        auto it = contexts.find(id);
        return it != contexts.end() && !it->second.cancelled && !it->second.done;
    }
    void cancel(int id) {
        if (id == 1) {
            ended = true;
            return;
        }
        auto it = contexts.find(id);
        if (it == contexts.end() || it->second.cancelled)
            return;
        it->second.cancelled = true;
        it->second.delay = 0;
        for (auto &[i, c] : contexts)
            if (c.parent == id)
                cancel(i);
    }
    const string *resolve(u32 id) const {
        if (frames.empty() || !id)
            return nullptr;
        auto &scope = frames.back();
        return scope.code.program->functions.contains(id) ? &scope.file : arc->owner(id);
    }
    int spawn(const vector<Value> &args, bool child) {
        if (args.empty() || contexts.size() >= 64 || serial >= 1000000)
            return 0;
        u32 id = u32(args.front().i);
        auto name = resolve(id);
        Frame f;
        if (!name || !f.code.load(*arc, *name, id))
            return 0;
        f.file = *name;
        f.args.assign(args.begin() + 1, args.end());
        auto &ctx = contexts[++serial];
        ctx.calls.push_back(std::move(f));
        ctx.parent = child ? current : 0;
        return serial;
    }
    // Libraries register several dozen handlers on a single paint event.
    // Bound the total suspended stacks separately from the bytecode budget.
    static constexpr size_t maxFrames = 128;
    struct EventHook {
        string event, file;
        int thread = 0;
        u32 function = 0;
    };
    vector<EventHook> hooks;
    void registerEvent(u32 command, const vector<Value> &args) {
        if (args.size() != 2 || args[0].s.empty() || args[0].s.size() > 256) {
            failed = true;
            return;
        }
        u32 id = u32(args[1].i);
        auto file = resolve(id);
        if (!file) {
            failed = true;
            return;
        }
        if (command == 0xa93c9856) {
            erase_if(hooks, [&](const EventHook &h) {
                return h.thread == current && h.function == id && h.event == args[0].s &&
                       h.file == *file;
            });
            return;
        }
        if (hooks.size() >= 512) {
            failed = true;
            return;
        }
        hooks.insert(command == 0x078a756e ? hooks.begin() : hooks.end(),
                     EventHook{args[0].s, *file, current, id});
    }
    void emitEvent(const vector<Value> &args, bool single, bool result) {
        size_t at = single ? 1 : 0;
        if (args.size() <= at || args[at].s.empty()) {
            failed = true;
            return;
        }
        if (result)
            frames.back().stack.emplace_back(0);
        for (size_t i = 0; i < hooks.size(); ++i) {
            const auto &h = hooks[single ? hooks.size() - 1 - i : i];
            if (h.event != args[at].s)
                continue;
            int to = single ? (args[0].i == -1 ? current : args[0].i) : h.thread;
            if (!exists(to))
                continue;
            // A running worker has exchanged its stack with the main thread.
            auto &stack = to == current ? frames : contexts.at(to == 1 ? current : to).calls;
            if (stack.size() >= maxFrames) {
                failed = true;
                return;
            }
            Frame next;
            next.file = h.file;
            if (!next.code.load(*arc, h.file, h.function)) {
                failed = true;
                return;
            }
            next.args.assign(args.begin() + at + 1, args.end());
            stack.push_back(std::move(next));
            if (to != 1 && to != current)
                contexts.at(to).delay = 0;
        }
    }
    // A menu index always fits in seven bits. High-bit records in the same
    // answer stream preserve the precise input boundary for a bsel jump,
    // including several waits on a single page. Old saves contain only menus.
    unsigned opportunity = 0, lastClick = 0;
    size_t listener(unsigned button) const {
        if (button >= 3 || !choices.empty())
            return SIZE_MAX;
        for (size_t i = frames.size(); i > 0; --i) {
            const auto &f = frames[i - 1];
            if (!f.exiting && f.clicks[button].pc != Frame::unset)
                return i - 1;
        }
        return SIZE_MAX;
    }
    bool click(unsigned button) {
        size_t i = listener(button);
        if (i == SIZE_MAX || opportunity <= lastClick)
            return false;
        auto &f = frames[i];
        auto target = f.clicks[button];
        unsigned delta = opportunity - lastClick;
        array<u8, 6> bytes{};
        size_t n = 1;
        bytes[0] = u8(0x80 | (button << 5) | min(delta, 31u));
        if (delta >= 31) {
            delta -= 31;
            do {
                bytes[n++] = u8((delta & 127) | (delta >= 128 ? 0x80 : 0));
                delta >>= 7;
            } while (delta);
        }
        if (mark.count + n > mark.answers.size() || f.stack.size() < target.depth)
            return false;
        copy_n(bytes.begin(), n, mark.answers.begin() + mark.count);
        mark.count += u32(n);
        lastClick = opportunity;
        f.stack.resize(target.depth);
        f.code.pos = target.pc;
        f.clicks = {};
        for (size_t j = i + 1; j < frames.size(); ++j) {
            frames[j].returns = false;
            frames[j].unwind = true;
        }
        return true;
    }
    bool replayClick(const Bookmark &saved) {
        size_t i = mark.count;
        if (i >= saved.count || saved.answers[i] < 128)
            return true;
        unsigned code = saved.answers[i++];
        if (code == 0xe0)
            return !keyWait || (i < saved.count && sendKey(saved.answers[i]));
        unsigned delta = code & 31;
        if (delta == 31) {
            for (unsigned shift = 0;; shift += 7) {
                if (i >= saved.count || shift > 21)
                    return false;
                unsigned b = saved.answers[i++];
                delta += (b & 127) << shift;
                if (!(b & 128))
                    break;
            }
        }
        if (!delta || opportunity - lastClick > delta)
            return false;
        if (opportunity - lastClick < delta)
            return true;
        return click((code >> 5) & 3) && mark.count == i;
    }

    void leave() {
        auto &frame = frames.back();
        auto result = frame.exiting ? std::move(frame.exitValue) : frame.pop();
        if (frame.cleanup != Frame::unset) {
            frame.exiting = true;
            frame.exitValue = std::move(result);
            frame.code.pos = exchange(frame.cleanup, Frame::unset);
            return;
        }
        bool reset = frame.initialize;
        bool push = frame.returns;
        frames.pop_back();
        if (reset)
            emitEvent({current, string("HOT_RESET"), 0, string{}, 0}, true, false);
        if (!frames.empty() && push)
            frames.back().stack.emplace_back(std::move(result));
    }
    void resume(int id, Context &task) {
        if (task.cancelled) {
            for (auto &f : task.calls)
                f.unwind = !f.exiting;
            task.cancelled = false;
        }
        current = id;
        frames.swap(task.calls);
        threadVars.swap(task.vars);
        threadCells.swap(task.cells);
        swap(lettering, task.lettering);
        int delay = exchange(waitMs, 0);
        bool input = exchange(inputWait, false);
        bool waitingFilm = exchange(movie.waiting, false);
        auto options = std::move(choices);
        choices.clear();
        yielded = false;
        for (unsigned n = 0; !failed && !frames.empty() && !task.cancelled && !ended; ++n) {
            if (n >= 250000) {
                failed = true;
                break;
            }
            if (exchange(frames.back().unwind, false)) {
                leave();
                continue;
            }
            if (tick() || yielded)
                break;
        }
        if (!choices.empty() || inputWait || movie.waiting)
            failed = true;
        task.delay = waitMs;
        if (yielded && !task.delay)
            task.delay = 1;
        yielded = false;
        choices = std::move(options);
        waitMs = delay;
        inputWait = input;
        movie.waiting = waitingFilm;
        threadCells.swap(task.cells);
        swap(lettering, task.lettering);
        threadVars.swap(task.vars);
        frames.swap(task.calls);
        current = 1;
        if (task.calls.empty()) {
            task.delay = 0;
            if (task.cleanup) {
                Frame cleanup;
                cleanup.file = task.cleanupScript;
                if (!cleanup.code.load(*arc, cleanup.file, task.cleanup)) {
                    failed = true;
                    return;
                }
                task.cleanup = 0;
                task.calls.push_back(std::move(cleanup));
            } else {
                task.done = true;
                erase_if(hooks, [id](const EventHook &h) { return h.thread == id; });
                for (auto &[other, c] : contexts)
                    if (c.parent == id)
                        cancel(other);
            }
        }
    }
    bool scheduled() const {
        return any_of(contexts.begin(), contexts.end(),
                      [](const auto &kv) { return kv.second.delay < INT32_MAX; });
    }
    void advanceContexts(int ms) {
        int passes = 0;
        while (!contexts.empty() && !failed && !ended) {
            int until = INT32_MAX;
            for (auto &[id, c] : contexts) {
                if (!c.delay || c.cancelled) {
                    if (++passes > 32768) {
                        failed = true;
                        return;
                    }
                    resume(id, c);
                    if (failed || ended)
                        return;
                }
                until = min(until, c.cancelled ? 0 : c.delay);
            }
            erase_if(contexts, [](auto &item) { return item.second.done; });
            if (contexts.empty() || (until > 0 && !ms))
                break;
            int dt = min(until, ms);
            if (dt > 0) {
                audio.advance(dt);
                sprites.update(scene, dt);
                clock += unsigned(dt);
                for (auto &[id, c] : contexts)
                    if (c.delay != INT32_MAX)
                        c.delay -= dt;
                ms -= dt;
            }
        }
        audio.advance(ms);
        sprites.update(scene, ms);
        clock += unsigned(ms);
    }
    bool waiting() const { return movie.waiting || waitMs > 0 || inputWait; }
    void animate(int ms) {
        if (ms <= 0 || presentWait)
            return;
        if (waitMs > 0) {
            ms = min(ms, waitMs - waitElapsed);
            waitElapsed += ms;
        }
        advanceContexts(ms);
    }
    bool restored = false;
    // The script library can replace the sprite associated with a system
    // layer. Read the live handle instead of retaining a pointer across a
    // page change. Positions exposed to the console are relative to its rect.
    int layer(Plane role) const {
        static constexpr u32 symbols[] = {0x52e18436, 0xe611b961, 0xc2af58a0, 0x7a27926f};
        const auto &bank = role == Plane::Background ? globals : persistent;
        auto i = bank.find(symbols[size_t(role)]);
        return i == bank.end() ? 0 : i->second.i;
    }
    Sprite placement(Plane role) const {
        int slot = layer(role);
        auto pos = scene.sprites.find(slot);
        if (pos == scene.sprites.end() || (role != Plane::Message && role != Plane::Background))
            return scene.plane(role);
        auto sp = pos->second;
        if (role == Plane::Message) {
            if (sp.x > SpriteState::parking / 2)
                sp.x -= SpriteState::parking;
            if (sp.y > SpriteState::parking / 2)
                sp.y -= SpriteState::parking;
        } else if (auto part = scene.tiles.find(slot); part != scene.tiles.end()) {
            sp.x -= part->second.clip.w * sp.scaleX * max(sp.anchorX, 0.f);
            sp.y -= part->second.clip.h * sp.scaleY * max(sp.anchorY, 0.f);
        }
        return sp;
    }
    bool graphicMenu() const {
        return !choices.empty() && all_of(choices.begin(), choices.end(), [](const Choice &c) {
            return c.label.empty() && c.w > 0 && c.h > 0;
        });
    }
    Bookmark mark;
    bool ended = false, failed = false;
    int width = 1024, height = 576;
    // A long scenario can execute hundreds of millions of instructions.
    // Charge instructions between host yields, not against the life of a game.
    static constexpr int64_t perSlice = 1000000;
    int64_t budget = perSlice;

    bool enter(string name, u32 function = 0, bool returns = false) {
        name = resourceName(name);
        if (!name.ends_with(".mjo"))
            name += ".mjo";
        if (frames.size() >= maxFrames)
            return false;
        Frame next;
        if (!next.code.load(*arc, name, function))
            return false;
        next.file = name;
        next.returns = returns;
        frames.push_back(std::move(next));
        return true;
    }

    bool start(const Archive &files, const string &entry) {
        *this = {};
        arc = &files;
        // Built-in globals published by the standard script library.
        if (!enter(entry))
            return false;
        origin = frames.front().file;
        constexpr u32 init = 0xb1bb8adc;
        initialized = frames.back().code.program->functions.contains(init);
        if (!initialized)
            globals[0x52e18436] = handle(Plane::Background); // @spr2@PIC
        persistent[0xe611b961] = handle(Plane::Message);     // #spr@CONSOLE
        persistent[0xc2af58a0] = handle(Plane::Speaker);     // #name_spr@CONSOLE
        persistent[0x7a27926f] = handle(Plane::Face);        // #face_spr@CONSOLE
        const auto &env = arc->environment;
        int w = runtime::parseInt(setting(env, "CLIENT_WIDTH").c_str());
        int h = runtime::parseInt(setting(env, "CLIENT_HEIGHT").c_str());
        if (w > 0 && w <= 8192 && h > 0 && h <= 8192) {
            width = w;
            height = h;
        }
        if (initialized) {
            if (!enter(entry, init))
                return false;
            frames.back().initialize = true;
        }
        return step();
    }

    void select(vector<Value> &args, size_t skip) {
        if (args.size() <= skip || args.size() - skip > 12) {
            failed = true;
            return;
        }
        int count = int(args.size() - skip);
        for (int i = 0; i < count; ++i) {
            const string &label = args[skip + i].s;
            if (!label.empty())
                choices.push_back({label, i + 1});
        }
        if (choices.empty())
            failed = true;
    }

    void wait(const vector<Value> &args) {
        if (args.size() != 1 || args[0].i < -2 || args[0].i > 600000) {
            failed = true;
            return;
        }
        // The movie owns the playback clock until its wait is released.
        if (movie.playing())
            return;
        int t = args[0].i;
        if (t == -2 || t == 0) {
            if (current != 1)
                yielded = true;
            else
                advanceContexts(0);
        } else if (t < 0) {
            if (current == 1)
                inputWait = true;
            else
                waitMs = INT32_MAX;
        } else
            waitMs = t;
    }

    // Arguments are pushed right to left. Keep story flow (including calls
    // between archives) independent of renderer/audio availability.
    void call(u32 id, vector<Value> &args, bool result, bool script) {
        // A declared drawing routine executes from its MJO, including library
        // event handlers, animation workers and mask pages. A native command
        // with the same name has no priority over that declaration.
        if (script) {
            switch (id) {
            case 0xa4eb1e4c:
            case 0x7e8dee67:
            case 0x9db1da35:
            case 0x3c34bf9c:
            case 0x6cfad540:
            case 0x660b4b88:
            case 0x0b9edc20:
            case 0xdf76bd93:
            case 0xd7e98951:
            case 0xdde10ff9:
            case 0x9dffe07d:
            case 0xd6adebd8:
            case 0x72b7ce0f:
                if (auto owner = resolve(id)) {
                    if (!enter(*owner, id, result))
                        failed = true;
                    else
                        frames.back().args = std::move(args);
                    return;
                }
                break;
            }
        }
        if (!script && (id == 0xcf35f0e3 || id == 0x13059346)) {
            wait(args);
            if (result && !failed)
                frames.back().stack.emplace_back(0);
            return;
        }
        string key = args.empty() ? string() : lower(args.front().s);
        // Older compiled scripts sometimes retain the original source extension.
        auto dot = key.rfind('.');
        if (dot != string::npos) {
            auto stem = key.substr(0, dot);
            if (arc->hasImage(stem) || arc->find(stem + ".ogg") || arc->find(stem + ".wav"))
                key = std::move(stem);
        }
        Value ret;
        if (settings.run(id, args, ret, failed) ||
            lettering.run(id, args, sprites.pages, scene, failed) ||
            streams.run(id, args, *arc, ret, failed) || strings(id, args, ret, failed) ||
            dimensions.run(id, args, ret, failed) ||
            sprites.pages.run(id, args, *arc, scene, width, height, ret, failed) ||
            audio.run(id, args, *arc, scene, ret, waitMs, failed) ||
            sprites.run(id, args, key, *arc, scene, ret, waitMs, failed)) {
            if (result && !failed)
                frames.back().stack.emplace_back(std::move(ret));
            return;
        }
        switch (id) {
        case 0x10db0a43: { // load_library
            if (args.size() != 1 || args.front().s.empty()) {
                failed = true;
                return;
            }
            auto file = resourceName(args.front().s);
            if (!file.ends_with(".mjo"))
                file += ".mjo";
            if (libraries.insert(file).second) {
                if (libraries.size() > 512 || !enter(file, 0, result))
                    failed = true;
                return;
            }
            break;
        }
        case 0xcd00d280: // $call
        case 0x470c416e: // scenario wrapper
        case 0x718ef651: // $exec
            if (id == 0x718ef651) {
                transfer = resourceName(key);
                if (!transfer.ends_with(".mjo"))
                    transfer += ".mjo";
                frames.pop_back();
            }
            if (!enter(key, 0, result))
                failed = true;
            return;
        case 0x57f252db:
            select(args, 2);
            return; // source file and line precede the options
        case 0x0a7a489c:
        case 0x4b22cc66: // select_ex
            select(args, 0);
            return;
        case 0x7c149d2c: // is_cgmode
        case 0x6e6c641a: // is_testplay
            ret = 0;
            break;
        case 0x924ee3eb:
        case 0x54ef8174: { // rgb, rgba
            if (args.size() != (id == 0x924ee3eb ? 3 : 4)) {
                failed = true;
                return;
            }
            u32 rgb = 0;
            for (size_t j = 0; j < args.size(); ++j)
                rgb |= u32(args[j].i & 255) << (8 * j);
            ret = int(rgb);
            break;
        }
        case 0x7c3b36c5:
            saveEnabled = false;
            break;
        case 0x1bb47604:
            saveEnabled = true;
            break;
        case 0x44b5c4ed:
            saveMenu = false;
            break;
        case 0x4d849aa6:
            saveMenu = true;
            break;
        case 0xf2f9daa8:
        case 0xae497f1a: // thread_begin, thread_begin_child
            ret = spawn(args, id == 0xae497f1a);
            if (!ret.i)
                failed = true;
            break;
        case 0x4ef903f3: // thread_end
            if (args.size() > 1)
                failed = true;
            else
                cancel(args.empty() ? current : args.front().i);
            break;
        case 0x9fb53fbe:
            if (args.size() != 1)
                failed = true;
            else
                ret = int(exists(args.front().i));
            break;
        case 0x461ea516: { // thread_atend
            auto callback = args.size() == 1 ? u32(args[0].i) : 0;
            auto name = resolve(callback);
            if (!name || current == 1)
                failed = true;
            else {
                auto &task = contexts.at(current);
                task.cleanupScript = *name;
                task.cleanup = callback;
            }
            break;
        }
        case 0xee6b328d: { // timer_progress
            if (args.size() != 3) {
                failed = true;
                return;
            }
            int total = args[1].i, target = args[2].i;
            int64_t delta = abs(int64_t(int(clock - u32(args[0].i))));
            ret = total <= 0 || delta >= total ? target : int(delta * target / total);
            break;
        }
        case 0xff75cd29: { // timer_sync
            if (args.size() != 2 || args[1].i < 0 || args[1].i > 600000) {
                failed = true;
                return;
            }
            unsigned base = u32(args[0].i);
            int period = args[1].i;
            if (abs(int64_t(int(clock - base))) >= 10 * period)
                base = clock;
            ret = int(base + unsigned(period));
            waitMs = clamp(int(u32(ret.i) - clock), 0, 600000);
            break;
        }
        case 0xc6282f19:
        case 0x46b18379: { // rand, rand!
            bool real = id == 0x46b18379;
            if (args.size() != (real ? 0u : 1u)) {
                failed = true;
                return;
            }
            if (!real && !args[0].i)
                break;
            u32 draw;
            do {
                randomState = randomState * 214013u + 2531011u;
                draw = (randomState >> 16) & 32767u;
            } while (real && draw == 32767);
            if (real)
                ret = Value::real(draw ? 32767.f / draw : INFINITY);
            else
                ret = int(draw % abs(int64_t(args[0].i)));
            break;
        }
        case 0x078a756e:
        case 0x1295bbda:
        case 0xa93c9856: // event_hook, event_hook_after, event_release
            registerEvent(id, args);
            break;
        case 0x76ee6c90:
        case 0x29f1ac40: // do_event, do_event_single
            emitEvent(args, id == 0x29f1ac40, result);
            return;
        case 0xee2b6d92: // sin%, cos%, tan% use degrees
        case 0x12877048:
        case 0xbdaa8e96: {
            if (args.size() != 1 || !isfinite(args[0].asReal())) {
                failed = true;
                return;
            }
            double angle = args[0].asReal() * .017453292519943295;
            ret = Value::real(float(id == 0xee2b6d92   ? sin(angle)
                                    : id == 0x12877048 ? cos(angle)
                                                       : tan(angle)));
            break;
        }
        case 0x9ac11f47: // make_mosaic
            if (args.size() != 9 ||
                !sprites.pages.mosaic(scene, args[0].i, args[5].i,
                                      {args[1].i, args[2].i, args[3].i, args[4].i}, args[6].i,
                                      args[7].i, args[8].i, randomState))
                failed = true;
            break;
        case 0x3cad3884: { // make_alfa_table
            if (args.size() != 3 || !args[2].arrayId) {
                failed = true;
                return;
            }
            auto &pages = sprites.pages;
            auto src = pages.get(args[0].i), dst = pages.get(args[1].i);
            auto it = dimensions.arrays.find(*args[2].arrayId);
            if (!src || !dst || !src->indexed || !dst->indexed || src->w != dst->w ||
                src->h != dst->h || it == dimensions.arrays.end() || it->second.type != 0 ||
                it->second.size != 1 || it->second.bounds[0] < 256) {
                failed = true;
                return;
            }
            auto table = make_shared<array<u8, 256>>();
            for (auto &[index, value] : it->second.cells)
                if (index < 256)
                    (*table)[index] = u8(clamp(value.i, 0, 255));
            Box bounds{0, 0, src->w, src->h};
            Blit op{{src, bounds}, bounds};
            op.lookup = std::move(table);
            op.replace = true;
            if (!pages.write(scene, args[1].i, std::move(op)))
                failed = true;
            break;
        }
        case 0x6584f13e:
            ret = int(clock);
            break;
        case 0x0c93fcb4:
            if (args.size() != 1)
                failed = true;
            else
                effectSpeed = clamp(args[0].i, 0, 10000);
            break;
        case 0x111bd910:
            ret = effectSpeed;
            break;
        case 0x4ffab7c4:
            if (!args.empty())
                failed = true;
            ret = int(!saveMenu);
            break;
        case 0xd6c3bbac:
            if (!args.empty())
                failed = true;
            ret = int(movie.playing());
            break;
        case 0x008acbc0: // mk_wait
            if (!args.empty() || current != 1) {
                failed = true;
                return;
            }
            ret = settings.consume();
            if (!ret.i) {
                inputWait = keyWait = true;
                keyResult = result;
                return;
            }
            break;
        case 0x1204d7e8: // mk_unwait
            if (!args.empty() || current != 1) {
                failed = true;
                return;
            }
            releaseWait = (settings.held & 7) != 0;
            inputWait = releaseWait;
            settings.pressed = 0;
            break;
        case 0xf8004993: // save_point
            if (args.size() > 1 || frames.empty())
                failed = true;
            else {
                if (!args.empty())
                    checkpoint.text = args.front().s;
                if (saveEnabled && saveMenu) {
                    checkpoint.file = frames.back().file;
                    checkpoint.offset = frames.back().code.pos;
                    checkpoint.mark = mark;
                }
            }
            break;
        case 0x4c99b0ea:
            if (!args.empty())
                failed = true;
            ret = checkpoint.text;
            break;
        case 0x65075141: // get_save_info$
            if (args.size() != 1)
                failed = true;
            else if (auto it = saveInfo.find(args[0].i); it != saveInfo.end())
                ret = it->second;
            break;
        case 0x7a7b6ed4:
            // Only ordinary image formats are decoded. No external protection
            // provider is installed or invoked by this runtime.
            break;
        case 0xeb5cc468: {
            if (args.size() != 1 || args.front().s.size() > 1024) {
                failed = true;
                return;
            }
            string name = lower(args.front().s.substr(0, args.front().s.find('.')));
            if (!name.empty() && viewed.insert(std::move(name)).second && viewed.size() > 65536)
                failed = true;
            break;
        }
        case 0xdfd5599e: // invalidate_rect
            if ((args.size() != 1 && args.size() != 5) ||
                (args[0].i != Pages::front && args[0].i && !sprites.pages.get(args[0].i)))
                failed = true;
            break;
        case 0x4662e95d: // draw_wait
            if (args.size() > 1)
                failed = true;
            else if (!settings.invalidateDepth) {
                if (current == 1) {
                    presentWait = true;
                    waitMs = 1;
                } else
                    yielded = true;
            }
            break;
        case 0xb5a1e3c9: // console_cls
            if (!args.empty())
                failed = true;
            text.clear();
            break;
        case 0xa2743878:
        case 0x979d1f16: { // console_on / console_off
            if (args.size() > 2) {
                failed = true;
                return;
            }
            bool on = id == 0xa2743878;
            if (exchange(settings.console, on) != on) {
                vector<Value> event{string(on ? "CONSOLE_ON" : "CONSOLE_OFF"),
                                    args.empty() ? 0 : args[0].i, args.size() < 2 ? 0 : args[1].i};
                emitEvent(event, false, result);
                return;
            }
            break;
        }
        case 0x35395c9f: // console_mode
            if (args.size() != 1)
                failed = true;
            break;
        case 0x1558c5f5: // console_renewal
            if (args.size() != 1 || !console.load(*arc, args.front().s))
                failed = true;
            else
                scene.face.clear();
            break;
        case 0x3538fa19:
        case 0x0a4e49ab: // pause, pause_nodisp
            inputWait = true;
            break;
        case 0x6cfad540:
        case 0x660b4b88:
        case 0x0b9edc20: // trans_wait, back, top
            waitMs = scene.fadeMs;
            break;
        case 0xa78a883c: // $load_menu@LOADSAVE
            request = Menu::Load;
            break;
        case 0x9c5795d9: // $save_menu@LOADSAVE
            request = Menu::Save;
            break;
        case 0xc609adb6: // $config_menu@CONFIG
            request = Menu::Config;
            break;
        case 0xefa43bbd: // $askyesno@MSG_BOX
            if (!result || args.empty() || args.front().s.empty()) {
                failed = true;
                return;
            }
            request = Menu::Confirm;
            prompt = args.front().s;
            choices = {{"是", 1}, {"否", 0}};
            return;
        case 0x3704c919: // $exit
            request = Menu::Exit;
            frames.clear();
            return;
        case 0x1fbc7927: // $buttonmenu_file_set@BUTONMENU
        case 0xf2a3008d: // $buttonmenu_file_push_set@BUTONMENU
            if (args.size() != 1 || !arc->hasImage(key)) {
                failed = true;
                return;
            }
            (id == 0x1fbc7927 ? highlight : pushed) = key;
            ret = 1;
            break;
        case 0xffc5bc91: // register a hit rectangle in original client coordinates
            if (args.size() == 5 && regions.size() < 32 && args[3].i > 0 && args[4].i > 0 &&
                args[1].i >= -32768 && args[1].i <= 32768 && args[2].i >= -32768 &&
                args[2].i <= 32768 && args[3].i <= 32768 && args[4].i <= 32768) {
                float sx = 1280.f / width, sy = 720.f / height;
                regions.push_back({{},
                                   args[0].i,
                                   args[1].i * sx,
                                   args[2].i * sy,
                                   args[3].i * sx,
                                   args[4].i * sy});
            } else
                failed = true;
            break;
        case 0x8b171887:
            if (regions.empty()) {
                failed = true;
                return;
            }
            choices.swap(regions);
            return;
        case 0xe3605cfa: // $movie_volume
            if (args.size() != 1)
                failed = true;
            else
                movie.volume = clamp(args.front().i, 0, 1000);
            break;
        case 0xa79731a2: { // $movie_play(name, flags, left, top, width, height)
            auto file = arc->find(key);
            if ((args.size() != 6 && args.size() != 2 && args.size() != 1) ||
                !Archive::movieFormat(key) || !file || file->archiveVersion || file->offset ||
                movie.playing()) {
                failed = true;
                return;
            }
            if (args.size() == 6) {
                movie.x = args[2].i;
                movie.y = args[3].i;
                movie.w = args[4].i;
                movie.h = args[5].i;
            } else {
                movie.x = movie.y = 0;
                movie.w = width;
                movie.h = height;
            }
            if (movie.w <= 0 || movie.h <= 0 || movie.w > 16384 || movie.h > 16384 ||
                movie.x < -16384 || movie.x > 16384 || movie.y < -16384 || movie.y > 16384) {
                failed = true;
                return;
            }
            movie.name = key;
            ret = 1;
            break;
        }
        case 0xf63cb36c: // $movie_wait
            if (args.size() > 1 || !movie.playing()) {
                failed = true;
                return;
            }
            movie.waiting = true;
            break;
        case 0x221c2cc2: // $movie_stop
            movie.stop();
            break;
        case 0xd3c06820: // $pic_is_exist
            ret = int(!key.empty() && arc->hasImage(key));
            break;
        case 0x7e8dee67: // $trans@PIC, explicit duration
        case 0x9db1da35: // $trans_only@PIC
            if (args.size() == 1 && args[0].i >= 0)
                scene.fadeMs = clamp(args[0].i, 0, 60000);
            break;
        case 0x3c34bf9c: // $disp_top@PIC
            if (args.empty() || args.size() > 2 || (!key.empty() && !arc->hasImage(key))) {
                failed = true;
                return;
            }
            scene.overlay = key;
            if (args.size() == 2 && args[1].i > 0)
                scene.fadeMs = clamp(args[1].i, 0, 60000);
            break;
        case 0xa4eb1e4c:
            if (arc->hasImage(key)) {
                sprites.background(scene, key);
                scene.fadeMs = args.size() > 1 ? clamp(args[1].i, 0, 3000) : 0;
            }
            break;
        case 0xdf76bd93:
        case 0xd7e98951:
        case 0xdde10ff9: // disp_char
            if (args.empty()) {
                failed = true;
                return;
            }
            scene.actor = key;
            scene.actorX = scene.actorY = 0;
            if (id == 0xd7e98951 && args.size() == 4) {
                scene.actorX = clamp(args[1].i, -32768, 32768);
                scene.actorY = clamp(args[2].i, -32768, 32768);
                scene.fadeMs = clamp(args[3].i, 0, 60000);
            } else {
                if (args.size() > 1 && args[1].i >= -width && args[1].i <= width)
                    scene.actorX = args[1].i;
                if (args.size() > 2 && args[2].i > 10)
                    scene.fadeMs = clamp(args[2].i, 0, 60000);
            }
            break;
        case 0x9dffe07d:
        case 0xd6adebd8:
            scene.actor.clear();
            scene.actorX = scene.actorY = 0;
            break;
        case 0x72b7ce0f:
            if (args.size() != 2)
                failed = true;
            else {
                scene.actorX = clamp(args[0].i, -32768, 32768);
                scene.actorY = clamp(args[1].i, -32768, 32768);
            }
            break;
        case 0x780a8d47:
        case 0xb52db4bc:
        case 0x456aa4f7:
            scene.overlay = key;
            if (args.size() >= 2 && args[1].i > 0)
                scene.fadeMs = clamp(args[1].i, 0, 60000);
            break;
        case 0xb69673e4:
            scene.face = key;
            break;
        case 0x9468cb12:
            scene.actor.clear();
            scene.face.clear();
            scene.overlay.clear();
            break;
        case 0x109ca5db: // atoi
            ret = int(strtol(key.c_str(), nullptr, 10));
            break;
        case 0x6f769889: // itoa$
            ret = to_string(args.empty() ? 0 : args[0].i);
            break;
        case 0x959b0a16: // abs
            if (!args.empty())
                ret = args[0].i < 0 ? int(0u - u32(args[0].i)) : args[0].i;
            break;
        case 0x3d053317: // min
        case 0x6cfc884a: // max
            if (!args.empty()) {
                ret = args.front();
                for (auto &arg : args)
                    ret.i = id == 0x3d053317 ? min(ret.i, arg.i) : max(ret.i, arg.i);
            }
            break;
        case 0x3198fd01:
            text += args.empty() ? string() : args.front().s;
            break;
        default:
            if (script) {
                auto owner = resolve(id);
                if (!owner || !id || !enter(*owner, id, result))
                    failed = true;
                else
                    frames.back().args = std::move(args);
                return;
            }
            unsupported = id;
            failed = true;
            return;
        }
        if (result)
            frames.back().stack.emplace_back(ret);
    }

    static void calculate(Frame &f, u32 op) {
        Value rhs = f.pop(), lhs = f.pop();
        int a = lhs.i, b = rhs.i;
        if ((op & 7) == 1) {
            float x = lhs.asReal(), y = rhs.asReal();
            switch (op) {
            case 0x101:
                f.stack.push_back(Value::real(x * y));
                break;
            case 0x109:
                f.stack.push_back(Value::real(y != 0 ? x / y : 0));
                break;
            case 0x119:
                f.stack.push_back(Value::real(x + y));
                break;
            case 0x121:
                f.stack.push_back(Value::real(x - y));
                break;
            case 0x139:
                f.stack.emplace_back(x <= y);
                break;
            case 0x141:
                f.stack.emplace_back(x < y);
                break;
            case 0x149:
                f.stack.emplace_back(x >= y);
                break;
            case 0x151:
                f.stack.emplace_back(x > y);
                break;
            case 0x159:
                f.stack.emplace_back(x == y);
                break;
            case 0x161:
                f.stack.emplace_back(x != y);
                break;
            default:
                f.code.valid = false;
            }
            return;
        }
        if (op >= 0x13a && op <= 0x152 && (op & 7) == 2) {
            a = lhs.s.compare(rhs.s);
            b = 0;
            op -= 2;
        }
        switch (op) {
        case 0x100:
            f.stack.emplace_back(int(u32(a) * u32(b)));
            break;
        case 0x108:
            f.stack.emplace_back(b ? int(int64_t(a) / b) : 0);
            break;
        case 0x110:
            f.stack.emplace_back(b ? int(int64_t(a) % b) : 0);
            break;
        case 0x118:
            f.stack.emplace_back(int(u32(a) + u32(b)));
            break;
        case 0x11a:
            if (lhs.s.size() + rhs.s.size() > 65536)
                f.code.valid = false;
            else
                f.stack.emplace_back(lhs.s + rhs.s);
            break;
        case 0x120:
            f.stack.emplace_back(int(u32(a) - u32(b)));
            break;
        case 0x128:
            f.stack.emplace_back(a >> (b & 31));
            break;
        case 0x130:
            f.stack.emplace_back(int(u32(a) << (b & 31)));
            break;
        case 0x138:
            f.stack.emplace_back(a <= b);
            break;
        case 0x140:
            f.stack.emplace_back(a < b);
            break;
        case 0x148:
            f.stack.emplace_back(a >= b);
            break;
        case 0x150:
            f.stack.emplace_back(a > b);
            break;
        case 0x158:
            f.stack.emplace_back(a == b);
            break;
        case 0x15a:
            f.stack.emplace_back(lower(lhs.s) == lower(rhs.s));
            break;
        case 0x160:
            f.stack.emplace_back(a != b);
            break;
        case 0x162:
            f.stack.emplace_back(lower(lhs.s) != lower(rhs.s));
            break;
        case 0x168:
            f.stack.emplace_back(a ^ b);
            break;
        case 0x170:
            f.stack.emplace_back(a && b);
            break;
        case 0x178:
            f.stack.emplace_back(a || b);
            break;
        case 0x180:
            f.stack.emplace_back(a & b);
            break;
        case 0x188:
            f.stack.emplace_back(a | b);
            break;
        default:
            f.code.valid = false;
        }
    }

    bool tick() {
        auto &f = frames.back();
        auto &s = f.code;
        if (!s.valid || s.pos >= s.data.size() || f.stack.size() > 256 || text.size() > 65536 ||
            f.locals.size() > 1024 ||
            globals.size() + persistent.size() + threadVars.size() > 8192 ||
            f.elements.size() > 4096 || elements.size() + threadCells.size() > 32768 ||
            --budget < 0) {
            failed = true;
            return false;
        }
        u32 op = s.word();
        if (op >= 0x100 && op <= 0x188) {
            calculate(f, op);
            return false;
        }
        if (op == 0x802 || op == 0x837 || (op >= 0x1b0 && op <= 0x320)) {
            u32 flags = s.word(), id = s.dword();
            int offset = int16_t(s.word());
            auto scope = (flags >> 5) & 7;
            bool local = scope == 3;
            if (scope > 3) {
                s.valid = false;
                return false;
            }
            bool arrayOp = op == 0x837 || (op >= 0x270 && op <= 0x320);
            Value *target;
            if (op == 0x802 && local && offset == -1 && id == 0xa704bdbd) { // __SYS__NumParams@
                f.stack.emplace_back(int(f.args.size()));
                return false;
            }
            if (local && offset <= -2 && size_t(-offset - 2) < f.args.size()) {
                target = &f.args[-offset - 2];
            } else {
                target = local ? &f.locals[u32(offset)]
                               : &(scope == 0   ? persistent
                                   : scope == 2 ? threadVars
                                                : globals)[id];
            }
            if (arrayOp) {
                u32 dims = (flags >> 11) & 3;
                if (!dims || f.stack.size() < dims + (op != 0x837)) {
                    s.valid = false;
                    return false;
                }
                array<u32, 5> key{local ? u32(offset) : id, dims | (scope << 4)};
                for (unsigned i = 0; i < dims; ++i)
                    key[1 + dims - i] = u32(f.pop().i);
                if (target->arrayId) {
                    target = dimensions.element(*target->arrayId, {key.data() + 2, dims});
                    if (!target) {
                        failed = true;
                        return false;
                    }
                } else
                    target = &(local ? f.elements : scope == 2 ? threadCells : elements)[key];
            }
            auto &v = *target;
            if (op == 0x802 || op == 0x837) {
                int mode = flags & 7;
                if (mode == 1 || mode == 2)
                    v.i = int(u32(v.i) + (mode == 1 ? 1u : -1u));
                auto val = v;
                if (mode == 3 || mode == 4)
                    v.i = int(u32(v.i) + (mode == 3 ? 1u : -1u));
                if ((flags & 24) == 16)
                    val.i = !val.i;
                if ((flags & 24) == 8)
                    val.i = int(0u - u32(val.i));
                if ((flags & 24) == 24)
                    val.i = ~val.i;
                f.stack.push_back(std::move(val));
            } else {
                auto rhs = f.pop();
                if (arrayOp && rhs.arrayId) {
                    failed = true;
                    return false;
                }
                u32 base = arrayOp ? 0x270 : 0x1b0;
                bool pop = op >= base + 0x60;
                u32 kind = op - base - (pop ? 0x60 : 0);
                if (kind >= 88) {
                    s.valid = false;
                    return false;
                }
                if (kind >= 8) {
                    static constexpr u32 assignments[] = {0,     0x100, 0x108, 0x110, 0x118, 0x120,
                                                          0x130, 0x128, 0x180, 0x168, 0x188};
                    f.stack.push_back(v);
                    f.stack.push_back(std::move(rhs));
                    calculate(f, assignments[kind / 8] + (kind % 8));
                    rhs = f.pop();
                }
                v = std::move(rhs);
                if (!pop)
                    f.stack.push_back(v);
            }
            return false;
        }
        switch (op) {
        case 0x191:
        case 0x1a8:
        case 0x1a9:
            break;
        case 0x1a1:
            f.stack.push_back(Value::real(-f.pop().asReal()));
            break;
        case 0x83e: {
            float x = f.pop().asReal();
            f.stack.emplace_back(isfinite(x) && x >= -2147483648.f && x < 2147483648.f ? int(x)
                                                                                       : 0);
            break;
        }
        case 0x83f:
            f.stack.push_back(Value::real(float(f.pop().i)));
            break;
        case 0x190:
            f.stack.emplace_back(!f.pop().i);
            break;
        case 0x198:
            f.stack.emplace_back(~f.pop().i);
            break;
        case 0x1a0:
            f.stack.emplace_back(int(0u - u32(f.pop().i)));
            break;
        case 0x800:
        case 0x803:
            f.stack.emplace_back(int(s.dword()));
            break;
        case 0x801:
            f.stack.emplace_back(s.str());
            break;
        case 0x80f:
        case 0x810:
        case 0x834:
        case 0x835: {
            u32 id = s.dword();
            if (op <= 0x810)
                s.skip(4);
            u32 argc = s.word();
            if (!s.valid || argc > f.stack.size()) {
                failed = true;
                break;
            }
            vector<Value> args;
            args.reserve(argc);
            for (u32 i = 0; i < argc; ++i)
                args.push_back(f.pop());
            call(id, args, op == 0x80f || op == 0x834, op <= 0x810);
            return !choices.empty() || waiting();
        }
        case 0x829:
        case 0x836:
            s.skip(s.word());
            break;
        case 0x82b:
            leave();
            break;
        case 0x82c:
        case 0x82d:
        case 0x82e:
        case 0x830:
        case 0x831:
        case 0x832:
        case 0x833:
        case 0x838:
        case 0x839: {
            int32_t delta = int32_t(s.dword());
            int a = op == 0x82c ? 0 : f.pop().i;
            if (op == 0x830)
                f.selector = a;
            if (op == 0x82c || op == 0x830 || (op == 0x82d && a) || (op == 0x82e && !a) ||
                (op == 0x831 && f.selector != a) || (op == 0x832 && f.selector >= a) ||
                (op == 0x833 && f.selector <= a) || (op == 0x838 && f.selector < a) ||
                (op == 0x839 && f.selector > a))
                s.jump(delta);
            break;
        }
        case 0x82f:
            f.pop();
            break;
        case 0x83a:
            s.skip(2);
            break;
        case 0x83b:
        case 0x83c:
        case 0x83d:
        case 0x843:
        case 0x845:
        case 0x847: {
            int delta = int(s.dword());
            int64_t target = int64_t(s.pos) + delta;
            if (!s.valid || target < 0 || target >= int64_t(s.data.size())) {
                failed = true;
                break;
            }
            if (op == 0x847)
                f.cleanup = size_t(target);
            else if (op == 0x845)
                f.branch = size_t(target);
            else {
                Frame::Handler handler{size_t(target), f.stack.size()};
                if (op == 0x843)
                    f.clicks.fill(handler);
                else
                    f.clicks[op - 0x83b] = handler;
            }
            break;
        }
        case 0x844:
            f.clicks = {};
            break;
        case 0x846:
            for (auto it = frames.rbegin(); it != frames.rend(); ++it)
                if (it->branch != Frame::unset && it->branch >= it->code.pos) {
                    it->code.pos = exchange(it->branch, Frame::unset);
                    break;
                }
            break;
        case 0x841:
            break;
        case 0x840:
            text += s.str();
            break;
        case 0x842: {
            auto cmd = lower(s.str());
            if (!s.valid)
                break;
            if (cmd == "n" && !text.empty())
                text += '\n';
            if ((cmd == "p" || cmd == "w") && !text.empty()) {
                settings.console = true;
                return true;
            }
            break;
        }
        case 0x850: {
            u32 n = s.word(), idx = u32(f.pop().i);
            if (idx < n) {
                s.skip(4 * idx);
                s.jump(int32_t(s.dword()));
            } else
                s.skip(4 * n);
            break;
        }
        default:
            failed = true;
        }
        return false;
    }

    bool step(int answer = -1) {
        if (failed || ended)
            return false;
        budget = perSlice;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() ||
                mark.count >= mark.answers.size() || frames.empty())
                return false;
            mark.answers[mark.count++] = u8(answer);
            frames.back().stack.emplace_back(choices[answer].result);
            choices.clear();
        }
        if (keyWait && !sendKey(1))
            return false;
        if (releaseWait && (settings.held & 7))
            return false;
        releaseWait = false;
        const bool continuing = waiting();
        if (!continuing) {
            request = Menu::None;
            prompt.clear();
            transfer.clear();
            highlight.clear();
            pushed.clear();
            text.clear();
            scene.voice.clear();
        }
        if (!presentWait)
            animate(waitMs - waitElapsed);
        presentWait = false;
        waitMs = waitElapsed = 0;
        if (movie.waiting) movie.stop();
        inputWait = false;
        restored = false;
        audio.begin(continuing);
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = 0;
        for (unsigned i = 0; i < 250000 && !failed && !ended; ++i) {
            if (frames.empty()) {
                if (!text.empty()) {
                    ++mark.page;
                    return true;
                }
                ended = true;
                return false;
            }
            if (exchange(frames.back().unwind, false)) {
                leave();
                continue;
            }
            if (tick()) {
                advanceContexts(0);
                if (listener(0) != SIZE_MAX || listener(1) != SIZE_MAX || listener(2) != SIZE_MAX)
                    ++opportunity;
                // Waits don't add a page or an answer to an existing save.
                if (!waiting())
                    ++mark.page;
                return !failed;
            }
        }
        failed = true;
        return false;
    }

    static bool same(const Bookmark &a, const Bookmark &b) {
        return a.page == b.page && a.count == b.count && a.count <= a.answers.size() &&
               equal(a.answers.begin(), a.answers.begin() + a.count, b.answers.begin());
    }
    void remember() const {
        if (!arc || failed || ended || !mark.page || waiting() || current != 1 || !saveEnabled)
            return;
        auto &list = arc->bookmarks;
        erase_if(list, [&](auto &old) { return old->origin == origin && same(old->mark, mark); });
        if (list.size() >= 5)
            list.erase(list.begin());
        list.emplace_back(make_shared<const Player>(*this));
    }
    // Replay only bytecode and branch decisions. No texture loads or sound
    // decoding until we have reconstructed the requested page successfully.
    bool restore(const Archive &files, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.page > 100000 || saved.count > saved.answers.size())
            return false;
        string name = resourceName(entry);
        if (!name.ends_with(".mjo"))
            name += ".mjo";
        for (auto &item : files.bookmarks)
            if (item->arc == &files && item->origin == name && same(item->mark, saved)) {
                *this = *item;
                restored = true;
                return true;
            }
        if (!start(files, entry))
            return false;
        unsigned cues = 0;
        int64_t spent = 0;
        while (mark.page < saved.page) {
            spent += perSlice - budget;
            if (++cues > 3000000 || spent > 2000000000)
                return false;
            if (!replayClick(saved))
                return false;
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        restored =
            mark.count == saved.count &&
            equal(mark.answers.begin(), mark.answers.begin() + mark.count, saved.answers.begin());
        return restored;
    }
};
} // namespace ocha::majiro
