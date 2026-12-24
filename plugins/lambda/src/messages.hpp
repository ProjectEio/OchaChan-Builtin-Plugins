#pragma once
#include "script.hpp"
namespace lambda_cls {
// MBT0 groups name a range of one-based text indices. Offset zero is the
// reserved slot at +16. The following section is not an extra line offset.
struct Messages {
    struct Group {
        string name;
        u32 first, count;
    };
    vector<Group> groups;
    vector<string> lines;
    bool parse(Slice bytes) {
        if (bytes.size() < 32 || memcmp(bytes.data(), "MBT0", 4))
            return false;
        auto p = bytes.data();
        u32 count = le(p + 4), n = le(p + 8), table = le(p + 12);
        if (!count || count > 65536 || n < 2 || n > 300000 || le(p + 16) || 16ull + 4 * n > table ||
            u64(table) + count * 12 > bytes.size())
            return false;
        auto first = le(p + 20);
        if (first > bytes.size() || first < table + count * 12)
            return false;
        lines.resize(n);
        for (u32 i = 1; i < n; ++i) {
            auto a = le(p + 16 + i * 4), b = i == n - 1 ? u32(bytes.size()) : le(p + 20 + i * 4);
            if (a >= b || b > bytes.size() || (a & 3) || b - a > 65536)
                return false;
            auto last = find(p + a, p + b, u8(0));
            if (last == p + b || any_of(last, p + b, [](u8 c) { return c != 0; }))
                return false;
            auto s = utf8(string_view(reinterpret_cast<const char *>(p + a), last - p - a));
            if (s.find("\xef\xbf\xbd") != s.npos)
                return false;
            lines[i] = std::move(s);
        }
        u32 previous = 1;
        for (u32 i = 0; i < count; ++i) {
            auto r = p + table + 12 * i;
            u32 base = le(r), num = le(r + 4), name = le(r + 8);
            if (base < previous || base > n || num > n - base || name < table + 12 * count ||
                name >= first)
                return false;
            auto tail = find(p + name, p + first, u8(0));
            if (tail == p + first || tail - p - name > 512)
                return false;
            auto key = utf8(string_view(reinterpret_cast<const char *>(p + name), tail - p - name));
            if (key.find("\xef\xbf\xbd") != key.npos)
                return false;
            groups.push_back({std::move(key), base, num});
            previous = base + num;
        }
        return true;
    }
};
} // namespace lambda_cls
