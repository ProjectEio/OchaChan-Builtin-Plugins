#pragma once
#include "package.hpp"
#include "runtime/resources.hpp"
#include <charconv>
#include <memory>
namespace taskforce {
using namespace ocha::playback;
inline string_view trim(string_view s) {
    auto head = s.find_first_not_of(" \r\t\n");
    if (head == string_view::npos)
        return {};
    s.remove_prefix(head);
    return s.substr(0, s.find_last_not_of(" \r\t\n") + 1);
}
inline bool validText(string_view s) {
    return s.find('\0') == string_view::npos && s.find("\xef\xbf\xbd") == string_view::npos;
}
inline string pathKey(string s) {
    replace(s.begin(), s.end(), '\\', '/');
    if (s.empty() || s.size() > 1024 || s.find_first_of(":\t\r\n") != string::npos || !validText(s))
        return {};
    string_view rest = s;
    for (;;) {
        size_t n = rest.find('/');
        auto part = rest.substr(0, n);
        if (part.empty() || part == "." || part == "..")
            return {};
        if (n == string_view::npos)
            break;
        rest.remove_prefix(n + 1);
    }
    return lower(std::move(s));
}
inline bool number(string_view s, int &out) {
    if (s.empty())
        return false;
    auto r = from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == errc{} && r.ptr == s.data() + s.size();
}
inline Bytes expand(const Bytes &data, u32 size) {
    if (!size || size > (64u << 20) || data.empty() || u64(size) > u64(data.size()) * 9)
        return {};
    array<u8, 4096> ring{};
    size_t write = 0xfee, pos = 0;
    Bytes out;
    out.reserve(size);
    auto put = [&](u8 v) {
        ring[write++ & 4095] = v;
        out.push_back(v);
    };
    while (out.size() < size && pos < data.size()) {
        unsigned flags = data[pos++];
        for (unsigned mask = 1; mask < 256 && out.size() < size; mask <<= 1) {
            if (pos >= data.size())
                return {};
            unsigned b = data[pos++];
            if (flags & mask)
                put(u8(b));
            else {
                if (pos >= data.size())
                    return {};
                unsigned c = data[pos++];
                unsigned start = b | ((c & 240) << 4), count = (c & 15) + 3;
                if (count > size - out.size())
                    return {};
                for (unsigned i = 0; i < count; ++i)
                    put(ring[(start + i) & 4095]);
            }
        }
    }
    if (out.size() != size || pos != data.size())
        return {};
    return out;
}
struct Data : Resources {
    string error;
    bool fail(string reason) {
        error = std::move(reason);
        return false;
    }
    bool mount(const string &file) {
        unique_ptr<FILE, decltype(&fclose)> fp(ocha::runtime::openBinary(file.c_str(), "rb"),
                                               &fclose);
        if (!fp || !ocha::runtime::seekOffset(fp.get(), 0, SEEK_END))
            return fail("Taskforce 无法读取 DAT");
        u64 size = ocha::runtime::tellOffset(fp.get());
        auto add = [&](const string &name, u32 offset, u32 expanded, u32 stored) {
            // Decode Shift JIS before folding case or splitting backslashes.
            auto key = pathKey(utf8(name));
            if (key.empty())
                return false;
            Entry e{file, offset, expanded};
            if (stored != expanded) {
                e.unpack = [raw = Entry{file, offset, stored}, expanded]() {
                    return expand(raw.read(64u << 20), expanded);
                };
            }
            return files.emplace(std::move(key), std::move(e)).second;
        };
        if (!ocha::pack::visitTaskforceDat(fp.get(), size, add))
            return fail("Taskforce DAT 目录名重复、长度无效或条目重叠");
        return true;
    }
    void mix(string_view s) {
        for (u8 c : s)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint *= 16777619u;
    }
    bool source(const string &path, string &s) {
        auto it = files.find(path);
        if (it == files.end())
            return fail("Taskforce 缺少脚本 " + path);
        if (!it->second.size) {
            // The trial manifest lists empty optional definition units.
            mix(path);
            s.clear();
            return true;
        }
        auto data = it->second.read(4u << 20);
        if (data.empty() || data.size() != it->second.size)
            return fail("Taskforce 脚本读取或解压失败 " + path);
        mix(path);
        string_view raw(reinterpret_cast<const char *>(data.data()), data.size());
        mix(raw);
        s = utf8(raw);
        if (!validText(s))
            return fail("Taskforce 脚本不是有效的 CP932 文本 " + path);
        return true;
    }
};
} // namespace taskforce
