#pragma once
#include "runtime/reader.hpp"
#include "s25.hpp"
#include <charconv>
namespace shiinario {
using namespace ocha::playback;

// Scenario TXT command arguments and drawing order follow OpenShiina engine-notes §3, §8.
inline string trim(string s) {
    auto a = s.find_first_not_of(" \t\r");
    return a == string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}
inline bool number(const string &s, int &v, int lo = 0, int hi = 65535) {
    auto end = s.data() + s.size();
    auto result = from_chars(s.data(), end, v);
    return result.ec == errc{} && result.ptr == end && v >= lo && v <= hi;
}
struct Instruction {
    enum Op { Message, Set, Jump, Background, Character, Draw, Move, Voice, Music } op;
    string value;
    int a = 0, b = 0, c = 0, d = 0, period = 0;
};
struct Book : Resources {
    vector<Instruction> code;
    map<int, int> labels;
    map<string, Frame> frames;
    set<string> audio;
    u64 checked = 0;
    int width = 1280, height = 720;
    bool sized = false;
    string error;
    Book() {
        decodeImage = [](const Resources &store, const string &name, Image &out) {
            return Frame{}.decode(store.read(name), 0, out);
        };
    }
    bool image(string &name, bool bg) {
        name = resourceName(name);
        if (name.empty())
            return !bg;
        if (!name.ends_with(".s25"))
            name += ".s25";
        auto f = files.find(name);
        if (f == files.end())
            return false;
        if (!frames.contains(name)) {
            Image img;
            checked += f->second.size;
            if (checked > 384u << 20 || !frames[name].decode(f->second.read(), 0, img))
                return false;
            checked += img.rgba.size() * 4;
        }
        auto &frame = frames.at(name);
        if (bg) {
            if (frame.x || frame.y || (sized && (int(frame.w) != width || int(frame.h) != height)))
                return false;
            width = int(frame.w);
            height = int(frame.h);
            sized = true;
        }
        return true;
    }
    bool soundFile(string &name) {
        name = resourceName(name);
        if (!name.ends_with(".wav"))
            name += ".wav";
        auto f = files.find(name);
        if (f == files.end())
            return false;
        name.resize(name.size() - 4);
        if (!audio.insert(name).second)
            return true;
        checked += f->second.size;
        Vorbis lib;
        Track t(lib);
        return checked <= 384u << 20 && t.open(*this, name, false) && t.channels &&
               !(t.wavSize % (2 * t.channels)) && t.refill();
    }
    bool command(const string &s) {
        vector<string> v;
        for (size_t i = 1;;) {
            auto p = s.find(',', i);
            if (v.size() >= 12)
                return false;
            v.push_back(trim(s.substr(i, p - i)));
            if (p == string::npos)
                break;
            i = p + 1;
        }
        const string &op = v[0];
        using I = Instruction;
        int a, b, c, d;
        if (op == "LABEL" && v.size() == 2 && number(v[1], a))
            return labels.emplace(a, int(code.size())).second;
        if (op == "CJUMP" && v.size() == 3 && v[1].starts_with("_D")) {
            auto p = v[1].find("==", 2);
            if (p == string::npos || !number(v[1].substr(2, p - 2), a) ||
                !number(v[1].substr(p + 2), b, -65535) || !number(v[2], c))
                return false;
            code.push_back({I::Jump, {}, a, b, c});
        } else if (op == "EX" && v.size() == 5 && v[1] == "10" && v[2] == "2" && number(v[3], a) &&
                   number(v[4], b, -65535)) {
            code.push_back({I::Set, {}, a, b});
        } else if (op == "L_BG" && v.size() == 6 && number(v[2], a, 0, 1) && v[3] == "0" &&
                   v[4] == "0" && v[5] == "100" && image(v[1], true)) {
            code.push_back({I::Background, v[1], a});
        } else if (op == "L_CHR" && v.size() == 6 && number(v[1], a, 1, 9) &&
                   number(v[3], b, -8192, 8192) && number(v[4], c, -8192, 8192) && v[5] == "0" &&
                   image(v[2], false)) {
            code.push_back({I::Character, v[2], a, b, c});
        } else if (op == "A_CHR" && v.size() == 7 && number(v[1], a, 1, 6) &&
                   number(v[2], b, 1, 9) && number(v[3], c, 1, 8) && number(v[4], d, 0, 1024) &&
                   v[6] == "0") {
            int period;
            if (!number(v[5], period, 30, 7500) || period * c > 60000)
                return false;
            code.push_back({I::Move, {}, a, b, c, d, period});
        } else if (op == "DRAW" && v.size() == 1) {
            code.push_back({I::Draw, {}, -1});
        } else if (op == "DRAW_EX" && v.size() == 5 && number(v[1], a, 0, 1) && v[2].empty() &&
                   number(v[3], b, 0, 10000) && v[4] == "0") {
            code.push_back({I::Draw, {}, a ? 0 : b});
        } else if (op == "VOICE" && v.size() == 5 && v[2] == "0" && v[3] == "0" && v[4] == "0" &&
                   soundFile(v[1])) {
            code.push_back({I::Voice, v[1]});
        } else if (op == "MUSIC" && v.size() == 4 && v[3] == "0" &&
                   ((v[1].empty() && v[2] == "0") || (v[2] == "1" && soundFile(v[1])))) {
            code.push_back({I::Music, v[1]});
        } else
            return false;
        return true;
    }
    bool parse(const Bytes &b) {
        if (b.empty())
            return false;
        string_view data(reinterpret_cast<const char *>(b.data()), b.size());
        auto src = data.starts_with("\xef\xbb\xbf") ? string(data.substr(3)) : utf8(data);
        if (src.find('\0') != string::npos || src.find("\xef\xbf\xbd") != string::npos)
            return false;
        string who;
        unsigned line = 0;
        for (size_t p = 0; p < src.size();) {
            auto e = src.find('\n', p);
            if (e == string::npos)
                e = src.size();
            if (e - p > 8192 || ++line > 50000)
                return false;
            string s = trim(src.substr(p, e - p));
            p = e + 1;
            if (s.empty() || s.starts_with(';'))
                continue;
            if (s.starts_with('$')) {
                if (!command(s)) {
                    error = "ShiinaRio 指令或资源不支持，第 " + to_string(line) + " 行";
                    return false;
                }
            } else if (s.starts_with("【")) {
                if (!who.empty() || !s.ends_with("】") || s.size() <= 6)
                    return false;
                who = s.substr(3, s.size() - 6);
            } else {
                code.push_back({Instruction::Message, who.empty() ? s : who + "\n" + s});
                who.clear();
            }
        }
        if (!who.empty())
            return false;
        for (size_t i = 0; i < code.size(); ++i) {
            auto &cmd = code[i];
            if (cmd.op != Instruction::Jump)
                continue;
            auto target = labels.find(cmd.c);
            if (target == labels.end() || target->second <= int(i) ||
                target->second >= int(code.size()))
                return false;
            cmd.c = target->second;
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
struct Machine {
    const Book *book = nullptr;
    int width = 1280, height = 720;
    Scene scene;
    string text;
    vector<Choice> choices;
    Bookmark mark;
    bool ended = false;
    size_t pc = 0;
    map<int, int> vars;
    bool move(const Instruction &i) {
        if (!scene.sprites.contains(i.b) || scene.tracks.contains(i.b))
            return false;
        auto base = scene.sprites.at(i.b);
        constexpr float pi = 3.141592653589793f;
        for (int n = 1; n <= 16 * i.c; ++n) {
            float t = float(n % 16) / 16;
            auto frame = base;
            float amp = float(i.d);
            if (i.a <= 2)
                frame.y += (i.a == 1 ? -1 : 1) * amp * sinf(pi * t);
            else if (i.a <= 4) {
                float delta = amp * (abs(abs(2 * t - .5f) - 1) - .5f);
                (i.a == 3 ? frame.y : frame.x) += delta;
            } else if (i.a == 5)
                frame.y -= amp * .5f * sinf(2 * pi * t);
            else
                frame.x += amp * .5f * sinf(2 * pi * t);
            if (!scene.animate(i.b, frame, n * i.period / 16 - (n - 1) * i.period / 16, true))
                return false;
        }
        return true;
    }
    bool step(int choice = -1) {
        if (ended || choice != -1 || !book)
            return false;
        scene.fadeMs = scene.motionMs = 0;
        scene.tracks.clear();
        scene.voice.clear();
        bool pending = false, changed = false;
        using I = Instruction;
        while (pc < book->code.size()) {
            const auto &i = book->code[pc++];
            switch (i.op) {
            case I::Set:
                vars[i.a] = i.b;
                break;
            case I::Jump:
                if (!vars.contains(i.a))
                    return false;
                if (vars.at(i.a) == i.b)
                    pc = size_t(i.c);
                break;
            case I::Background:
                if (!i.a)
                    scene.setBackground(i.value);
                else
                    scene.background = i.value;
                pending = true;
                break;
            case I::Character: {
                scene.remove(i.a);
                if (!i.value.empty()) {
                    auto &sp = scene.sprites[i.a];
                    const auto &frame = book->frames.at(i.value);
                    sp.file = i.value;
                    sp.x = float(i.b + frame.x);
                    sp.y = float(i.c + frame.y);
                }
                pending = changed = true;
                break;
            }
            case I::Move:
                if (!move(i))
                    return false;
                pending = true;
                break;
            case I::Draw:
                scene.fadeMs = i.a >= 0 ? i.a : changed ? 500 : 0;
                pending = changed = false;
                break;
            case I::Voice:
                scene.voice = i.value;
                break;
            case I::Music:
                scene.music = i.value;
                break;
            case I::Message:
                if (pending)
                    return false;
                text = i.value;
                ++mark.page;
                return true;
            }
        }
        ended = !pending;
        return false;
    }
    bool restore(const Book &src, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > src.code.size() || saved.count)
            return false;
        book = &src;
        width = src.width;
        height = src.height;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Book> {
    Runtime() : Reader("shiinario") {}
    static int index(ocha_session);
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".txt"))
            return index(env);
        path = ocha_data_dir(env);
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        string base = dir;
        if (lower(dir).ends_with("/p/") || lower(dir) == "p/")
            base.resize(dir.size() - 2);
        for (auto suffix : {".s25", ".wav", ".txt"}) {
            auto list = ocha_list_files(env, suffix);
            char file[1025];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                string item = file;
                if (item == entry || !item.starts_with(base) || !ocha_valid_path(file))
                    continue;
                auto full = path + "/" + item;
                auto n = fileSize(full);
                if (string_view(suffix) == ".txt") {
                    if (!item.starts_with(dir))
                        continue;
                    auto head = Entry{full, 0, u32(min<u64>(n, 16384))}.read();
                    string sample(head.begin(), head.end());
                    for (auto token : {"$L_BG,", "$L_CHR,", "$EX,10,2,", "$CJUMP,_D", "$DRAW_EX,"})
                        if (sample.find(token) != string::npos)
                            return ocha_index_only(env, "多个 ShiinaRio 场景需要主控脚本");
                    continue;
                }
                auto key = resourceName(item.substr(base.size()));
                if (arc.files.contains(key))
                    return ocha_index_only(env, "ShiinaRio 资源路径重复");
                if (n && n <= 32u << 20)
                    arc.put(key, Entry{full, 0, u32(n)});
            }
        }
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (!n || n > 4u << 20 || !arc.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, arc.error.empty() ? "ShiinaRio 文本、指令或标签无效"
                                                          : arc.error.c_str());
        Machine test;
        if (!test.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "ShiinaRio 初始场景无效");
        while (test.step()) {
        }
        if (!test.ended)
            return ocha_index_only(env, "ShiinaRio 绘制或控制流未完成");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "ShiinaRio TXT / S25");
        return OCHA_READY;
    }
};
} // namespace shiinario
