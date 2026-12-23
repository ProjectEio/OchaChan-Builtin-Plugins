#pragma once
#include "runtime/stage.hpp"
#include "runtime/sound.hpp"

namespace film {
using namespace ocha::playback;
// FILMEngine ORS, documented in DaysVita/crates/days-script. The last field
// of MM:SS:FF is a 24 Hz frame index. A semicolon inside dialogue is literal.
inline bool frame(string_view time, u32 &out) {
    if (time.size() != 8 || time[2] != ':' || time[5] != ':')
        return false;
    auto pair = [&](int p) {
        int a = time[p] - '0', b = time[p + 1] - '0';
        return a < 0 || b < 0 || a > 9 || b > 9 ? 100 : a * 10 + b;
    };
    int m = pair(0), s = pair(3), f = pair(6);
    if (m >= 100 || s >= 60 || f >= 24)
        return false;
    out = u32((60 * m + s) * 24 + f);
    return true;
}
inline string decode(const Bytes &bytes) {
    string result;
    if (bytes.size() < 3)
        return {};
    if (le16(bytes.data()) == 0xfeff) {
        if (bytes.size() % 2)
            return {};
        for (size_t i = 2; i < bytes.size(); i += 2) {
            u32 c = le16(&bytes[i]);
            if (!c)
                return {};
            if (c >= 0xd800 && c <= 0xdbff) {
                if (i + 4 > bytes.size())
                    return {};
                u32 d = le16(&bytes[i + 2]);
                if (d < 0xdc00 || d >= 0xe000)
                    return {};
                i += 2;
                c = 0x10000 + (c - 0xd800) * 1024 + d - 0xdc00;
            } else if (c >= 0xdc00 && c <= 0xdfff)
                return {};
            if (c < 128) {
                result += char(c);
                continue;
            }
            if (c >= 65536) {
                result += char(240 | (c >> 18));
                result += char(128 | ((c >> 12) & 63));
            } else if (c >= 2048)
                result += char(224 | (c >> 12));
            else
                result += char(192 | (c >> 6));
            if (c >= 2048)
                result += char(128 | ((c >> 6) & 63));
            result += char(128 | (c & 63));
        }
    } else {
        string_view src(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (src.starts_with("\xef\xbb\xbf"))
            src.remove_prefix(3);
        for (size_t i = 0; i < src.size();) {
            auto c = u8(src[i++]);
            if (!c)
                return {};
            if (c < 128)
                continue;
            if (c < 194 || c > 244)
                return {};
            int trail = c < 224 ? 1 : c < 240 ? 2 : 3;
            if (i + trail > src.size())
                return {};
            auto d = u8(src[i]);
            if ((c == 224 && d < 160) || (c == 237 && d >= 160) || (c == 240 && d < 144) ||
                (c == 244 && d >= 144))
                return {};
            while (trail--)
                if ((u8(src[i++]) & 192) != 128)
                    return {};
        }
        result = string(src);
    }
    return result;
}
struct Cue {
    u32 first, last;
    string value;
    bool white = false, in = false;
};
struct Timeline : Resources {
    enum Lane { Lines, Background, Fade, Voice, Music, SoundEffect, Total };
    array<vector<Cue>, Total> lanes;
    u32 end = 0, skip = 0;
    u64 loaded = 0;
    set<string> checked;
    string reason;
    const Cue *at(Lane lane, u32 frameNo) const {
        const auto &track = lanes[lane];
        auto it = upper_bound(track.begin(), track.end(), frameNo,
                              [](u32 n, const Cue &item) { return n < item.first; });
        if (it == track.begin())
            return nullptr;
        --it;
        return frameNo < it->last ? &*it : nullptr;
    }
    bool resource(Cue &cue, bool image) {
        auto &path = cue.value;
        path = resourceName(path);
        if (path.empty() || !ocha_valid_path(path.c_str()))
            return false;
        if (image && !path.ends_with(".png") && !path.ends_with(".bmp"))
            path += ".png";
        if (!image) {
            if (path.ends_with(".wav"))
                path.resize(path.size() - 4);
            else if (path.ends_with(".ogg"))
                return false;
        }
        auto key = image ? path : path + ".wav";
        if (!files.contains(key))
            return false;
        if (!checked.insert(key).second)
            return true;
        loaded += files.at(key).size;
        if (loaded > 256u << 20)
            return false;
        if (image) {
            Image img;
            if (!loadImage(*this, key, img))
                return false;
            loaded += img.rgba.size() * 4;
            return true;
        }
        Vorbis lib;
        Track track(lib);
        return track.open(*this, path, false) && track.channels &&
               !(track.wavSize % (2 * track.channels)) && track.refill();
    }
    bool statement(string s) {
        if (!s.starts_with('[') || !s.ends_with(';'))
            return false;
        auto split = s.find("]=");
        if (split == string::npos)
            return false;
        string name = s.substr(1, split - 1);
        s.pop_back();
        vector<string> args;
        for (size_t i = split + 2;;) {
            auto tab = s.find('\t', i);
            if (args.size() >= 6)
                return false;
            args.push_back(s.substr(i, tab - i));
            if (tab == string::npos)
                break;
            i = tab + 1;
        }
        Cue c{};
        if (!frame(args.front(), c.first))
            return false;
        if (name == "SkipFRAME" || name == "Next") {
            auto &dest = name == "Next" ? end : skip;
            if (args.size() != 1 || dest || !c.first)
                return false;
            dest = c.first;
            return true;
        }
        if (!frame(args.back(), c.last) || c.last <= c.first)
            return false;
        Lane lane;
        if (name == "PrintText" && args.size() == 4 && !args[2].empty()) {
            lane = Lines;
            if (!args[1].empty())
                c.value = args[1] + "\n";
            for (size_t i = 0; i < args[2].size(); ++i) {
                if (args[2][i] == '\\' && i + 1 < args[2].size() && args[2][i + 1] == 'n') {
                    ++i;
                    c.value += '\n';
                } else
                    c.value += args[2][i];
            }
        } else if (name == "CreateBG" && args.size() == 4 && args[1] == "BGS") {
            lane = Background;
            c.value = args[2];
            if (!resource(c, true))
                return false;
        } else if ((name == "BlackFade" || name == "WhiteFade") && args.size() == 3 &&
                   (args[1] == "IN" || args[1] == "OUT")) {
            lane = Fade;
            c.white = name == "WhiteFade";
            c.in = args[1] == "IN";
        } else if (name == "PlayVoice" && args.size() == 5 &&
                   (args[2] == "0" || args[2] == "1" || args[2].empty())) {
            lane = Voice;
            c.value = args[1];
            if (!resource(c, false))
                return false;
        } else if (name == "PlayBgm" && args.size() == 3) {
            lane = Music;
            c.value = args[1];
            if (!resource(c, false))
                return false;
        } else if (name == "PlaySe" && args.size() == 4 && args[1] == "0") {
            lane = SoundEffect;
            c.value = args[2];
            if (!resource(c, false))
                return false;
        } else
            return false;
        lanes[lane].push_back(std::move(c));
        return true;
    }
    bool parse(const Bytes &data) {
        string src = decode(data);
        unsigned row = 0;
        for (size_t p = 0; p < src.size();) {
            auto e = src.find('\n', p);
            if (e == string::npos)
                e = src.size();
            if (e - p > 8192 || ++row > 50000)
                return false;
            string s = src.substr(p, e - p);
            p = e + 1;
            s.erase(0, s.find_first_not_of(" \t\r"));
            if (s.empty() || s.starts_with('#'))
                continue;
            s.resize(s.find_last_not_of(" \t\r") + 1);
            if (!statement(s)) {
                reason = "ORS 指令、时间码或资源不支持，第 " + to_string(row) + " 行";
                return false;
            }
        }
        if (!end || (skip && skip != end) || lanes[Lines].empty())
            return false;
        for (auto &track : lanes) {
            sort(track.begin(), track.end(), [](auto &a, auto &b) { return a.first < b.first; });
            u32 previous = 0;
            for (auto &cue : track) {
                if (cue.first < previous || cue.last > end)
                    return false;
                previous = cue.last;
            }
        }
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return true;
    }
};
} // namespace film
