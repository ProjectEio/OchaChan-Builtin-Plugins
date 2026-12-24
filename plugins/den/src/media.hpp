#pragma once
#include "archive.hpp"
#include "runtime/sound.hpp"

namespace den {
struct Rect {
    int x = 0, y = 0, r = 0, b = 0;
    int width() const { return r - x; }
    int height() const { return b - y; }
    bool inside(int w, int h) const {
        return x >= 0 && y >= 0 && r > x && b > y && r <= w && b <= h;
    }
};
struct Features {
    array<Rect, 3> parts{};
    int x = 0, y = 0, pattern = 0;
    bool present = false;
};
struct Picture {
    string key;
    int w = 0, h = 0;
    bool actor = false;
    Rect body;
    int pivotX = 0, pivotY = 0, startX = 0, startY = 0;
    Features eyes, mouth;
};
struct Offset {
    string pattern;
    int x, y;
    bool matches(string_view n) const {
        if (n.size() != pattern.size())
            return false;
        for (size_t i = 0; i < n.size(); i++)
            if (n[i] != pattern[i] && pattern[i] != 'x')
                return false;
        return true;
    }
};
struct Wave {
    u32 offset = 0, bytes = 0, rate = 0, channels = 0, bits = 0;
    bool parse(const Bytes &b) {
        if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || le(b.data() + 4) != b.size() - 8 ||
            memcmp(b.data() + 8, "WAVE", 4))
            return false;
        for (size_t p = 12; p < b.size();) {
            if (p + 8 > b.size())
                return false;
            auto h = b.data() + p;
            auto n = le(h + 4);
            if (n > b.size() - p - 8)
                return false;
            if (!memcmp(h, "fmt ", 4)) {
                if (rate || n < 16 || le16(h + 8) != 1)
                    return false;
                rate = le(h + 12);
                channels = le16(h + 10);
                bits = le16(h + 22);
                if (!channels || channels > 2 || rate < 8000 || rate > 192000 ||
                    (bits != 8 && bits != 16) || le16(h + 20) != channels * (bits / 8) ||
                    le(h + 16) != rate * channels * (bits / 8))
                    return false;
            } else if (!memcmp(h, "data", 4)) {
                if (!rate || !n || bytes || n % (channels * (bits / 8)))
                    return false;
                offset = u32(p + 8);
                bytes = n;
            }
            p += 8 + n + (n & 1);
            if (p > b.size())
                return false;
        }
        return bytes != 0;
    }
    bool prepare(Track &out, const Bytes &b, int plays) const {
        auto copies = unsigned(max(1, plays));
        if (copies > 100 || u64(bytes) * copies * (16 / bits) > 64u << 20)
            return false;
        out.loop = plays < 0;
        out.channels = channels;
        out.rate = rate;
        out.wav = 1;
        out.wavSize = bytes * copies * (16 / bits);
        out.data.resize(1 + out.wavSize);
        for (unsigned i = 0; i < copies; i++) {
            auto dst = out.data.data() + 1 + i * bytes * (16 / bits);
            if (bits == 16)
                memcpy(dst, b.data() + offset, bytes);
            else
                for (u32 j = 0; j < bytes; ++j)
                    dst[j * 2 + 1] = b[offset + j] ^ 128u;
        }
        return true;
    }
};

