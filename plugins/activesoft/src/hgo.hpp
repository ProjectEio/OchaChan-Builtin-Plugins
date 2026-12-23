#pragma once
#include "archive_index.hpp"
#include "runtime/reader.hpp"
#include "images.hpp"

namespace activesoft {
using namespace ocha::playback;

// A98SYS HGO, as described by misc_game-chs/HGO_FILE.py, opdict.py and
// cov_int.py. Function and branch addresses are relative to the code area.
// Operand widths and byte order are different from those in the file header.
struct Cursor {
    const u8 *code;
    u32 pos, limit;
    bool opcode(unsigned k) {
        if (limit - pos < 2 || code[pos] != (k >> 8) || code[pos + 1] != (k & 255))
            return false;
        pos += 2;
        return true;
    }
    bool integer(int32_t &out) {
        if (limit - pos < 4)
            return false;
        int64_t n = 0;
        for (int i = 3; i >= 0; --i)
            n = n * 255 + code[pos + i];
        pos += 4;
        n -= 0xfe0200;
        out = int32_t(n % 2 ? -(n + 1) / 2 : n / 2);
        return true;
    }
    bool address(u32 &out) {
        int32_t n;
        if (!integer(n) || n < 0)
            return false;
        out = u32(n);
        return true;
    }
    bool constant(int32_t &n) {
        return opcode(0x0101) && opcode(0x0110) && integer(n) && opcode(0x0102);
    }
    bool stringArg(string &s, u32 maxSize) {
        auto begin = pos;
        while (pos < limit && code[pos] && pos - begin <= maxSize)
            ++pos;
        if (pos == begin || pos == limit || pos - begin > maxSize)
            return false;
        s = utf8({reinterpret_cast<const char *>(code + begin), pos - begin});
        ++pos;
        return !s.empty() && s.find("\xef\xbf\xbd") == string::npos;
    }
};

enum class Kind {
    Line,
    Voice,
    Background,
    Portrait,
    Music,
    StopMusic,
    Effect,
    Display,
    Menu,
    Jump,
    IfZero,
    Call,
    Return,
    Integer,
    Variable,
    Dispatch,
    Case,
    EndSwitch
};
struct Instruction {
    Kind kind{};
    u32 next = 0, target = 0, slot = 0;
    int32_t number = 0;
    string text;
    vector<Choice> links;
};

struct Program : Resources {
    map<u32, u32> limits;
    unordered_map<string, u32> functions;
    unordered_map<u32, Instruction> code;
    u32 start = 0;
    unordered_map<string, u32> variables;
    unordered_map<u32, map<int32_t, u32>> switches;
    bool call(Cursor &r, Instruction &op, vector<u32> &pending) {
        string name;
        if (!r.stringArg(name, 28))
            return false;
        auto fn = functions.find(lower(name));
        if (fn == functions.end())
            return false;
        op.kind = Kind::Call;
        op.target = fn->second;
        pending.push_back(op.target);
        return true;
    }
    bool expression(Cursor &r, Instruction &op, vector<u32> &pending) {
        if (r.opcode(0x0110)) {
            op.kind = Kind::Integer;
            return r.integer(op.number) && r.opcode(0x0102);
        }
        if (r.opcode(0x0130))
            return call(r, op, pending) && r.opcode(0x01f1) && r.opcode(0x0102);
        string name;
        if (!r.opcode(0x0120) || !r.stringArg(name, 128) || (name[0] != '_' && name[0] != '@'))
            return false;
        auto id = variables.try_emplace(name, u32(variables.size()) + 1).first->second;
        if (id > 128)
            return false;
        op.slot = id;
        if (r.opcode(0x0102)) {
            op.kind = Kind::Variable;
            return true;
        }
        // 0101 0120 name (0101 value 0102) 0210 0102 assigns a value or
        // the return value of an embedded 0130 selector call to the local.
        if (!r.opcode(0x0101))
            return false;
        if (r.opcode(0x0110)) {
            op.kind = Kind::Integer;
            if (!r.integer(op.number))
                return false;
        } else if (!r.opcode(0x0130) || !call(r, op, pending) || !r.opcode(0x01f1))
            return false;
        return r.opcode(0x0102) && r.opcode(0x0210) && r.opcode(0x0102);
    }
    set<string> sounds;
    u64 audioSize = 0;
    set<string> pictures;
    u64 imageBytes = 0;
    bool graphic(string &key) {
        key = resourceName(key);
        if (!key.ends_with(".edt") && !key.ends_with(".ed8") && !key.ends_with(".sal")) {
            string resolved;
            for (auto ext : {".edt", ".ed8", ".sal"}) {
                if (!files.contains(key + ext))
                    continue;
                if (!resolved.empty())
                    return false;
                resolved = key + ext;
            }
            if (resolved.empty())
                return false;
            key = std::move(resolved);
        }
        if (pictures.contains(key))
            return true;
        Image image;
        if (!files.contains(key) || !decode(*this, key, image))
            return false;
        imageBytes += image.rgba.size() * 4;
        if (imageBytes > 512u << 20)
            return false;
        pictures.insert(key);
        return true;
    }
    bool sound(string &key) {
        key = resourceName(key);
        if (!key.ends_with(".wav") || key.size() <= 4)
            return false;
        auto it = files.find(key);
        if (it == files.end())
            return false;
        key.resize(key.size() - 4);
        if (!sounds.insert(key).second)
            return true;
        if ((audioSize += it->second.size) > (256u << 20))
            return false;
        Vorbis lib;
        Track audio(lib);
        return audio.open(*this, key, false) && audio.wavSize &&
               !(audio.wavSize % (2 * audio.channels)) && audio.refill();
    }

