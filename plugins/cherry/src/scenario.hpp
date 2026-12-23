#pragma once
#include "lzss.hpp"
#include "runtime/reader.hpp"

namespace cherry {
using namespace ocha::playback;

// SCW v5. The instruction and string tables have independent offset spaces.
// References: regomne/lneditor lnMels/GsWin, regomne/chinesize GsWin/rslt/inst.txt.
struct Script : Resources {
    struct Page {
        string text, voice, icon;
    };
    vector<Page> dialogue;
    set<string> checked;
    u64 mediaBytes = 0;
    bool asset(const string &key, bool audio) {
        if (checked.contains(key))
            return true;
        const auto *entry = find(key);
        if (!entry || (mediaBytes += entry->size) > (256u << 20))
            return false;
        if (audio) {
            Vorbis lib;
            Track sound(lib);
            if (!sound.open(*this, key.substr(0, key.size() - 4), false) ||
                sound.wavSize % (sound.channels * 2) || !sound.refill())
                return false;
        } else {
            Image image;
            if (!loadBitmap(entry->read(), image))
                return false;
        }
        checked.insert(key);
        return true;
    }
    bool parse(const Bytes &bytes) {
        constexpr u32 header = 0x1c8;
        const auto *h = bytes.data();
        if (bytes.size() < header || memcmp(h, "Scw5.x\0", 7) || le16(h + 18) != 5 ||
            le(h + 32) != 1)
            return false;
        const auto method = le(h + 20), total = le(h + 24), packed = le(h + 28);
        if (method && method != UINT32_MAX)
            return false;
        const u32 stored = method ? packed : total;
        if (!stored || !total || total > 32u << 20 || stored > bytes.size() - header ||
            bytes.size() - header - stored > 3)
            return false;
        for (size_t i = header + stored; i < bytes.size(); ++i)
            if (bytes[i])
                return false;
        const auto ops = le(h + 36), strings = le(h + 40), extra = le(h + 44);
        const auto codeBytes = le(h + 48), stringBytes = le(h + 52), extraBytes = le(h + 56);
        if (!ops || ops > 65536 || !strings || strings > 262144 || extra > 262144 ||
            8ull * (ops + strings + extra) + codeBytes + stringBytes + extraBytes != total)
            return false;
        Bytes data(bytes.begin() + header, bytes.begin() + header + stored);
        for (size_t i = 0; i < data.size(); ++i)
            data[i] ^= u8(i);
        if (method) {
            Bytes decoded(total);
            if (!expand(data, decoded))
                return false;
            data.swap(decoded);
        }
        const auto *opTable = data.data(), *stringTable = opTable + 8 * ops,
                   *otherTable = stringTable + 8 * strings;
        const auto *code = otherTable + 8 * extra, *text = code + codeBytes;
        auto valid = [](const u8 *index, u32 count, u32 size) {
            for (u32 i = 0; i < count; ++i, index += 8)
                if (le(index) > size || le(index + 4) > size - le(index))
                    return false;
            return true;
        };
        if (!valid(stringTable, strings, stringBytes) || !valid(otherTable, extra, extraBytes))
            return false;
        u32 pc = 0;
        size_t decodedBytes = 0;
        string icon;
        bool waiting = false;
        for (u32 i = 0; i < ops; ++i, opTable += 8) {
            const u32 length = le(opTable + 4);
            if (le(opTable) != pc || length < 24 || length > codeBytes - pc)
                return false;
            const auto *p = code + pc;
            const u32 op = le16(p);
            if (le16(p + 2) != length ||
                (op != 0x1b8 && op != 0x1a8 && op != 0x1aa && op != 0x1a9 && op != 0x1b4))
                return false;
            pc += length;
            u32 pos = 24;
            Page line;
            unsigned params = op == 0x1a9 ? 7 : op == 0x1b8 || op == 0x1b4 ? 1 : 2;
            for (unsigned param = 0; param < params; ++param) {
                if (length - pos < 4)
                    return false;
                auto flag = le16(p + pos), count = le16(p + pos + 2);
                pos += 4;
                if (op == 0x1a9 && (param == 0 || param >= 3)) {
                    // Limit numeric voice controls to literal defaults.
                    if (flag != 0xff00 || count != 1 || length - pos < 8 || le(p + pos) != 1 ||
                        le(p + pos + 4) != 0)
                        return false;
                    pos += 8;
                    continue;
                }
                if (params == 2 && param && flag == 0xfff0 && !count)
                    continue;
                if (flag != 0xff00 || !count || count > 64 || count > (length - pos) / 8)
                    return false;
                string part;
                for (unsigned j = 0; j < count; ++j, pos += 8) {
                    auto type = le(p + pos), id = le(p + pos + 4);
                    if ((type != 0x10 && type != 0x100) || id >= strings)
                        return false;
                    const auto *entry = stringTable + 8 * id;
                    auto n = le(entry + 4);
                    const auto *s = text + le(entry);
                    if (n && !s[n - 1])
                        --n;
                    if (n > 8192 || memchr(s, 0, n) || part.size() + n > 8192)
                        return false;
                    part.append(reinterpret_cast<const char *>(s), n);
                }
                auto value = utf8(part);
                if (op == 0x1b4) {
                    icon = resourceName(value);
                    if (!icon.empty() &&
                        (!icon.ends_with(".bmp") || icon.size() > 256 || !asset(icon, false)))
                        return false;
                    waiting = true;
                } else if (op == 0x1a9 && param == 2) {
                    auto key = resourceName(value);
                    if (!key.ends_with(".wav") || key.size() <= 4 || key.size() > 256 ||
                        !asset(key, true))
                        return false;
                    line.voice = key.substr(0, key.size() - 4);
                } else if (!value.empty()) {
                    if (!line.text.empty())
                        line.text += '\n';
                    line.text += value;
                } else if (line.text.empty())
                    return false;
            }
            if (pos != length)
                return false;
            if (op == 0x1b4)
                continue;
            waiting = false;
            line.icon = icon;
            decodedBytes += line.text.size() + icon.size() + line.voice.size();
            if (line.text.empty() || line.text.size() > 16384 || decodedBytes > 32u << 20)
                return false;
            dialogue.push_back(std::move(line));
        }
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return pc == codeBytes && !dialogue.empty() && !waiting;
    }
};

struct Player {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    const Script *program = nullptr;
    vector<Choice> choices;
    string text;
    bool ended = false;
    bool step(int answer = -1) {
        if (!program || ended || answer != -1)
            return false;
        if (mark.page == program->dialogue.size()) {
            ended = true;
            return false;
        }
        const auto &page = program->dialogue[mark.page++];
        text = page.text;
        scene.voice = page.voice;
        scene.sprites.clear();
        if (!page.icon.empty()) {
            auto &portrait = scene.sprites[0];
            portrait.file = page.icon;
            portrait.x = 40;
            portrait.y = 304;
            portrait.width = portrait.height = 160;
        }
        return true;
    }
    bool restore(const Script &source, const string &, const Bookmark &save) {
        if (!save.page || save.count || save.page > source.dialogue.size())
            return false;
        program = &source;
        mark.page = save.page - 1;
        return step();
    }
};
} // namespace cherry
