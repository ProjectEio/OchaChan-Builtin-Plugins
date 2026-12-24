#pragma once
#include "smk.hpp"
#include "episode.hpp"
#include "banks.hpp"
#include "pictures.hpp"
#include "scenario.hpp"
#include "runtime/reader.hpp"
#include "runtime/bitmap.hpp"
namespace xuse {
struct Library : Script {
    Banks audio;
    Pictures pictures;
    map<string, Unit> modules;
    map<u32, Episode> episodes;
    bool addEpisode(const string &stem, const Bytes &raw, bool cd) {
        unsigned number = 0;
        auto end = stem.data() + stem.size();
        auto result = from_chars(stem.data(), end, number);
        if (stem.empty() || result.ec != errc{} || result.ptr != end || number > 65535 ||
            episodes.contains(number) || episodes.size() >= 4096 ||
            (bytes += raw.size()) > (96u << 20))
            return fail("CD 场景编号或大小无效");
        auto &e = episodes[number];
        if (!e.parse(raw, number, cd))
            return fail(e.issue);
        if ((rows += e.code.size()) > 1500000)
            return fail("CD 总指令数超限");
        auto sum = ocha::runtime::fnv1a(raw.data(), u32(raw.size()));
        fingerprint = (fingerprint * 16777619u) ^ sum;
        return true;
    }
    bool sequence() {
        if (!episodes.contains(0) || episodes.at(0).code.empty())
            return fail("CD 缺少起始场景");
        for (auto &[k, e] : episodes)
            for (auto &cmd : e.code) {
                if (cmd.op == 0x3c || (cmd.op >= 0x3d && cmd.op <= 0x42)) {
                    if (!episodes.contains(cmd.mode) || episodes.at(cmd.mode).code.empty())
                        return fail("CD 跨场景目标缺失 " + to_string(cmd.mode));
                }
                if (e.extended && cmd.op == 0x55 && !episodes.contains(cmd.value))
                    return fail("CD 调用目标缺失 " + to_string(cmd.value));
            }
        return true;
    }
    string boot, problem;
    u32 start = 0;
    size_t rows = 0, bytes = 0;
    bool fail(string s) {
        if (problem.empty())
            problem = std::move(s);
        return false;
    }
    static string stem(string s) {
        s = resourceName(std::move(s));
        if (s.ends_with(".cd3") || s.ends_with(".smk"))
            s.resize(s.size() - 4);
        return s;
    }
    bool add(string name, const Bytes &raw) {
        name = stem(std::move(name));
        if (name.empty() || modules.contains(name) || modules.size() >= 4096 ||
            (bytes += raw.size()) > 96u << 20)
            return fail("CD3 模块名或长度无效");
        auto &u = modules[name];
        if (!u.parse(raw))
            return fail(name + " " + u.error);
        if ((rows += u.rows.size()) > 1500000)
            return fail("CD3 指令数量超限");
        u32 sum = ocha::runtime::fnv1a(raw.data(), u32(raw.size()));
        fingerprint = modules.size() == 1 ? sum : fingerprint * 16777619u ^ sum;
        return true;
    }
    bool link() {
        for (auto &[key, u] : modules) {
            if (!u.locations[0].contains("start"))
                continue;
            if (!boot.empty())
                return fail("CD3 入口不唯一");
            boot = key;
            start = u.locations[0].at("start");
        }
        if (!boot.empty())
            return true;
        if (modules.size() == 1 && !modules.begin()->second.rows.empty() &&
            modules.begin()->second.tables[0].empty()) {
            boot = modules.begin()->first;
            return true;
        }
        return fail("CD3 没有启动入口");
    }
    static bool image(const Resources &arc, const string &key, Image &img) {
        auto &library = static_cast<const Library &>(arc);
        if (library.pictures.color.contains(key))
            return library.pictures.image(key, img);
        auto bytes = arc.read(key);
        if (key.ends_with(".bmp"))
            return loadBitmap(bytes, img);
        ocha::runtime::Bitmap b;
        size_t budget = 8u << 20;
        if (!key.ends_with(".png") || !b.decode(bytes, budget))
            return false;
        img.w = b.w;
        img.h = b.h;
        img.rgba = std::move(b.pixels);
        for (auto &pixel : img.rgba)
            if (pixel >> 24 != 255)
                pixel = premultiplied(pixel, u8(pixel >> 24));
        return true;
    }
};
struct Cursor {
    const Unit *unit = nullptr;
    u32 pc = 0;
    vector<int> locals;
};
struct Machine {
    const Library *game = nullptr;
    Cursor frame;
    vector<Cursor> calls;
    map<u32, int> globals;
    size_t steps = 0;
    u32 at = 0;
    const Unit *source = nullptr;
    string issue, caption, checkpoint;
    int left = 0, top = 0;
    bool window = true;
    bool ended = false;
    bool error(string why) {
        if (issue.empty()) {
            if (!source) {
                issue = std::move(why);
                return false;
            }
            string name = "CD3";
            if (game)
                for (auto &[file, unit] : game->modules)
                    if (&unit == source) {
                        name = file;
                        break;
                    }
            issue = name + "+" + to_string(at * 8) + " " + why;
        }
        return false;
    }
    bool begin(const Library &p, const Unit &u, u32 pc, vector<int> args = {}) {
        game = &p;
        if (pc >= u.next.size() || u.next[pc] == UINT32_MAX)
            return false;
        frame = {&u, pc, std::move(args)};
        return true;
    }
    const Unit::Op &arg(u32 i) const { return source->rows.at(at + 1 + i); }
    bool stringArg(u32 i, string &out) const {
        if (i >= source->next.at(at) - at - 1 || arg(i).kind != 5)
            return false;
        out = source->strings.at(at + 1 + i);
        return true;
    }
    int *slot(const Unit::Op &r) {
        if (r.kind == 6 && r.value == UINT32_MAX)
            return &globals[r.arg];
        if (r.kind == 7 && r.arg == 65535 && r.value >= 2 && r.value - 2 < frame.locals.size())
            return &frame.locals[r.value - 2];
        return nullptr;
    }
    bool number(u32 i, int &n) {
        if (i >= source->next.at(at) - at - 1)
            return false;
        auto &r = arg(i);
        if ((r.kind == 4 || r.kind == 9) && r.arg == 65535) {
            n = r.integer();
            return true;
        }
        auto p = slot(r);
        if (!p)
            return false;
        n = *p;
        return true;
    }
    template <typename... T> bool numbers(T &...v) {
        if (source->next[at] - at - 1 != sizeof...(T))
            return false;
        u32 i = 0;
        return (number(i++, v) && ...);
    }
    bool target(u32 i, bool subroutine, bool call, vector<int> args = {}) {
        string label, module;
        if (!stringArg(i, label) || label.empty())
            return false;
        if (arg(i + 1).kind != 2 && !stringArg(i + 1, module))
            return false;
        auto dest = source;
        if (!module.empty()) {
            auto key = Library::stem(module);
            auto it = game->modules.find(key);
            if (it == game->modules.end())
                return error("CD3 未载入目标模块");
            dest = &it->second;
        }
        auto &symbols = dest->locations[subroutine ? 1 : 0];
        auto found = symbols.find(lower(label));
        if (found == symbols.end())
            return error("CD3 未定义跳转标签");
        if (call) {
            if (calls.size() >= 128)
                return false;
            calls.push_back(std::move(frame));
            frame.locals = std::move(args);
        }
        frame.unit = dest;
        frame.pc = found->second;
        return true;
    }
    bool returned() {
        if (calls.empty()) {
            ended = true;
            return true;
        }
        frame = std::move(calls.back());
        calls.pop_back();
        return true;
    }
    bool command(const Unit::Op &r) {
        int a = 0, b = 0;
        switch (r.kind) {
        case 0xa:
            return returned();
        case 0xc: {
            if (r.arg < 3 || r.arg > 130)
                return false;
            string link;
            if (!stringArg(r.arg - 1, link))
                return false;
            auto &sites = source->locations[2];
            if (!sites.contains(lower(link)) || sites.at(lower(link)) != at)
                return false;
            vector<int> params;
            for (u32 i = 2; i < r.arg - 1; ++i) {
                if (!number(i, a))
                    return false;
                params.push_back(a);
            }
            return target(0, true, true, std::move(params));
        }
        case 0xd:
            return target(0, false, false);
        case 0xe:
            if (r.arg != 3 || !number(0, a))
                return false;
            return !a || target(1, false, false);
        case 0xf:
        case 0x10:
            if (r.arg != 4 || !number(0, a) || !number(1, b))
                return false;
            return ((a == b) != (r.kind == 0xf)) || target(2, false, false);
        case 0x17: {
            string link;
            if (r.arg != 3 || !stringArg(0, link))
                return false;
            auto &sites = source->locations[2];
            if (!sites.contains(lower(link)) || sites.at(lower(link)) != at)
                return false;
            return target(1, false, true);
        }
        case 0x21:
        case 0x22:
        case 0x23:
        case 0x24: {
            auto ptr = slot(arg(0));
            if (!ptr || !number(1, b))
                return false;
            u32 lhs = u32(*ptr), rhs = u32(b);
            if (r.kind == 0x22)
                rhs += lhs;
            if (r.kind == 0x23)
                rhs = lhs - rhs;
            if (r.kind == 0x24)
                rhs *= lhs;
            *ptr = int32_t(rhs);
            return true;
        }
        case 0x37:
            return r.arg == 1 && stringArg(0, caption);
        case 0x3e:
            window = false;
            return true;
        case 0x42:
            if (!numbers(a) || u32(a) > 1)
                return false;
            window = a != 0;
            return true;
        case 0x4e:
            return numbers(left, top) && u32(left) < 8192 && u32(top) < 8192;
        case 0x13a: {
            if (r.arg != 1 || !stringArg(0, checkpoint))
                return false;
            auto &labels = source->locations[0];
            return labels.contains(lower(checkpoint)) && labels.at(lower(checkpoint)) == at;
        }
        case 0x158: {
            string label;
            if (r.arg != 1 || !stringArg(0, label))
                return false;
            auto &exports = source->locations[0];
            return exports.contains(lower(label)) && exports.at(lower(label)) == at;
        }
        case 0xab:
        case 0xac:
            ended = true;
            return true;
        default:
            return false;
        }
    }
    const Unit::Op *next() {
        source = frame.unit;
        at = frame.pc;
        if (!source || ended)
            return nullptr;
        if (at == source->rows.size() && calls.empty()) {
            ended = true;
            return nullptr;
        }
        if (at >= source->rows.size() || source->next[at] == UINT32_MAX || ++steps > 5000000) {
            error("CD3 指令范围或步数超限");
            return nullptr;
        }
        frame.pc = source->next[at];
        return &source->rows[at];
    }
};
} // namespace xuse
