#pragma once
#include "runtime/reader.hpp"
#include <span>
namespace glib {
using namespace ocha::playback;
// Rune BCS/GMS. See nel1391/BcsExtractor FileFormat.md and Rune.md.
// Both streams have their own 4 KiB dictionary. Store bytes in the window
// before complementing GMS output, including overlapping back-references.
inline bool expand(span<const u8> in, u32 size, Bytes &out, bool gms) {
    if (!size || size > (16u << 20) || size > in.size() * 9)
        return false;
    array<u8, 4096> ring{};
    u32 write = 0xfee;
    out.reserve(size);
    auto put = [&](u8 b) {
        ring[write++ & 4095] = b;
        out.push_back(gms ? u8(~b) : b);
    };
    while (out.size() < size) {
        if (in.empty())
            return false;
        auto flags = in.front();
        in = in.subspan(1);
        for (unsigned bit = 1; bit <= 128 && out.size() < size; bit <<= 1) {
            if (flags & bit) {
                if (in.empty())
                    return false;
                put(in.front());
                in = in.subspan(1);
            } else {
                if (in.size() < 2)
                    return false;
                unsigned back = in[0] | ((in[1] & 240) << 4);
                unsigned count = 18 - (in[1] & 15);
                in = in.subspan(2);
                if (count > size - out.size())
                    return false;
                for (unsigned j = 0; j < count; ++j)
                    put(ring[(back + j) & 4095]);
            }
        }
    }
    return in.empty();
}
struct Table : Resources {
    struct Record {
        string speaker, body, voice;
    };
    vector<Record> rows;
    set<string> checked;
    u64 bytes = 0;
    bool validateVoice(string &s) {
        s = resourceName(s);
        if (!s.ends_with(".wav") || !ocha_valid_path(s.c_str()))
            return false;
        auto it = files.find(s);
        if (it == files.end())
            return false;
        s.resize(s.size() - 4);
        if (!checked.insert(s).second)
            return true;
        bytes += it->second.size;
        if (bytes > (128u << 20))
            return false;
        Vorbis lib;
        Track t(lib);
        return t.open(*this, s, false) && t.channels && t.wavSize % (2 * t.channels) == 0 &&
               t.refill();
    }
    bool parse(const Bytes &b) {
        if (b.size() < 25 || memcmp(b.data(), "BCS\0", 4))
            return false;
        u32 size = le(&b[4]), count = le(&b[8]), cells = le(&b[16]), group = le(&b[20]);
        if (count < 2 || count > 50000 || cells < count || cells > 1000000 ||
            8ull * (count + cells) + group != size || group <= 16)
            return false;
        Bytes table, pool;
        if (!expand(span(b).subspan(24), size, table, false))
            return false;
        auto start = size - group;
        if (memcmp(&table[start], "GMS", 3) ||
            !expand(span(table).subspan(start + 16), le(&table[start + 10]), pool, true))
            return false;
        enum Field { Blank, Sequence, Name, Text, Voice };
        vector<Field> schema;
        u32 cursor = 0, previous = 0;
        u64 limit = 16u << 20;
        for (u32 i = 0; i < count; i++) {
            auto pos = table.data() + 8 * i;
            auto n = le(pos);
            if (le(pos + 4) != cursor || !n || n > 128 || n > cells - cursor ||
                (i && n > schema.size()))
                return false;
            Record line;
            for (u32 j = 0; j < n; j++) {
                auto cell = table.data() + 8 * (count + cursor++);
                u32 kind = le(cell) & 3, v = le(cell + 4);
                string s;
                if (kind == 3) {
                    if (v >= pool.size() || (v && pool[v - 1]))
                        return false;
                    string_view data(reinterpret_cast<const char *>(&pool[v]), pool.size() - v);
                    auto len = data.find('\0');
                    if (len > 4096 || len > limit)
                        return false;
                    limit -= len;
                    s = utf8(data.substr(0, len));
                    if (s.find("\xef\xbf\xbd") != string::npos ||
                        s.find_first_of("\r\n\t") != string::npos)
                        return false;
                } else if (kind == 2 || (!kind && v))
                    return false;
                if (!i) {
                    if (kind && kind != 3)
                        return false;
                    if (s.ends_with('%'))
                        s.pop_back();
                    Field f = Blank;
                    if (s == "%name")
                        f = Name;
                    else if (s == "%text")
                        f = Text;
                    else if (s == "%voice")
                        f = Voice;
                    else if (s == "%seq")
                        f = Sequence;
                    else if (!s.empty())
                        return false;
                    if (f != Blank && std::find(schema.begin(), schema.end(), f) != schema.end())
                        return false;
                    schema.push_back(f);
                    continue;
                }
                if (schema[j] == Sequence) {
                    if (kind != 1 || (i > 1 && v <= previous))
                        return false;
                    previous = v;
                } else if (kind == 1)
                    return false;
                else if (schema[j] == Name)
                    line.speaker = std::move(s);
                else if (schema[j] == Text)
                    line.body = std::move(s);
                else if (schema[j] == Voice)
                    line.voice = std::move(s);
                else if (!s.empty())
                    return false;
            }
            if (!i) {
                if (std::find(schema.begin(), schema.end(), Text) == schema.end())
                    return false;
                continue;
            }
            auto view = string_view(line.body);
            while (view.starts_with(" ") || view.starts_with("　"))
                view.remove_prefix(view.front() == ' ' ? 1 : 3);
            if (view.starts_with("■"))
                continue;
            if (view.empty()) {
                if (!line.speaker.empty() || !line.voice.empty())
                    return false;
                continue;
            }
            if (!line.voice.empty() && !validateVoice(line.voice))
                return false;
            auto &s = line.body;
            for (size_t p = 0; (p = s.find('\\', p)) != string::npos; p++) {
                if (p + 1 == s.size() || s[p + 1] != 'n')
                    return false;
                s.replace(p, 2, "\n");
            }
            rows.push_back(std::move(line));
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return cursor == cells && !rows.empty();
    }
};
struct Playback {
    static constexpr int width = 800, height = 600;
    const Table *source = nullptr;
    Bookmark mark;
    Scene scene;
    string text;
    vector<Choice> choices;
    bool ended = false;
    bool step(int choice = -1) {
        if (!source || choice != -1 || ended)
            return false;
        if (mark.page == source->rows.size()) {
            ended = true;
            return false;
        }
        auto &line = source->rows[mark.page++];
        scene.voice = line.voice;
        text = line.speaker.empty() ? line.body : line.speaker + "\n" + line.body;
        return true;
    }
    bool restore(const Table &t, const string &, const Bookmark &s) {
        if (s.count || !s.page || s.page > t.rows.size())
            return false;
        mark.page = s.page - 1;
        source = &t;
        return step();
    }
};
struct Runtime : Reader<Playback, Table> {
    Runtime() : Reader("glib") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".bcs"))
            return ocha_index_only(env, "GLib 需要单个 BCS/GMS 场景，暂不执行 GML_ARC 包");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        char f[1025];
        auto list = ocha_list_files(env, ".bcs");
        while (ocha_next_path(&list, f, sizeof(f)) > 0) {
            if (entry != f && string_view(f).starts_with(base))
                return ocha_index_only(env, "GLib 多个 BCS 场景需要主控剧本");
        }
        auto audio = ocha_list_files(env, ".wav");
        while (ocha_next_path(&audio, f, sizeof(f)) > 0) {
            if (!string_view(f).starts_with(base))
                continue;
            if (!ocha_valid_path(f))
                return OCHA_API_ERROR;
            string source = path + "/" + f;
            auto size = fileSize(source);
            if (arc.files.size() >= 8192 || size > UINT32_MAX ||
                !arc.files
                     .emplace(resourceName(string(f).substr(base.size())),
                              Entry{source, 0, u32(size)})
                     .second)
                return ocha_index_only(env, "GLib 音频重名或过大");
        }
        string source = path + "/" + entry;
        auto n = fileSize(source);
        if (n > 16u << 20 || !arc.parse(Entry{source, 0, u32(n)}.read()))
            return ocha_index_only(env, "GLib BCS/GMS 压缩流、场景列、行序或语音不受支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "GLib BCS/GMS");
        return OCHA_READY;
    }
};
} // namespace glib
