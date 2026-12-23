#pragma once
#include "package.hpp"
#include "runtime/resources.hpp"
#include <algorithm>
#include <climits>
#include <cstring>
#include <map>
#include <set>
#include <memory>

namespace djsystem {
using namespace ocha::playback;
using namespace std;

// Paths in FILECMB are CP932 leaf names. Decode them before any ASCII folding.
inline string member(string_view raw) {
    auto name = lower(string(raw));
    if (name.empty() || name.size() > 512 || name == "." || name == ".." ||
        name.find_first_of(":\\/") != string::npos || name.find("\xef\xbf\xbd") != string::npos)
        return {};
    for (unsigned char c : name)
        if (c < 32 || c == 127)
            return {};
    return name;
}
struct Library {
    map<string, Entry> files;
    string error;
    u32 fingerprint = 2166136261;
    bool fail(string s) {
        if (error.empty())
            error = std::move(s);
        return false;
    }
    void hash(string_view data) {
        for (unsigned char c : data)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint = (fingerprint ^ 255) * 16777619u;
    }
    bool mount(const string &path) {
        using namespace ocha::pack;
        MountedPack index;
        if (!mountArchive<mountDjSystemDat>(path.c_str(), index))
            return fail("DJSYSTEM 资源包结构不完整或版本不支持");
        if (files.size() + index.entries.size() > 200000)
            return fail("FILECMB 条目过多");
        vector<pair<u64, u64>> ranges;
        for (const auto &e : index.entries) {
            auto key = member(utf8(e.name));
            if (key.empty() || e.offset > UINT32_MAX || e.size > UINT32_MAX ||
                !files.emplace(key, Entry{path, u32(e.offset), u32(e.size)}).second)
                return fail("FILECMB 文件名称重复、越界或无效");
            if (e.size)
                ranges.emplace_back(e.offset, e.offset + e.size);
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return fail("FILECMB 文件区间重叠");
        return true;
    }
    bool script(const string &name, string &text) {
        auto it = files.find(name);
        if (it == files.end())
            return fail("找不到指定的 SPT 剧本 " + name);
        auto bytes = it->second.read(4u << 20);
        constexpr string_view magic = "DJCODE NLINE-NO-ENCODE\n";
        if (bytes.size() <= magic.size() || memcmp(bytes.data(), magic.data(), magic.size()))
            return fail("SPT 不是支持的 DJCODE NLINE-NO-ENCODE 文本 " + name);
        string raw;
        raw.reserve(bytes.size() - magic.size());
        for (size_t i = magic.size(); i < bytes.size(); ++i) {
            if (bytes[i] == 13 && i + 1 < bytes.size() && bytes[i + 1] == 10) {
                raw += '\n';
                ++i;
            } else {
                auto c = u8(~bytes[i]);
                if ((c < 32 && c != 9) || c == 127)
                    return fail("SPT 控制字符无效 " + name);
                raw += char(c);
            }
        }
        hash(name);
        hash(raw);
        text = utf8(raw);
        if (text.find("\xef\xbf\xbd") != string::npos)
            return fail("SPT 编码无效 " + name);
        return true;
    }
};
} // namespace djsystem
