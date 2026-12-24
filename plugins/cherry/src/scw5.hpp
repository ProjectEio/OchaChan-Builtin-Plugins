#pragma once
#include "scw3.hpp"
namespace cherry {
// regomne/lneditor, lnMels/GsWin, and regomne/chinesize GsWin/rslt/inst.txt.
// Version 5 indexes command and text bytes separately. The engine stores
// parameters as lists of typed values, not consecutive display strings.
struct Directory5 {
    static bool parse(const Bytes &bytes, Module &module) {
        constexpr u32 header = 0x1c8;
        const auto *h = bytes.data();
        if (bytes.size() < header || memcmp(h, "Scw5.x\0", 7) ||
            (le16(h + 18) != 5 && le16(h + 18) != 0x500) || le(h + 32) != 1)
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
        bool waiting = false;
        module.version = 5;
        for (u32 i = 0; i < ops; ++i, opTable += 8) {
            u32 length = le(opTable + 4);
            if (le(opTable) != pc || length < 24 || length > codeBytes - pc)
                return false;
            const u8 *p = code + pc;
            u32 tag = le16(p);
            if (le16(p + 2) != length || (tag != 0x1b8 && tag != 0x1a8 && tag != 0x1aa &&
                                          tag != 0x1a9 && tag != 0x1b4 && tag != 0x1ce))
                return module.reject("GsWin 5 未支持的指令或记录长度错误，偏移 " + to_string(pc));
            auto &cmd = module.code.emplace_back();
            cmd.op = tag;
            cmd.position = pc;
            pc += length;
            u32 pos = 24;
            while (pos < length) {
                size_t param = cmd.args.size();
                if (length - pos < 4 || param >= 128)
                    return false;
                auto flag = le16(p + pos), count = le16(p + pos + 2);
                pos += 4;
                if (tag == 0x1a9 && (!param || param >= 3)) {
                    if (flag != 0xff00 || count != 1 || length - pos < 8 || le(p + pos) != 1 ||
                        le(p + pos + 4) != 0)
                        return false;
                    cmd.args.push_back({Integer, 0});
                    pos += 8;
                    continue;
                }
                if ((tag == 0x1a8 || tag == 0x1aa) && param == 1 && flag == 0xfff0 && !count) {
                    cmd.args.emplace_back();
                    continue;
                }
                if (flag != 0xff00 || !count || count > 64 || count > (length - pos) / 8)
                    return false;
                string part;
                for (u32 j = 0; j < count; ++j, pos += 8) {
                    u32 type = le(p + pos), id = le(p + pos + 4);
                    if ((type != 0x10 && type != 0x100) || id >= strings)
                        return false;
                    auto ref = stringTable + 8 * id;
                    auto s = text + le(ref);
                    u32 n = le(ref + 4);
                    if (n && !s[n - 1])
                        --n;
                    if (n > 8192 || memchr(s, 0, n) || part.size() + n > 8192)
                        return false;
                    part.append(reinterpret_cast<const char *>(s), n);
                }
                auto value = utf8(part);
                if ((value.empty() && tag != 0x1b4 &&
                     !(param == 1 && (tag == 0x1a8 || tag == 0x1aa))) ||
                    value.find("\xef\xbf\xbd") != string::npos ||
                    (decodedBytes += value.size()) > 32u << 20)
                    return false;
                cmd.args.push_back({Text, u32(module.strings.size())});
                module.strings.push_back(std::move(value));
            }
            auto nr = cmd.args.size();
            if (tag == 0x1ce) {
                // DisplaySelect consists of caption / branch name pairs.
                if (nr < 4 || nr % 2)
                    return false;
            } else if (nr != (tag == 0x1a9 ? 7u : (tag == 0x1a8 || tag == 0x1aa) ? 2u : 1u))
                return false;
            waiting = tag == 0x1b4;
        }
        return pc == codeBytes && !waiting;
    }
};
} // namespace cherry
