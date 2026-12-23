#pragma once
#include "archive_index.hpp"
#include <charconv>
#include <string_view>

namespace ocha::pack {
// FILECMB-DATA-LIST-IN has one row per file, with absolute start and exclusive end.
inline bool mountDjSystemDat(FILE *f, u64 fileSize, MountedPack &out) {
    constexpr string_view magic = "FILECMB-DATA-LIST-IN\n";
    string buf(static_cast<size_t>(min<u64>(fileSize, 1ull << 20)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()) || !buf.starts_with(magic))
        return false;
    out.format = "DJSYSTEM FILECMB";
    size_t pos = magic.size();
    u64 first = fileSize;
    while (pos < buf.size()) {
        size_t end = buf.find('\n', pos);
        if (end == string::npos || end - pos > 2048)
            return false;
        string_view line(buf.data() + pos, end - pos);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        pos = end + 1;
        if (line == "LIST-END")
            return !out.entries.empty() && first >= pos;
        auto take = [&]() {
            auto sep = line.find_first_of(" \t");
            auto field = line.substr(0, sep);
            if (sep == string_view::npos)
                line = {};
            else {
                auto rest = line.find_first_not_of(" \t", sep);
                line.remove_prefix(rest == string_view::npos ? line.size() : rest);
            }
            return field;
        };
        auto number = [](string_view field, u64 &v) {
            if (field.empty())
                return false;
            auto end = field.data() + field.size();
            auto result = from_chars(field.data(), end, v);
            return result.ec == errc{} && result.ptr == end;
        };
        auto name = take();
        u64 start = 0, finish = 0;
        if (name.empty() || name.find('\0') != string_view::npos || !number(take(), start) ||
            !number(take(), finish) || !line.empty() || start > finish || finish > fileSize ||
            out.entries.size() >= 200000)
            return false;
        first = min(first, start);
        out.entries.push_back({string(name), start, finish - start});
    }
    return false;
}
} // namespace ocha::pack
