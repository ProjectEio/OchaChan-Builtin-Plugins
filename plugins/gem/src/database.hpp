#pragma once
#include "package.hpp"
#include "runtime/resources.hpp"
#include <bit>
#include <limits>
#include <optional>
#include <span>
#include <climits>
#include <cmath>
namespace gem {
using namespace std;
using namespace ocha::playback;
using ocha::pack::be32;
using ocha::pack::be64;

// GEM database columns declared as TEXT can contain CP932 bytes. Keep the
// original byte sequences until a field is consumed. No SQL from a title is
// evaluated. Only named, ordinary rowid tables are traversed.
// https://www.sqlite.org/fileformat.html#b_tree_pages
struct Field {
    enum class Type { Null, Integer, Real, Text, Blob } type = Type::Null;
    int64_t number = 0;
    double real = 0;
    string_view bytes;
    bool nil() const { return type == Type::Null; }
    bool integer() const { return type == Type::Integer && number >= INT_MIN && number <= INT_MAX; }
    int value(int missing = 0) const { return integer() ? int(number) : missing; }
    bool text() const { return type == Type::Text && bytes.find('\0') == string_view::npos; }
    bool blob() const { return type == Type::Blob; }
};
using Row = vector<Field>;
inline bool varint(const u8 *&p, const u8 *end, u64 &value) {
    value = 0;
    for (int i = 0; i < 9 && p < end; ++i) {
        u8 c = *p++;
        if (i == 8) {
            value = (value << 8) | c;
            return true;
        }
        value = (value << 7) | (c & 127);
        if (!(c & 128))
            return true;
    }
    return false;
}
inline bool unpackRecord(span<const u8> data, Row &row) {
    auto p = data.data(), end = p + data.size();
    u64 header;
    if (!varint(p, end, header) || header > data.size() || header < u64(p - data.data()))
        return false;
    auto body = data.data() + header, src = body;
    row.clear();
    while (p < body) {
        u64 code;
        if (row.size() >= 64 || !varint(p, body, code) || code == 10 || code == 11)
            return false;
        auto &field = row.emplace_back();
        if (!code)
            continue;
        if (code == 8 || code == 9) {
            field.type = Field::Type::Integer;
            field.number = code - 8;
            continue;
        }
        if (code >= 12) {
            u64 size = (code - 12) / 2;
            if (size > u64(end - src))
                return false;
            field.type = (code & 1) ? Field::Type::Text : Field::Type::Blob;
            field.bytes = string_view(reinterpret_cast<const char *>(src), size_t(size));
            src += size;
            continue;
        }
        constexpr int sizes[] = {0, 1, 2, 3, 4, 6, 8, 8};
        int n = sizes[code];
        if (end - src < n)
            return false;
        u64 v = (*src & 128) ? ~u64(0) : 0;
        for (int j = 0; j < n; ++j)
            v = (v << 8) | *src++;
        if (code == 7) {
            field.type = Field::Type::Real;
            field.real = bit_cast<double>(v);
            if (!isfinite(field.real))
                return false;
        } else {
            field.type = Field::Type::Integer;
            field.number = bit_cast<int64_t>(v);
        }
    }
    return src == end;
}

struct Database {
    using Visit = function<bool(int64_t, const Row &)>;
    Bytes bytes;
    map<string, u32> tables;
    vector<u8> used;
    u32 size = 0, usable = 0, pages = 0;
    string error;
    u64 count = 0;
    bool fail(string message) {
        if (error.empty())
            error = std::move(message);
        return false;
    }
    const u8 *take(u32 page) {
        if (!page || page > pages || used[page])
            return nullptr;
        used[page] = 1;
        return bytes.data() + size_t(page - 1) * size;
    }
    bool walk(u32 page, unsigned depth, const Visit &visit, optional<int64_t> &last) {
        if (depth > 24)
            return false;
        auto *block = take(page);
        if (!block)
            return false;
        auto p = block + (page == 1 ? 100 : 0), end = block + usable;
        if (*p != 5 && *p != 13)
            return false;
        bool leaf = *p == 13;
        auto word = [](const u8 *b) { return (u32(b[0]) << 8) | b[1]; };
        u32 n = word(p + 3), content = word(p + 5);
        if (!content)
            content = 65536;
        u32 header = (page == 1 ? 100 : 0) + (leaf ? 8 : 12);
        if (content > usable || header + 2 * n > content || p[7] > 60)
            return false;
        vector<pair<unsigned, unsigned>> ranges;
        Row row;
        Bytes buffer;
        for (u32 index = 0; index < n; ++index) {
            u32 at = word(block + header + index * 2);
            if (at < content || at >= usable)
                return false;
            auto cell = block + at;
            if (!leaf) {
                if (end - cell < 5)
                    return false;
                u32 left = be32(cell);
                cell += 4;
                u64 split;
                if (!varint(cell, end, split) || !walk(left, depth + 1, visit, last) ||
                    (last && *last > bit_cast<int64_t>(split)))
                    return false;
            } else {
                u64 payload, key;
                if (!varint(cell, end, payload) || !varint(cell, end, key) || !payload ||
                    payload > (4u << 20) || payload > bytes.size())
                    return false;
                auto rowid = bit_cast<int64_t>(key);
                if (last && rowid <= *last)
                    return false;
                last = rowid;
                u32 local = u32(payload);
                if (local > usable - 35) {
                    u32 low = (usable - 12) * 32 / 255 - 23;
                    u32 proposed = low + (local - low) % (usable - 4);
                    local = proposed <= usable - 35 ? proposed : low;
                }
                if (size_t(end - cell) < local)
                    return false;
                auto src = cell;
                cell += local;
                if (payload > local) {
                    if (end - cell < 4)
                        return false;
                    u32 next = be32(cell);
                    cell += 4;
                    buffer.assign(src, src + local);
                    while (buffer.size() < payload) {
                        auto chunk = take(next);
                        if (!chunk)
                            return false;
                        next = be32(chunk);
                        size_t len = min<size_t>(usable - 4, payload - buffer.size());
                        buffer.insert(buffer.end(), chunk + 4, chunk + 4 + len);
                    }
                    if (next)
                        return false;
                    src = buffer.data();
                }
                if (++count > 1500000 || !unpackRecord({src, size_t(payload)}, row) ||
                    !visit(rowid, row))
                    return false;
            }
            ranges.emplace_back(at, unsigned(cell - block));
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return false;
        return leaf || walk(be32(p + 8), depth + 1, visit, last);
    }
    bool open(Bytes source) {
        bytes = std::move(source);
        auto p = bytes.data();
        if (bytes.size() < 512 || bytes.size() > 96u << 20 || memcmp(p, "SQLite format 3", 16))
            return fail("SQLite 文件头无效");
        size = p[16] * 256u + p[17];
        if (size == 1)
            size = 65536;
        if (size < 512 || !has_single_bit(size) || bytes.size() % size || size - p[20] < 480 ||
            p[21] != 64 || p[22] != 32 || p[23] != 32 || p[18] != 1 || p[19] != 1 ||
            be32(p + 44) < 1 || be32(p + 44) > 4 || be32(p + 56) != 1)
            return fail("SQLite 页大小、编码或日志版本不支持");
        usable = size - p[20];
        pages = u32(bytes.size() / size);
        if (be32(p + 28) && be32(p + 24) == be32(p + 92) && be32(p + 28) != pages)
            return fail("SQLite 页数不匹配");
        used.assign(pages + 1, 0);
        optional<int64_t> last;
        if (!walk(
                1, 0,
                [&](int64_t, const Row &row) {
                    if (row.size() != 5 || !row[0].text() || !row[1].text() || !row[2].text())
                        return false;
                    if (row[0].bytes != "table")
                        return true;
                    if (row[1].bytes != row[2].bytes || !row[3].integer() || row[3].number < 2 ||
                        row[3].number > pages || !row[4].text())
                        return false;
                    return tables.emplace(lower(string(row[1].bytes)), u32(row[3].number)).second;
                },
                last))
            return fail("SQLite 表目录损坏");
        return true;
    }
    bool read(const string &name, unsigned fields, const Visit &visit, bool required = true) {
        auto it = tables.find(lower(name));
        if (it == tables.end())
            return !required || fail("缺少数据表 " + name);
        optional<int64_t> last;
        if (!walk(
                it->second, 0,
                [&](int64_t rowid, const Row &cols) {
                    return cols.size() == fields && visit(rowid, cols);
                },
                last))
            return fail("无效的数据表或记录 " + name);
        return true;
    }
};
} // namespace gem
