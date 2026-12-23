#pragma once
#include "package.hpp"
#include "runtime/resources.hpp"
#include <span>
namespace emon {
using namespace ocha::playback;
// KizunaEngine/enginego/brand/emon/eme: script entries carry a 12-byte
// header outside their recorded payload. In a split stream the second
// part is physically first; each part starts with a fresh dictionary.
inline bool inflateScript(span<const u8> input, u32 count, u32 window, u32 start, Bytes &out) {
    if (!count || !window || window > 4096 || count > input.size() * 9)
        return false;
    array<u8, 4096> data{};
    u32 write = (window - start % window) % window;
    auto push = [&](u8 v) {
        data[write] = v;
        write = (write + 1) % window;
        out.push_back(v);
    };
    while (count) {
        if (input.empty())
            return false;
        u32 flags = input.front();
        input = input.subspan(1);
        for (unsigned bit = 1; bit <= 128 && count; bit <<= 1) {
            if (flags & bit) {
                if (input.empty())
                    return false;
                push(input[0]);
                input = input.subspan(1);
                --count;
            } else {
                if (input.size() < 2)
                    return false;
                u32 pos = input[0] | ((input[1] & 240) << 4), length = (input[1] & 15) + 3;
                if (length > count)
                    return false;
                input = input.subspan(2);
                count -= length;
                for (u32 k = 0; k < length; ++k)
                    push(data[(pos + k) % window]);
            }
        }
    }
    return input.empty();
}
inline bool catalog(Resources &p, const string &file) {
    using namespace ocha::pack;
    auto length = fileSize(file);
    if (length > UINT32_MAX)
        return false;
    MountedPack pack;
    vector<EmeRecord> records;
    auto fp = ocha::runtime::openBinary(file.c_str(), "rb");
    if (!fp)
        return false;
    bool ok = readEmonEme(fp, length, pack, &records);
    fclose(fp);
    if (!ok || records.size() != pack.entries.size() || records.size() > 10000)
        return false;
    u64 end = length - 44 - records.size() * 96;
    u64 prev = 8;
    for (size_t i = 0; i < records.size(); i++) {
        auto &m = pack.entries[i];
        auto info = records[i];
        auto name = resourceName(utf8(m.name));
        if (m.offset < prev || m.offset + m.size > end || !ocha_valid_path(name.c_str()) ||
            name.find("\xef\xbf\xbd") != string::npos)
            return false;
        prev = m.offset + m.size;
        Entry item{file, u32(m.offset), u32(m.size)};
        if (info.type == 3) {
            if (!name.ends_with(".txt") || !m.size || m.size > (3u << 20) || prev + 12 > end)
                return false;
            auto header = Entry{file, item.offset, 12}.read();
            if (header.size() != 12)
                return false;
            item.offset += 12;
            prev += 12;
            if (info.window) {
                u32 head = le(header.data()), second = le(header.data() + 4);
                if (!info.plain || info.plain > (2u << 20) || info.window > 4096 ||
                    second > info.plain)
                    return false;
                bool split = second && second < info.plain;
                if (split && (!head || head > item.size || prev + head > end))
                    return false;
                if (!split)
                    head = second = 0;
                prev += head;
                Entry raw{file, item.offset, item.size + head};
                item.size = info.plain;
                item.unpack = [raw, head, second, info]() {
                    Bytes out;
                    auto bytes = raw.read();
                    if (bytes.size() != raw.size)
                        return out;
                    auto part = [&](span<const u8> input, u32 n) {
                        return inflateScript(input, n, info.window, info.initial, out);
                    };
                    if (!part(span(bytes).subspan(head), info.plain - second) ||
                        (second && !part(span(bytes).first(head), second)))
                        return Bytes{};
                    return out;
                };
            }
        } else {
            if (name.ends_with(".txt"))
                return false;
            if (!name.ends_with(".wav") && !name.ends_with(".bmp"))
                continue;
            if (info.window || info.type == 4)
                return false;
        }
        if (!p.files.emplace(name, std::move(item)).second)
            return false;
    }
    return true;
}
} // namespace emon