struct Media : Archive {
    map<string, string> images, sounds;
    struct Music {
        string key;
        int start, repeat;
    };
    map<int, Music> music;
    vector<Offset> offsets;
    map<string, Picture> pictures;
    set<string> checked;
    bool tables() {
        auto table = [&](string file, auto visit) {
            file = "system/" + file + ".txt";
            return !files.contains(file) ||
                   lines(file, [&](const string &s, unsigned) { return visit(s); });
        };
        for (string scope : {"", "local"}) {
            for (bool image : {true, false}) {
                auto &dest = image ? images : sounds;
                set<string> seen;
                if (!table(scope + (image ? "imagelist" : "soundlist"), [&](const string &s) {
                        auto w = words(s);
                        if (w.size() != 2 || !digits(w[0]) || !seen.insert(w[0]).second)
                            return false;
                        auto v = resourceName(w[1]);
                        if (!legal(v))
                            return false;
                        dest[w[0]] = v;
                        return true;
                    }))
                    return false;
            }
        }
        if (!table("bgmdata", [&](const string &s) {
                auto w = words(s, true);
                int id, repeat, start;
                if (w.size() != 5 || lower(w[0]) != "#data" || !decimal(w[1], id) ||
                    !decimal(w[2], repeat) || !decimal(w[3], start) || id < 0 || start < 0 ||
                    repeat < 0 || start > 3600000 || repeat > 3600000)
                    return false;
                string k = resourceName(w[4]);
                return legal(k) && music.emplace(id, Music{k, start, repeat}).second;
            }))
            return false;
        return table("offsetlist", [&](const string &s) {
            auto w = words(s, true);
            if (w.size() != 4 || lower(w[0]) != "#data" || w[1].size() != 10 ||
                w[1].front() != '"' || w[1].back() != '"')
                return false;
            auto pattern = lower(w[1].substr(1, 8));
            int x, y;
            if (pattern.find_first_not_of("0123456789x") != pattern.npos || !decimal(w[2], x) ||
                !decimal(w[3], y) || x < -8192 || x > 8192 || y < -8192 || y > 8192 ||
                offsets.size() >= 8192)
                return false;
            offsets.push_back({pattern, x, y});
            return true;
        });
    }
    // The file's first column is an ID. A literal path from a system
    // table has precedence over the numeric category encoding.
    string pictureKey(string n) const {
        if (auto it = images.find(n); it != images.end())
            return it->second;
        string stem;
        if (n.starts_with("bg") && digits(string_view(n).substr(2)))
            stem = "adv/bg/" + n;
        else if (digits(n) && n.size() == 7)
            stem = "adv/bg/bg" + n;
        else if (digits(n) && n.size() == 8 && n[0] == '9') {
            auto folder = n.substr(1, 2);
            stem = "adv/event/" + folder + "/" + folder + "_" + n.substr(3, 3) + "_" + n.substr(6);
        } else {
            if (n.starts_with('s'))
                n.erase(0, 1);
            if (!digits(n) || n.size() != 8)
                return {};
            return byName("std/s" + n + ".png");
        }
        bool png = files.contains(stem + ".png"), bmp = files.contains(stem + ".bmp");
        return png == bmp ? string{} : stem + (png ? ".png" : ".bmp");
    }
    bool portrait(Picture &pic) {
        auto name = pic.key.substr(pic.key.rfind('/') + 1);
        auto number = name.substr(1, name.size() - 5);
        bool body = false, pivot = false, filename = false;
        pic.actor = true;
        if (!lines(pic.key.substr(0, pic.key.size() - 4) + ".txt", [&](const string &s, unsigned) {
                auto w = words(s, true);
                if (w.size() < 2 || w.size() > 6)
                    return false;
                auto op = lower(w[0]);
                if (op == "#filename")
                    return filename = w.size() == 2 && lower(w[1]) == name;
                int n[5] = {};
                for (size_t i = 1; i < w.size(); ++i)
                    if (!decimal(w[i], n[i - 1]) || n[i - 1] < -8192 || n[i - 1] > 8192)
                        return false;
                if (op == "#std" && w.size() == 5) {
                    pic.body = {n[0], n[1], n[2], n[3]};
                    return body = pic.body.inside(pic.w, pic.h);
                }
                if (op == "#offset" && w.size() == 3) {
                    pic.pivotX = n[0];
                    pic.pivotY = n[1];
                    pivot = true;
                    return true;
                }
                if (op == "#drawmode" && w.size() == 2)
                    return n[0] == 0 || n[0] == 1;
                auto &feature = op.starts_with("#eye") ? pic.eyes : pic.mouth;
                if ((op == "#eye" || op == "#voice") && w.size() == 6 && n[0] >= 0 && n[0] <= 2) {
                    auto &r = feature.parts[n[0]];
                    r = {n[1], n[2], n[3], n[4]};
                    return r.inside(pic.w, pic.h);
                }
                if ((op == "#eyepos" || op == "#voicepos") && w.size() == 3) {
                    feature.x = n[0];
                    feature.y = n[1];
                    feature.present = true;
                    return true;
                }
                if ((op == "#eyepattern" || op == "#voicepattern") && w.size() == 2) {
                    feature.pattern = n[0];
                    return true;
                }
                return false;
            }))
            return false;
        if (!body || !pivot || !filename)
            return fail("立绘说明不完整 " + name);
        for (auto f : {&pic.eyes, &pic.mouth})
            if (f->present)
                for (auto r : f->parts)
                    if (!r.inside(pic.w, pic.h))
                        return fail("立绘差分不完整 " + name);
        pic.pivotX -= pic.body.x;
        pic.pivotY -= pic.body.y;
        pic.startX = 320;
        pic.startY = 480;
        for (auto &off : offsets)
            if (off.matches(number)) {
                pic.startY = off.y;
                // The table records a vertical adjustment and the floor.
                pic.startY += off.x;
                break;
            }
        return true;
    }
    const Picture *picture(const string &key) {
        if (auto it = pictures.find(key); it != pictures.end())
            return &it->second;
        Bitmap bitmapData;
        if (key.empty() || !bitmap(key, bitmapData)) {
            fail("缺少或损坏的图片 " + key);
            return nullptr;
        }
        Picture p;
        p.key = key;
        p.w = bitmapData.w;
        p.h = bitmapData.h;
        p.body = {0, 0, p.w, p.h};
        if (key.starts_with("std/") && !portrait(p))
            return nullptr;
        return &pictures.emplace(key, std::move(p)).first->second;
    }
    const Picture *image(const string &id) {
        auto file = pictureKey(id);
        if (file.empty()) {
            fail("无法定位图片 " + id);
            return nullptr;
        }
        return picture(file);
    }
    string soundId(string id) const {
        if (id.starts_with("se"))
            id.erase(0, 2);
        else if (id.starts_with("v"))
            id.erase(0, 1);
        auto it = sounds.find(id);
        return it == sounds.end() ? string{} : it->second;
    }
    string voiceId(const string &id) const { return byName("voice/v" + id + ".ogg"); }
    static bool ogg(const Bytes &b) {
        u32 seq = 0, serial = 0;
        bool ended = false;
        for (size_t i = 0; i < b.size();) {
            if (ended || b.size() - i < 27)
                return false;
            auto p = b.data() + i;
            if (memcmp(p, "OggS", 4) || p[4] || (p[5] & ~7) || le(p + 18) != seq++)
                return false;
            size_t off = 27 + p[26], n = 0;
            if (b.size() - i < off)
                return false;
            for (size_t j = 27; j < off; j++)
                n += p[j];
            if (n > b.size() - i - off)
                return false;
            if (!i) {
                serial = le(p + 14);
                auto q = p + off;
                if (!(p[5] & 2) || n < 30 || memcmp(q, "\x01vorbis", 7) || le(q + 7) || !q[11] ||
                    q[11] > 2 || le(q + 12) < 8000 || le(q + 12) > 192000)
                    return false;
            } else if (le(p + 14) != serial || (p[5] & 2))
                return false;
            ended = p[5] & 4;
            i += off + n;
        }
        return ended && seq >= 2;
    }
    bool audio(const string &key) {
        if (checked.contains(key))
            return true;
        if (key.empty() || !files.contains(key))
            return fail("缺少音频 " + key);
        auto bytes = read(key);
        if (!(key.ends_with(".ogg") ? ogg(bytes) : key.ends_with(".wav") && Wave{}.parse(bytes)))
            return fail("音频格式错误 " + key);
        checked.insert(key);
        return true;
    }
    bool openTrack(Track &t, const string &key, int plays) const {
        if (key.ends_with(".wav")) {
            auto data = read(key);
            Wave w;
            return w.parse(data) && w.prepare(t, data, plays);
        }
        auto it = files.find(key);
        if (it == files.end() || !key.ends_with(".ogg") || plays > 1)
            return false;
        Resources single;
        single.files.emplace(key, it->second);
        return t.open(single, key.substr(0, key.size() - 4), plays < 0);
    }
};
} // namespace den
