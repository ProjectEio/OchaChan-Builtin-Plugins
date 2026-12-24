#pragma once
#include "script.hpp"

namespace lambda_cls {
enum class MediaKind { Picture, Music, Effect };

// Some MBT0 releases publish three consecutive name tables in initialized
// data. Entries are pairs of PE32 image addresses referring to NUL-terminated
// strings in .rdata. The same empty string closes both fields of every table.
// Only read the headers and these two data sections, never load the program.
struct AssetNames {
    using Table = map<string, string>;
    array<Table, 3> aliases;
    size_t rows = 0;

    static void add(Table &table, const string &name, const string &id) {
        auto [it, inserted] = table.emplace(name, id);
        if (!inserted && it->second != id)
            it->second.clear();
    }
    const Table &operator[](MediaKind kind) const { return aliases[size_t(kind)]; }

  private:
    struct Section {
        u32 start = 0, offset = 0, length = 0;
        Bytes read(const string &path) const { return Entry{path, offset, length}.read(16u << 20); }
    };
    static bool directory(const string &path, u32 size, Section &strings, Section &records) {
        auto dos = Entry{path, 0, 64}.read();
        if (dos.size() != 64 || memcmp(dos.data(), "MZ", 2))
            return false;
        auto offset = le(dos.data() + 60);
        if (offset < 64 || offset > size - 24)
            return false;
        auto pe = Entry{path, offset, 24}.read();
        if (pe.size() != 24 || memcmp(pe.data(), "PE\0\0", 4) || le16(pe.data() + 4) != 0x14c)
            return false;
        auto n = le16(pe.data() + 6), optional = le16(pe.data() + 20);
        if (!n || n > 96 || optional < 96 || optional > 4096)
            return false;
        u32 length = optional + 40u * n;
        if (length > size - offset - 24)
            return false;
        auto header = Entry{path, offset + 24, length}.read();
        if (header.size() != length || le16(header.data()) != 0x10b)
            return false;
        auto base = le(header.data() + 28);
        if (!base)
            return false;
        vector<pair<u32, u32>> ranges;
        for (unsigned i = 0; i < n; ++i) {
            auto p = header.data() + optional + i * 40;
            u32 bytes = le(p + 16), at = le(p + 20), flags = le(p + 36);
            if (!bytes)
                continue;
            if (at < offset + 24 + length || at > size || bytes > size - at)
                return false;
            for (auto [a, b] : ranges)
                if (at < b && at + bytes > a)
                    return false;
            ranges.emplace_back(at, at + bytes);
            bool text = !memcmp(p, ".rdata\0\0", 8);
            if (!text && memcmp(p, ".data\0\0\0", 8))
                continue;
            if ((flags & 0x60000060u) != 0x40000040u || (text && (flags & 0x80000000u)))
                return false;
            auto &s = text ? strings : records;
            u64 address = u64(base) + le(p + 12);
            if (s.length || address + bytes > 0x100000000ull || !le(p + 8))
                return false;
            s = {u32(address), at, min(bytes, le(p + 8))};
        }
        return strings.length && records.length >= 48 &&
               (u64(strings.start) + strings.length <= records.start ||
                u64(records.start) + records.length <= strings.start);
    }
    static bool identifier(string_view name, string_view prefix) {
        return name.size() > prefix.size() && name.starts_with(prefix) && name.size() <= 39 &&
               name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == name.npos;
    }

  public:
    bool read(const string &path) {
        auto size = fileSize(path);
        Section strings, records;
        if (size < 256 || size > (32u << 20) || !directory(path, u32(size), strings, records))
            return false;
        auto data = records.read(path), names = strings.read(path);
        if (data.empty() || names.empty())
            return false;
        auto word = [&](u32 address) -> string_view {
            if (address < strings.start || address - strings.start >= names.size())
                return {};
            size_t at = address - strings.start;
            auto p = reinterpret_cast<const char *>(names.data() + at);
            auto end = static_cast<const char *>(memchr(p, 0, min<size_t>(names.size() - at, 121)));
            return end ? string_view(p, size_t(end - p)) : string_view();
        };
        auto address = [&](size_t at) { return le(data.data() + at); };
        constexpr array<string_view, 3> types{"CID_", "BGM_", "SEID_"};
        AssetNames found;
        // Limit the total number of pairs examined even for malformed tables.
        size_t budget = 65536;
        for (size_t pos = 0; pos + 48 <= data.size(); pos += 4) {
            if (!identifier(word(address(pos)), types[0]))
                continue;
            AssetNames current;
            u32 terminator = 0;
            size_t cursor = pos;
            bool valid = true;
            for (size_t i = 0; valid && i < types.size(); ++i) {
                auto &items = current.aliases[i];
                while (true) {
                    if (!budget--)
                        return false;
                    if (cursor + 8 > data.size() || current.rows > 16384) {
                        valid = false;
                        break;
                    }
                    u32 a = address(cursor), b = address(cursor + 4);
                    auto id = word(a);
                    if (a == b && id.data() && id.empty()) {
                        valid = !items.empty() && (!terminator || terminator == a);
                        terminator = a;
                        cursor += 8;
                        break;
                    }
                    if (!identifier(id, types[i])) {
                        valid = false;
                        break;
                    }
                    auto alias = utf8(word(b));
                    if (!keyName(alias) || alias.find("\xef\xbf\xbd") != string::npos) {
                        valid = false;
                        break;
                    }
                    add(items, lower(std::move(alias)), lower(string(id)));
                    ++current.rows;
                    cursor += 8;
                }
            }
            if (valid) {
                if (found.rows)
                    return false;
                found = std::move(current);
            }
            if (cursor > pos)
                pos = cursor - 4;
        }
        if (!found.rows)
            return false;
        *this = std::move(found);
        return true;
    }
};
} // namespace lambda_cls
