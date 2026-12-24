#pragma once
#include "archive_index.hpp"
#include "runtime/resources.hpp"
#include <set>

namespace winters {
using namespace ocha::playback;

// CAPYBARA uses a sparse, numbered directory. Empty CRLF records consume
// a slot. An ISD reference can select that slot or a separate CP932 name.
struct Slot {
    string name;
    u32 index;
    Entry data;
};
struct Directory {
    vector<Slot> slots;

    bool open(const string &path, bool cfp = false) {
        auto total = fileSize(path);
        u8 header[32];
        if (total < sizeof(header) || total > UINT32_MAX ||
            ocha::runtime::readFileAt(path.c_str(), 0, header, sizeof(header)) != sizeof(header) ||
            memcmp(header, cfp ? "CAPYBARA DAT 002" : "CAPYBARA DAT 001", 16))
            return false;
        u32 head = cfp ? 32 : 24, stride = cfp ? 12 : 8;
        u32 off = le(header + (cfp ? 20 : 16)), length = le(header + (cfp ? 24 : 20));
        if (off <= head || off > total || length > total - off || !length || length > (8u << 20) ||
            (off - head) % stride || off - head > 200000u * stride)
            return false;
        auto table = Entry{path, head, off - head}.read();
        auto bytes = Entry{path, off, length}.read();
        if (table.empty() || bytes.empty())
            return false;
        string_view lines(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        vector<pair<u32, u32>> ranges;
        u32 id = 0;
        bool end = false;
        while (!lines.empty()) {
            auto split = lines.find('\n');
            auto text = lines.substr(0, split);
            lines.remove_prefix(split == lines.npos ? lines.size() : split + 1);
            if (text.ends_with('\r'))
                text.remove_suffix(1);
            if (text == ":END") {
                if (!lines.empty())
                    return false;
                end = true;
                break;
            }
            if (id >= table.size() / stride)
                return false;
            auto p = table.data() + id * stride;
            u32 start = le(p), size = le(p + 4);
            ++id;
            if (text.empty()) {
                if (size)
                    return false;
                continue;
            }
            if (text.size() > 256 || text.find('\0') != text.npos || !size ||
                start < off + length || start > total || size > total - start)
                return false;
            string name = lower(utf8(text));
            if (name == "." || name == ".." || name.find_first_of("/\\:\r\n\t") != name.npos ||
                name.find("\xef\xbf\xbd") != name.npos)
                return false;
            slots.push_back({std::move(name), id - 1, {path, start, size}});
            ranges.emplace_back(start, start + size);
        }
        if (slots.empty() || (!cfp && !end))
            return false;
        // Fixed capacity directories may reserve extra slots. Every
        // populated slot must have a name in the directory.
        for (size_t i = id; i < table.size() / stride; ++i)
            if (le(table.data() + i * stride + 4))
                return false;
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return false;
        return true;
    }
};
} // namespace winters
