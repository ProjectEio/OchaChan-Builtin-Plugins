#pragma once
#include "package.hpp"
#include "runtime/bitmap.hpp"
#include "runtime/image.hpp"
#include <charconv>
#include <sstream>
#include <memory>

namespace den {
using namespace std;
using namespace ocha::playback;
using ocha::runtime::Bitmap;

inline string trim(string s) {
    auto a = s.find_first_not_of(" \t\r\n");
    return a == s.npos ? string{} : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline string clean(string s) {
    auto p = s.find(';');
    if (p != s.npos)
        s.resize(p);
    // Full width spaces occur in indentation and before comments.
    while (s.ends_with("　"))
        s.resize(s.size() - 3);
    s = trim(std::move(s));
    return s.starts_with("//") ? string{} : s;
}
inline vector<string> words(string s, bool commas = false) {
    if (commas)
        replace(s.begin(), s.end(), ',', ' ');
    size_t p = 0;
    while ((p = s.find("　", p)) != s.npos) {
        s.replace(p, 3, " ");
        ++p;
    }
    vector<string> out;
    istringstream in(s);
    for (string a; in >> a;)
        out.push_back(std::move(a));
    return out;
}
inline bool digits(string_view n) {
    return !n.empty() && n.find_first_not_of("0123456789") == n.npos;
}
inline bool decimal(string_view n, int &v) {
    auto e = n.data() + n.size();
    auto r = from_chars(n.data(), e, v);
    return r.ec == errc() && r.ptr == e;
}
inline string pad(int i, size_t n) {
    string s = to_string(i);
    return s.size() < n ? string(n - s.size(), '0') + s : s;
}
inline bool legal(string_view k) {
    if (k.empty() || k.size() > 768 || k.find_first_of("\\:\r\n\t") != k.npos ||
        k.find('\0') != k.npos || k.find("\xef\xbf\xbd") != k.npos)
        return false;
    for (;;) {
        auto p = k.find('/');
        auto part = k.substr(0, p);
        if (part.empty() || part == ".." || part == ".")
            return false;
        if (p == k.npos)
            return true;
        k.remove_prefix(p + 1);
    }
}
struct Archive : Resources {
    string error;
    map<string, string> catalog;
    bool fail(string s) {
        if (error.empty())
            error = "DenSDK " + std::move(s);
        return false;
    }
    void hash(string_view s) {
        for (auto c : s)
            fingerprint = (fingerprint ^ u8(c)) * 16777619u;
        fingerprint = (fingerprint ^ 255u) * 16777619u;
    }
    bool mount(const string &name, const string &path) {
        string dir = lower(name);
        if (!dir.ends_with(".dat") || dir.find('/') != dir.npos || !legal(dir) || dir.size() == 4)
            return fail("资源包名称无效");
        dir.resize(dir.size() - 4);
        auto bytes = fileSize(path);
        if (!bytes || bytes > UINT32_MAX)
            return fail("资源包尺寸无效 " + name);
        auto f = ocha::runtime::openBinary(path.c_str(), "rb");
        if (!f)
            return fail("无法打开 " + name);
        ocha::pack::MountedPack pack;
        vector<ocha::pack::DenMember> info;
        bool ok = ocha::pack::readDen(f, bytes, pack, &info);
        fclose(f);
        if (!ok || pack.entries.size() != info.size() || files.size() + info.size() > 250000)
            return fail("资源包结构不完整 " + name);
        vector<pair<u64, u64>> ranges;
        ranges.reserve(info.size());
        for (size_t i = 0; i < info.size(); ++i) {
            auto &e = pack.entries[i];
            auto [length, method] = info[i];
            auto local = resourceName(utf8(e.name));
            auto key = dir + "/" + local;
            if (!legal(local) || !e.size || e.size > (64u << 20) || method > 1 ||
                (method && (!length || length > (64u << 20))) ||
                (!method && length && length != e.size))
                return fail("成员的路径、压缩类型或长度不合法 " + key);
            ranges.emplace_back(e.offset, e.offset + e.size);
            Entry src{path, u32(e.offset), u32(e.size)};
            Entry item = src;
            if (method) {
                item.size = length;
                item.unpack = [src, length] {
                    auto b = src.read(64u << 20);
                    Bytes data;
                    if (b.empty() || !ocha::codec::inflateZlib(b.data(), b.size(), data, length,
                                                               64u << 20, true))
                        return Bytes{};
                    return data;
                };
            }
            if (!files.emplace(key, std::move(item)).second)
                return fail("重复成员 " + key);
            hash(key);
            hash(to_string(e.size));
            auto dot = local.rfind('.');
            if (dot != local.npos) {
                auto id = dir + "/" + local.substr(local.rfind('/') + 1);
                auto [it, inserted] = catalog.emplace(id, key);
                if (!inserted)
                    it->second.clear();
            }
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return fail("资源区间重叠 " + name);
        return true;
    }
    string byName(const string &id) const {
        auto it = catalog.find(id);
        return it == catalog.end() ? string{} : it->second;
    }
    template <class Visitor> bool lines(const string &key, Visitor visit) {
        auto b = read(key, 4u << 20);
        if (b.empty() || std::find(b.begin(), b.end(), 0) != b.end())
            return fail("无法读取文本 " + key);
        auto data = utf8(string_view((const char *)b.data(), b.size()));
        if (data.find("\xef\xbf\xbd") != data.npos)
            return fail("CP932 字符损坏 " + key);
        hash(data);
        istringstream in(data);
        string s;
        unsigned row = 0;
        while (getline(in, s)) {
            ++row;
            s = clean(std::move(s));
            if (!s.empty() && (s.size() > 16384 || !visit(s, row)))
                return fail("格式错误 " + key + " #" + to_string(row));
        }
        return true;
    }
    bool bitmap(const string &key, Bitmap &dst) const {
        auto data = read(key, 32u << 20);
        size_t limit = 8u << 20;
        if (key.ends_with(".png"))
            return data.size() >= 45 && !memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8) &&
                   !memcmp(data.data() + data.size() - 8, "IEND", 4) && dst.decode(data, limit);
        Image image;
        if (!key.ends_with(".bmp") || !loadBitmap(data, image) || image.w > 8192 || image.h > 8192)
            return false;
        dst.w = int(image.w);
        dst.h = int(image.h);
        dst.pixels = std::move(image.rgba);
        return true;
    }
};
} // namespace den
