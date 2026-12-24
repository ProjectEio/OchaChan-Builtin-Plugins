#pragma once
#include "codec.hpp"
namespace caramel {
inline bool legal(string_view name) {
    return !name.empty() && name.size() <= 255 && name != "." && name != ".." &&
           name.find_first_of(":/\\\n\r\t") == name.npos && name.find('\0') == name.npos &&
           name.find("\xef\xbf\xbd") == name.npos;
}
struct Segment {
    u32 pos, size;
};
struct Archive : Resources {
    string error;
    bool fail(string why) {
        if (error.empty())
            error = "Caramel BOX " + std::move(why);
        return false;
    }
    void hash(string_view s) {
        for (auto ch : s)
            fingerprint = (fingerprint ^ u8(ch)) * 16777619u;
        fingerprint = (fingerprint ^ 255u) * 16777619u;
    }
    static Bytes concatenate(const string &path, const vector<Segment> &segments, u32 total) {
        Bytes data(total);
        FILE *f = ocha::runtime::openBinary(path.c_str(), "rb");
        if (!f)
            return {};
        size_t pos = 0;
        for (auto &seg : segments) {
            if (seg.size > total - pos ||
                !ocha::pack::readExactAt(f, seg.pos, data.data() + pos, seg.size))
                break;
            pos += seg.size;
        }
        fclose(f);
        if (pos != total)
            return {};
        return data;
    }
    bool add(FILE *f, const string &path, string key, const vector<Segment> &parts) {
        if (!legal(key) || parts.empty() || files.size() >= 250000)
            return false;
        u32 total = 0;
        for (auto &part : parts) {
            if (!part.size || part.size > (64u << 20) - total)
                return false;
            total += part.size;
        }
        auto &first = parts.front();
        u8 h[6]{};
        if (!ocha::pack::readExactAt(f, first.pos, h, min(first.size, 6u)))
            return false;
        bool tz = !memcmp(h, "tZ", 2), lz = !memcmp(h, "lz", 2);
        u32 length = tz ? le(h + 2) : lz ? be32(h + 2) : total;
        if (!length || length > (64u << 20) || ((tz || lz) && first.size < 6))
            return false;
        Entry e{path, first.pos, length};
        if (parts.size() == 2 && key.ends_with(".ogg") && parts[0].size == parts[1].size &&
            !memcmp(h, "OggS", 4)) {
            // Some layouts put independent copies of the same track near
            // different scenes. Only collapse byte-identical Ogg members.
            auto data = concatenate(path, parts, total);
            if (data.size() != total)
                return false;
            if (equal(data.begin(), data.begin() + first.size, data.begin() + first.size)) {
                length = first.size;
                e.size = length;
            }
        }
        if (tz || lz || (parts.size() > 1 && length == total)) {
            e.unpack = [path, parts, total, tz, lz, length] {
                auto packed = concatenate(path, parts, total);
                if (!tz && !lz)
                    return packed;
                Bytes out;
                if (!(tz ? unpackTZ(packed, out, length) : unpackLZ(packed, out, length)) ||
                    out.size() != length)
                    return Bytes{};
                return out;
            };
        }
        hash(key);
        hash(to_string(length));
        return files.emplace(std::move(key), std::move(e)).second;
    }
    bool arc4(FILE *f, const string &path, const Header &h, u64 extent) {
        auto size = h.size, align = h.stride, count = h.count, first = u32(h.offset),
             recordBytes = h.recordBytes, names = h.names, nameBytes = h.nameBytes,
             segments = h.segments, segmentBytes = h.segmentBytes, base = h.base;
        if (recordBytes != 8 * count || u64(first) + recordBytes > names ||
            u64(names) + nameBytes > segments || u64(segments) + segmentBytes - first > 32u << 20 ||
            !nameBytes || segmentBytes % 3)
            return false;
        Bytes input(size), index;
        if (!ocha::pack::readExactAt(f, first, input.data(), size) ||
            !unpackTZ(input, index, 32u << 20, first) ||
            index.size() != u64(segments) + segmentBytes - first)
            return false;
        names -= first;
        segments -= first;
        vector<pair<u64, u64>> ranges;
        for (u32 i = 0; i < count; ++i) {
            auto row = index.data() + i * 8;
            u32 off = big24(row) * 2, n = row[3], chunks = row[4], ref = big24(row + 5);
            if (!n || !chunks || off + n > nameBytes || ranges.size() + chunks > 500000)
                return false;
            string key = lower(utf8(ocha::pack::fixedString(index.data() + names + off, n)));
            vector<Segment> parts;
            if (chunks > 1 && 3 * (ref + chunks) > segmentBytes)
                return false;
            for (u32 j = 0; j < chunks; ++j) {
                u32 part = chunks == 1 ? ref : big24(index.data() + segments + 3 * (ref + j));
                if (base > UINT32_MAX - part)
                    return false;
                u64 pos = u64(base + part) * align;
                u8 meta[16];
                if (pos < u64(first) + size || pos >= extent || pos + 16 > extent ||
                    !ocha::pack::readExactAt(f, pos, meta, 16))
                    return false;
                auto blocks = be32(meta), bytes = be32(meta + 4);
                if (!bytes || pos + 16 + bytes > extent ||
                    blocks != (u64(bytes) + 15 + align) / align || be32(meta + 8) != bytes ||
                    be32(meta + 12) != 0)
                    return false;
                ranges.emplace_back(pos, pos + 16 + bytes);
                parts.push_back({u32(pos + 16), bytes});
            }
            if (!add(f, path, std::move(key), parts))
                return false;
        }
        return separate(ranges);
    }
    static bool separate(vector<pair<u64, u64>> &ranges) {
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return false;
        return true;
    }
    static bool longNames(const Bytes &b, map<string, string> &names) {
        if (b.size() < 4)
            return false;
        u32 n = le(b.data());
        if (!n || n > 200000 || 4 + n * 8 >= b.size())
            return false;
        auto start = 4 + 8 * n;
        for (u32 i = 0; i < n; ++i) {
            string s[2];
            for (u32 j = 0; j < 2; ++j) {
                u32 pos = le(b.data() + 4 + 8 * i + 4 * j);
                if (pos >= b.size() - start)
                    return false;
                Cursor c{b, start + pos};
                if (!c.stringZ(s[j]) || !legal(s[j]))
                    return false;
                s[j] = lower(std::move(s[j]));
            }
            if (!names.emplace(s[0], s[1]).second)
                return false;
        }
        return true;
    }
    bool arc3(FILE *f, const string &path, const Header &h, u64 extent) {
        auto version = h.version, stride = h.stride, base = h.base, indexBlock = h.indexBlock,
             size = h.size;
        auto first = h.offset;
        Bytes b(size);
        if (!ocha::pack::readExactAt(f, first, b.data(), size))
            return false;
        vector<pair<string, u32>> directory;
        string raw;
        Cursor c{b};
        while (c.left()) {
            auto tag = *c.take(1);
            unsigned prefix = tag >> 4, n = tag & 15;
            bool full = prefix == 15 && n && n != 15;
            if (prefix == 15 && n == 15) {
                if (raw.empty() || u8(raw.back()) == 255)
                    return false;
                raw.back() = char(u8(raw.back()) + 1);
            } else if (prefix != 15 || n) {
                if (full)
                    prefix = 0;
                if (prefix > raw.size() || !n || prefix + n > 16 || c.left() < n)
                    return false;
                raw.resize(prefix);
                raw.append((const char *)c.take(n), n);
            } else {
                if (c.left() < 3 || directory.empty())
                    return false;
                auto blk = big24(b.data() + c.at);
                auto delta = blk < indexBlock ? indexBlock - blk : blk - indexBlock;
                directory.back().second = min(directory.back().second, delta);
            }
            auto p = c.take(full ? 6 : 3);
            if (!p || directory.size() >= 200000 || raw.size() < 4)
                return false;
            auto key =
                lower(utf8(string_view(raw).substr(3)) + "." + utf8(string_view(raw).substr(0, 3)));
            directory.emplace_back(key, big24(p));
        }
        vector<pair<u64, u64>> ranges = {{first, first + size}};
        vector<pair<string, Segment>> members;
        map<string, string> names;
        for (auto &[key, block] : directory) {
            if (base > UINT32_MAX - block)
                return false;
            u64 pos = u64(base + block) * stride;
            u8 head[32];
            if (pos < 32 || pos >= extent || pos + 32 > extent ||
                !ocha::pack::readExactAt(f, pos, head, 32))
                return false;
            u32 bytes = be32(head + 8), flags = be32(head + 20);
            if (!bytes || pos + 32 + bytes > extent || flags > 1)
                return false;
            ranges.emplace_back(pos, pos + 32 + bytes);
            Segment s{u32(pos + 32), bytes};
            if (version > 1 && key == "longinfo.$$$") {
                if (!add(f, path, key, {s}) || !longNames(read(key, 8u << 20), names))
                    return false;
            } else
                members.emplace_back(key, s);
        }
        if (!separate(ranges))
            return false;
        for (auto &[key, part] : members) {
            auto it = names.find(key);
            if (!add(f, path, it == names.end() ? key : it->second, {part}))
                return false;
        }
        return !members.empty();
    }
    bool mount(const string &path, string *format = nullptr) {
        auto n = fileSize(path);
        if (!n || n > UINT32_MAX)
            return fail("资源包尺寸无效");
        auto f = ocha::runtime::openBinary(path.c_str(), "rb");
        if (!f)
            return fail("无法打开资源包");
        Header header;
        bool valid = header.read(f, n);
        bool ok = valid && (header.arc4 ? arc4(f, path, header, n) : arc3(f, path, header, n));
        fclose(f);
        if (!valid)
            return fail("资源包结构不完整");
        if (!ok)
            return fail("文件头已识别，目录或分段数据无效");
        if (format)
            *format = header.arc4 ? "Caramel BOX ARC4" : "Caramel BOX arc3";
        return true;
    }
};
} // namespace caramel