    // A 0480 points to the first 0481. Each item links to the following
    // header, with its executable arm placed between them. 0482 closes the list.
    bool menu(Cursor &r, Instruction &op, vector<u32> &pending, unsigned depth) {
        u32 first;
        if (depth >= 16 || !r.address(first) || first != r.pos)
            return false;
        vector<u32> exits;
        while (r.opcode(0x0481)) {
            string caption;
            int32_t enabled;
            u32 end;
            if (exits.size() >= 128 || !r.stringArg(caption, 256) || !r.constant(enabled) ||
                !r.address(end) || end <= r.pos || end > r.limit || r.limit - end < 2)
                return false;
            if (enabled)
                op.links.push_back({std::move(caption), int(r.pos)});
            if (op.links.size() > 8)
                return false;
            Cursor branch{r.code, r.pos, end};
            if (!block(branch, pending, depth + 1))
                return false;
            exits.push_back(end);
            r.pos = end;
        }
        if (op.links.empty() || !r.opcode(0x0482))
            return false;
        for (auto addr : exits) {
            Instruction jump;
            jump.kind = r.pos == prev(limits.upper_bound(addr))->second ? Kind::Return : Kind::Jump;
            jump.target = r.pos;
            if (!code.emplace(addr, std::move(jump)).second)
                return false;
        }
        return true;
    }
    bool block(Cursor &r, vector<u32> &pending, unsigned depth = 0) {
        while (r.pos < r.limit) {
            if (code.size() >= 262144 || pending.size() > 65536)
                return false;
            u32 at = r.pos;
            Instruction op;
            if (r.opcode(0x0301)) {
                op.kind = Kind::Line;
                if (!r.stringArg(op.text, 8192) || !r.opcode(0x0302))
                    return false;
            } else if (r.opcode(0x1305) || r.opcode(0x1308) || r.opcode(0x130b)) {
                auto kind = r.code[at + 1];
                op.kind = kind == 5 ? Kind::Voice : kind == 8 ? Kind::Effect : Kind::Music;
                if (!r.stringArg(op.text, 256))
                    return false;
                if (kind != 5 && !lower(op.text).ends_with(".wav"))
                    op.text += ".wav";
                if (!sound(op.text))
                    return false;
            } else if (r.opcode(0x130c)) {
                op.kind = Kind::StopMusic;
            } else if (r.opcode(0x201d) || r.opcode(0x201f)) {
                op.kind = r.code[at + 1] == 0x1d ? Kind::Background : Kind::Portrait;
                if (!r.stringArg(op.text, 256) || !graphic(op.text))
                    return false;
            } else if (r.opcode(0x0303)) {
                op.kind = Kind::Display;
                if (r.pos >= r.limit || r.code[r.pos++] != 0x11 || !r.opcode(0x0303) ||
                    r.pos >= r.limit || r.code[r.pos++] != 0x12 || !r.opcode(0x0302))
                    return false;
            } else if (r.opcode(0x0480)) {
                op.kind = Kind::Menu;
                if (!menu(r, op, pending, depth))
                    return false;
            } else if (r.opcode(0x0410)) {
                if (!call(r, op, pending))
                    return false;
            } else if (r.opcode(0x04e0)) {
                op.kind = Kind::Dispatch;
                if (!r.address(op.target))
                    return false;
            } else if (r.opcode(0x04e1)) {
                op.kind = Kind::Case;
                if (!r.integer(op.number) || !r.address(op.target))
                    return false;
            } else if (r.opcode(0x04e3)) {
                op.kind = Kind::EndSwitch;
            } else if (r.opcode(0x0420)) {
                op.kind = Kind::Return;
            } else if (r.opcode(0x04fd) || r.opcode(0x04ff)) {
                op.kind = r.code[at + 1] == 0xfd ? Kind::IfZero : Kind::Jump;
                if (!r.address(op.target))
                    return false;
            } else if (r.opcode(0x0101)) {
                if (!expression(r, op, pending))
                    return false;
            } else
                return false;
            op.next = r.pos;
            if (!code.emplace(at, std::move(op)).second)
                return false;
        }
        return true;
    }
    bool parse(const Bytes &b, const string &entry = "$main") {
        if (b.size() < 42 || b.size() > 16u << 20)
            return false;
        auto count = le(b.data());
        if (!count || count > 8192 || 4 + count * 36 >= b.size())
            return false;
        auto base = 4 + count * 36, size = u32(b.size() - base);
        for (u32 i = 0; i < count; ++i) {
            auto row = b.data() + 4 + 36 * i;
            string label = lower(utf8(ocha::pack::fixedString(row, 28)));
            auto offset = le(row + 32);
            if (label.size() < 2 || label.front() != '$' || offset >= size ||
                !limits.emplace(offset, size).second || !functions.emplace(label, offset).second)
                return false;
        }
        for (auto it = limits.begin(); next(it) != limits.end(); ++it)
            it->second = next(it)->first;
        auto root = functions.find(entry);
        if (root == functions.end())
            return false;
        start = root->second;
        vector<u32> pending{start};
        while (!pending.empty()) {
            u32 first = pending.back();
            pending.pop_back();
            if (code.contains(first))
                continue;
            Cursor r{b.data() + base, first, limits.at(first)};
            if (!block(r, pending))
                return false;
        }
        set<u32> linked;
        for (const auto &[pc, op] : code) {
            if (op.kind == Kind::Dispatch) {
                // HGO switch records form a forward chain. The instruction
                // immediately after 04e0 is the unmatched-value destination.
                auto &values = switches[pc];
                u32 dest = op.target;
                auto limit = prev(limits.upper_bound(pc))->second;
                while (true) {
                    auto found = code.find(dest);
                    if (dest <= pc || dest >= limit || found == code.end() ||
                        !linked.insert(dest).second)
                        return false;
                    const auto &item = found->second;
                    if (item.kind == Kind::EndSwitch)
                        break;
                    if (item.kind != Kind::Case || item.target <= dest ||
                        !values.emplace(item.number, item.next).second)
                        return false;
                    dest = item.target;
                }
                if (values.empty())
                    return false;
            }
            if (op.kind != Kind::Jump && op.kind != Kind::Return && op.kind != Kind::Menu &&
                op.next >= prev(limits.upper_bound(pc))->second)
                return false;
            if (op.kind == Kind::Jump || op.kind == Kind::IfZero) {
                if (!code.contains(op.target) ||
                    prev(limits.upper_bound(pc)) != prev(limits.upper_bound(op.target)))
                    return false;
            }
        }
        for (auto &[pc, op] : code)
            if ((op.kind == Kind::Case || op.kind == Kind::EndSwitch) && !linked.contains(pc))
                return false;
        decodeImage = decode;
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
} // namespace activesoft
