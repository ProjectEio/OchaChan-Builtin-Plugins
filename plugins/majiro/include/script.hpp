#pragma once
#include "archive.hpp"
#include "../../shared/runtime/scene_state.hpp"
#include <bit>
#include <cmath>

namespace ocha::majiro {

// MajiroObj format (MajiroTools, Format: Mjo script). X1 and V1 have the
// same instruction layout. X1 serializes words with the fixed CRC32 table.
struct Script {
    Bytes data;
    unordered_map<u32, u32> functions;
    size_t pos = 0;
    bool valid = true;
    bool load(const Archive &arc, const string &name, u32 function = 0) {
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
        if (function) {
            auto it = functions.find(function);
            if (it == functions.end())
                return false;
            pos = it->second;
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

struct Value {
    int i = 0;
    string s;
    Value() = default;
    Value(int v) : i(v) {}
    Value(string v) : s(std::move(v)) {}
    static Value real(float x) { return Value(bit_cast<int>(x)); }
    float asReal() const { return bit_cast<float>(i); }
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
    bool returns = false;
    Value pop() {
        if (stack.empty())
            return {};
        Value a = std::move(stack.back());
        stack.pop_back();
        return a;
    }
};

struct Player {
    const Archive *arc = nullptr;
    vector<Frame> frames;
    unordered_map<u32, Value> globals;
    Elements elements;
    string text;
    Scene scene;
    vector<Choice> choices, regions;
    Bookmark mark;
    bool ended = false, failed = false;
    int width = 1024, height = 576;
    int64_t budget = 4000000;

    bool enter(string name, u32 function = 0, bool returns = false) {
        name = resourceName(name);
        if (!name.ends_with(".mjo"))
            name += ".mjo";
        if (frames.size() >= 16)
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
        const auto &env = arc->environment;
        int w = runtime::parseInt(setting(env, "CLIENT_WIDTH").c_str());
        int h = runtime::parseInt(setting(env, "CLIENT_HEIGHT").c_str());
        if (w > 0 && w <= 8192 && h > 0 && h <= 8192) {
            width = w;
            height = h;
        }
        return enter(entry) && step();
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

    // Arguments are pushed right to left. Keep story flow (including calls
    // between archives) independent of renderer/audio availability.
    void call(u32 id, vector<Value> &args, bool result, bool script) {
        string key = args.empty() ? string() : lower(args.front().s);
        // Older compiled scripts sometimes retain the original source extension.
        auto dot = key.rfind('.');
        if (dot != string::npos) {
            auto stem = key.substr(0, dot);
            if (arc->hasImage(stem) || arc->find(stem + ".ogg") || arc->find(stem + ".wav"))
                key = std::move(stem);
        }
        Value ret;
        switch (id) {
        case 0xcd00d280: // $call
        case 0x470c416e: // scenario wrapper
        case 0x718ef651: // $exec
            if (id == 0x718ef651)
                frames.pop_back();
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
        case 0x819b32e5: // picture selector implemented in the script library
            if (!enter("yazlib", id, true))
                failed = true;
            return;
        case 0xffc5bc91: // register a hit rectangle in original client coordinates
            if (args.size() == 5 && regions.size() < 32) {
                float sx = 1280.f / width, sy = 720.f / height;
                regions.push_back({{},
                                   args[0].i,
                                   args[1].i * sx,
                                   args[2].i * sy,
                                   args[3].i * sx,
                                   args[4].i * sy});
            }
            break;
        case 0x8b171887:
            if (regions.empty()) {
                failed = true;
                return;
            }
            choices.swap(regions);
            return;
        case 0xc2c3c4f4:
            if (arc->hasImage(key))
                scene.overlay = key;
            ret = 1;
            break;
        case 0xa4eb1e4c:
        case 0x4f82dc0f:
        case 0x23f92b6b:
            if (arc->hasImage(key)) {
                scene.setBackground(key);
                scene.fadeMs = args.size() > 1 ? clamp(args[1].i, 0, 3000) : 0;
            }
            break;
        case 0xdf76bd93:
        case 0xd7e98951:
            if (key.size() > 1 && key.back() == '2' && !arc->hasImage(key) &&
                arc->hasImage(key.substr(0, key.size() - 1)))
                key.pop_back();
            scene.actor = key;
            break;
        case 0x780a8d47:
        case 0xb52db4bc:
        case 0x6a068951:
        case 0x456aa4f7:
            scene.overlay = key;
            break;
        case 0xb69673e4:
            scene.face = key;
            break;
        case 0x9468cb12:
            scene.actor.clear();
            scene.face.clear();
            scene.overlay.clear();
            break;
        case 0x32d0236c: // voice, voice_raw and common script wrappers
        case 0x90d5298a:
        case 0x6f5ce23c:
        case 0x49e22db6:
        case 0x812afdf0:
            scene.voice = key;
            break;
        case 0x05d6ed69:
            scene.voice.clear();
            break;
        case 0x4980f82c: // music, extmusic and replacement commands
        case 0x0dc634c4:
        case 0xabb7fcfb:
        case 0x844d2028:
        case 0xd334ba75:
            scene.music = key;
            break;
        case 0x0c070535:
        case 0x15eedeaa:
            scene.music.clear();
            break;
        case 0x884949e0: // sound4, user_sound and extsound families
        case 0x19fe0c4f:
        case 0x12a4575a:
        case 0xde0e57c4:
        case 0xd4cb5edd:
        case 0xb268f04f:
        case 0xde1e2ed0:
        case 0x4311cfa6:
        case 0x26dc6566:
        case 0xf62e3ca7:
        case 0x708b0256:
        case 0xed84e320:
            scene.effect = key;
            break;
        case 0x83a53ffa: // sound_stop .. sound4_stop
        case 0x546f69c3:
        case 0x838de99b:
        case 0xc9b362d0:
            scene.effect.clear();
            scene.stopEffect = true;
            break;
        case 0x45ad5f4d: // sound_is_exist
        case 0x649cfc79: // voice_is_exist
            ret = int(arc->find(key + ".ogg") || arc->find(key + ".wav"));
            break;
        case 0x109ca5db: // atoi
            ret = int(strtol(key.c_str(), nullptr, 10));
            break;
        case 0x6f769889: // itoa$
            ret = to_string(args.empty() ? 0 : args[0].i);
            break;
        case 0x5c823701: // strcmp
            if (args.size() >= 2)
                ret = args[0].s.compare(args[1].s);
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
            if (script && id && frames.back().code.functions.count(id)) {
                if (!enter(frames.back().file, id, result))
                    failed = true;
                else
                    frames.back().args = std::move(args);
                return;
            }
            break; // Effects and UI helpers outside the supported subset.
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
            f.locals.size() > 1024 || globals.size() > 4096 || f.elements.size() > 4096 ||
            elements.size() > 32768 || --budget < 0) {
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
            bool local = (flags & 0xe0) == 0x60;
            bool arrayOp = op == 0x837 || (op >= 0x270 && op <= 0x320);
            Value *target;
            if (arrayOp) {
                u32 dims = (flags >> 11) & 3;
                if (!dims || f.stack.size() < dims + (op != 0x837)) {
                    s.valid = false;
                    return false;
                }
                array<u32, 5> key{id, dims};
                for (unsigned i = 0; i < dims; ++i)
                    key[2 + i] = u32(f.pop().i);
                target = &(local ? f.elements : elements)[key];
            } else if (local && offset <= -2 && size_t(-offset - 2) < f.args.size()) {
                target = &f.args[-offset - 2];
            } else {
                target = &(local ? f.locals : globals)[id];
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
            for (u32 i = 0; i < argc; ++i)
                args.push_back(f.pop());
            call(id, args, op == 0x80f || op == 0x834, op <= 0x810);
            return !choices.empty();
        }
        case 0x829:
        case 0x836:
            s.skip(s.word());
            break;
        case 0x82b: {
            auto result = f.pop();
            bool push = f.returns;
            frames.pop_back();
            if (!frames.empty() && push)
                frames.back().stack.push_back(std::move(result));
            break;
        }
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
        case 0x847:
            s.skip(4);
            break;
        case 0x844:
        case 0x846:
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
            if ((cmd == "p" || cmd == "w") && !text.empty())
                return true;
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
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() ||
                mark.count >= mark.answers.size() || frames.empty())
                return false;
            mark.answers[mark.count++] = u8(answer);
            frames.back().stack.emplace_back(choices[answer].result);
            choices.clear();
        }
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = 0;
        for (unsigned i = 0; i < 50000 && !failed; ++i) {
            if (frames.empty()) {
                if (!text.empty()) {
                    ++mark.page;
                    return true;
                }
                ended = true;
                return false;
            }
            if (tick()) {
                ++mark.page;
                return !failed;
            }
        }
        failed = true;
        return false;
    }

    // Replay only bytecode and branch decisions. No texture loads or sound
    // decoding until we have reconstructed the requested page successfully.
    bool restore(const Archive &files, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.page > 100000 || saved.count > saved.answers.size() ||
            !start(files, entry))
            return false;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        return mark.count == saved.count;
    }
};
} // namespace ocha::majiro
