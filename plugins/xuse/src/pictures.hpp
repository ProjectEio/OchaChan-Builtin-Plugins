#pragma once
#include "runtime/image.hpp"
#include <charconv>
namespace xuse {
using namespace ocha::playback;

// DIB scanlines are stored bottom first. In bare transition banks the RLE8
// runs and end-of-line markers are the only source of the dimensions.
// https://learn.microsoft.com/windows/win32/gdi/bitmap-compression
struct Plane {
    enum Format { Bgr, Gray, Runs, Palette };
    Entry source;
    u32 w = 0, h = 0;
    Format format = Runs;
    static constexpr u32 limit = 8u << 20;
    static bool fits(u32 x, u32 y) {
        return x && y && x <= 8192 && y <= 8192 && u64(x) * y <= limit;
    }
    static bool rle(const u8 *data, size_t size, Bytes &pixels, u32 &width, u32 &height) {
        if ((width || height) && !fits(width, height))
            return false;
        pixels.clear();
        if (width)
            pixels.reserve(width * height);
        u32 x = 0, y = 0;
        for (size_t at = 0; at + 2 <= size;) {
            u32 n = data[at++], value = data[at++];
            if (!n && !value) {
                if (!width)
                    width = x;
                if (!width || x != width || ++y > 8192 || (height && y > height))
                    return false;
                x = 0;
                continue;
            }
            if (!n && value == 1) {
                if (!height)
                    height = y;
                return at == size && !x && y == height && fits(width, height) &&
                       pixels.size() == width * height;
            }
            // Delta runs cannot establish a missing image width.
            if (!n && value == 2) {
                if (!width || !height || at + 2 > size)
                    return false;
                auto dx = data[at++], dy = data[at++];
                if (dx > width - x || dy >= height - y)
                    return false;
                x += dx;
                y += dy;
                pixels.resize(y * width + x);
                continue;
            }
            u32 count = n ? n : value;
            if (x + count > (width ? width : 8192) || (height && y >= height) ||
                pixels.size() + count > limit)
                return false;
            if (n)
                pixels.insert(pixels.end(), n, u8(value));
            else {
                auto padded = count + (count & 1);
                if (padded > size - at)
                    return false;
                pixels.insert(pixels.end(), data + at, data + at + count);
                at += padded;
            }
            x += count;
        }
        return false;
    }
    bool unpack(Bytes &raw, u32 &width, u32 &height) const {
        auto b = source.read();
        if (b.empty())
            return false;
        width = w;
        height = h;
        if (format == Runs)
            return rle(b.data(), b.size(), raw, width, height);
        if (format == Palette) {
            if (b.size() < 54 || memcmp(b.data(), "BM", 2) || le(b.data() + 2) != b.size() ||
                le(b.data() + 14) != 40 || le16(b.data() + 26) != 1 || le16(b.data() + 28) != 8 ||
                le(b.data() + 30) != 1)
                return false;
            auto at = le(b.data() + 10), used = le(b.data() + 46);
            if (!used)
                used = 256;
            if (used > 256 || at < 54 + used * 4 || at >= b.size())
                return false;
            auto size = le(b.data() + 34);
            width = le(b.data() + 18);
            height = le(b.data() + 22);
            if (!fits(width, height) || (size && size != b.size() - at) ||
                !rle(b.data() + at, b.size() - at, raw, width, height))
                return false;
            for (auto &value : raw) {
                if (value >= used)
                    return false;
                auto rgb = b.data() + 54 + 4 * value;
                value = u8((rgb[0] * 29 + rgb[1] * 150 + rgb[2] * 77 + 128) >> 8);
            }
            return true;
        }
        if (!fits(w, h))
            return false;
        u32 row = w * (format == Bgr ? 3 : 1), stride = (row + 3) & ~3u;
        if (stride * h != b.size())
            return false;
        for (u32 j = 1; j < h && row != stride; ++j)
            memmove(b.data() + row * j, b.data() + stride * j, row);
        b.resize(row * h);
        raw = std::move(b);
        return true;
    }
    bool image(Image &out, const Plane *alpha = nullptr) const {
        Bytes pixels, opacity;
        u32 width, height, aw, ah;
        if (!unpack(pixels, width, height))
            return false;
        if (alpha && (alpha->format == Bgr || !alpha->unpack(opacity, aw, ah) || aw != width ||
                      ah != height))
            return false;
        out.w = width;
        out.h = height;
        out.rgba.resize(width * height);
        for (u32 y = 0; y < height; ++y)
            for (u32 x = 0; x < width; ++x) {
                auto pos = y * width + x;
                auto color = format == Bgr ? opaqueBgr(pixels.data() + 3 * pos)
                                           : 0xff000000u | pixels[pos] * 0x10101u;
                if (alpha)
                    color = premultiplied(color, opacity[pos]);
                out.rgba[(height - 1 - y) * width + x] = color;
            }
        return true;
    }
};
struct Pictures {
    map<string, map<u32, string>> names;
    map<string, Plane> color, opacity;
    map<string, u32> widths;
    set<string> unavailable;
    static string key(const string &group, u32 id) { return group + "#" + to_string(id); }
    bool bind(const string &group, u32 id, Plane p, bool alpha = false) {
        auto ref = key(group, id);
        if (color.size() + opacity.size() >= 65536)
            return false;
        if (alpha)
            return opacity.emplace(ref, std::move(p)).second;
        return names[group].emplace(id, ref).second && color.emplace(ref, std::move(p)).second;
    }
    bool match() {
        // Verify masks before the first frame. Keep only their measured
        // geometry, leaving the decoded pixel storage to the texture cache.
        auto validate = [](Plane &p) {
            if (p.format == Plane::Gray || p.format == Plane::Bgr)
                return true;
            Bytes decoded;
            u32 w, h;
            if (!p.unpack(decoded, w, h))
                return false;
            p.w = w;
            p.h = h;
            return true;
        };
        u64 pixels = 0;
        for (auto &[name, item] : color) {
            if (!validate(item) || (pixels += u64(item.w) * item.h) > 512u * 1024 * 1024)
                return false;
        }
        for (auto &[name, mask] : opacity) {
            if (!validate(mask) || (pixels += u64(mask.w) * mask.h) > 512u * 1024 * 1024)
                return false;
            auto it = color.find(name);
            if (it != color.end() && (it->second.w != mask.w || it->second.h != mask.h))
                return false;
        }
        return true;
    }
    bool image(const string &name, Image &out) const {
        auto item = color.find(name);
        if (item == color.end())
            return false;
        auto matte = opacity.find(name);
        return item->second.image(out, matte == opacity.end() ? nullptr : &matte->second);
    }
    bool mount(string file, const string &path) {
        auto name = lower(file.substr(file.rfind('/') + 1));
        bool rgb = name.ends_with(".003");
        if (rgb)
            name.resize(name.size() - 4);
        if (name.size() <= 4)
            return false;
        auto end = name.data() + name.size();
        u32 number = 0;
        auto converted = from_chars(end - 4, end, number);
        if (converted.ec != errc{} || converted.ptr != end)
            return false;
        name.resize(name.size() - 4);
        bool packed = !rgb && name == "mask";
        bool gray = !rgb && name.ends_with("_m");
        bool alpha = gray || (!rgb && name.ends_with("_a"));
        if (!rgb && !packed && !alpha && !name.starts_with("m1-"))
            return false;
        if (alpha)
            name.resize(name.size() - 2);
        if (name.empty())
            return false;
        auto length = fileSize(path);
        if (length < 10 || length > UINT32_MAX)
            return false;
        array<u8, 8192> header{};
        auto n = u32(min<u64>(length, header.size()));
        if (ocha::runtime::readFileAt(path.c_str(), 0, header.data(), n) != int(n))
            return false;
        bool raw = rgb || gray;
        u32 start = le(header.data() + (raw ? 12 : 4)), stride = packed ? 8 : 16;
        if (start < stride || start > n || start % stride)
            return false;
        auto slots = start / stride;
        auto group = alpha ? name + "_alpha" : name;
        if (widths.contains(group) && widths.at(group) != slots)
            return false;
        widths[group] = slots;
        u32 offset = start;
        for (u32 i = 0; i < slots; ++i) {
            auto p = header.data() + stride * i;
            auto size = le(p), at = le(p + (raw ? 12 : 4));
            if (!size || at != offset || size > (32u << 20) || size > length - at)
                return false;
            u32 w = packed ? 0 : le(p + (raw ? 4 : 8)), h = packed ? 0 : le(p + (raw ? 8 : 12));
            if (!packed && !Plane::fits(w, h))
                return false;
            if (raw && size != h * ((w * (rgb ? 3 : 1) + 3) & ~3u))
                return false;
            auto format = rgb ? Plane::Bgr : gray ? Plane::Gray : Plane::Runs;
            if (!bind(name, number * slots + i + (packed ? 1 : 0), {{path, at, size}, w, h, format},
                      alpha))
                return false;
            offset += size;
        }
        return offset == length;
    }
};
} // namespace xuse
