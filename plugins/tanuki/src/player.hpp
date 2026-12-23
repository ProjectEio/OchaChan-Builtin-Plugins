#pragma once
#include "runtime/reader.hpp"
#include <charconv>
namespace tanuki {
using namespace ocha::playback;
// Tanuki's native loose scenario layout is datascn.tac/<scene>.csv.
// nel1391/BcsExtractor README and the CSV writer document quoted commas,
// CP932 and %text% with explicit backslash-n page line breaks.
struct Scenario : Resources {
    struct Page {
        string caption, speech;
    };
    vector<Page> pages;
    static bool record(string_view &data, vector<string> &fields) {
        for (;;) {
            if (fields.size() >= 128)
                return false;
            auto &field = fields.emplace_back();
            if (data.starts_with('"')) {
                data.remove_prefix(1);
                for (;;) {
                    auto end = data.find('"');
                    if (end == data.npos || field.size() + end > 4096)
                        return false;
                    field += data.substr(0, end);
                    data.remove_prefix(end + 1);
                    if (!data.starts_with('"'))
                        break;
                    field += '"';
                    data.remove_prefix(1);
                }
            } else {
                auto value = data.substr(0, data.find_first_of(",\r\n"));
                if (value.size() > 4096 || value.find('"') != data.npos)
                    return false;
                field = value;
                data.remove_prefix(value.size());
            }
            if (data.empty())
                return true;
            char sep = data.front();
            data.remove_prefix(1);
            if (sep == '\r') {
                if (!data.starts_with('\n'))
                    return false;
                data.remove_prefix(1);
                return true;
            }
            if (sep == '\n')
                return true;
            if (sep != ',')
                return false;
        }
    }
    bool parse(const Bytes &bytes) {
        if (bytes.empty())
            return false;
        string converted = utf8({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
        if (converted.find("\xef\xbf\xbd") != string::npos ||
            any_of(converted.begin(), converted.end(),
                   [](u8 c) { return c < 32 && c != '\n' && c != '\r'; }))
            return false;
        string_view input = converted;
        vector<string> head;
        if (!record(input, head))
            return false;
        int name = -1, text = -1, sequence = -1, voice = -1;
        for (size_t j = 0; j < head.size(); ++j) {
            auto &s = head[j];
            int *column = nullptr;
            if (s == "%name%")
                column = &name;
            else if (s == "%text%")
                column = &text;
            else if (s == "%seq%")
                column = &sequence;
            else if (s == "%voice%")
                column = &voice;
            else if (!s.empty())
                return false;
            else
                continue;
            if (*column != -1)
                return false;
            *column = int(j);
        }
        if (text < 0)
            return false;
        unsigned previous = 0;
        bool first = true;
        set<string> audio;
        u64 total = 0;
        while (!input.empty()) {
            vector<string> row;
            if (!record(input, row) || row.size() > head.size() || pages.size() >= 50000)
                return false;
            if (row.size() == 1 && row[0].empty())
                continue;
            row.resize(head.size());
            if (sequence >= 0) {
                unsigned index = 0;
                auto &number = row[sequence];
                auto end = number.data() + number.size();
                auto result = from_chars(number.data(), end, index);
                if (result.ec != errc{} || result.ptr != end || (!first && index <= previous))
                    return false;
                previous = index;
                first = false;
            }
            for (size_t j = 0; j < head.size(); j++)
                if (head[j].empty() && !row[j].empty())
                    return false;
            auto &body = row[text];
            auto begin = string_view(body);
            while (begin.starts_with(" ") || begin.starts_with("　"))
                begin.remove_prefix(begin[0] == ' ' ? 1 : 3);
            if (begin.starts_with("■"))
                continue;
            if (begin.empty()) {
                if ((name >= 0 && !row[name].empty()) || (voice >= 0 && !row[voice].empty()))
                    return false;
                continue;
            }
            string who = name < 0 ? "" : row[name];
            if (who.find_first_of("\\\r\n") != string::npos)
                return false;
            string caption;
            if (!who.empty())
                caption = who + "\n";
            for (size_t j = 0; j < body.size(); j++) {
                if (body[j] == '\\') {
                    if (++j == body.size() || body[j] != 'n')
                        return false;
                    caption += '\n';
                } else if (body[j] != '\r')
                    caption += body[j];
            }
            string track;
            if (voice >= 0 && !row[voice].empty()) {
                track = resourceName(row[voice]);
                if (!ocha_valid_path(track.c_str()) || !track.ends_with(".wav") ||
                    !files.contains(track))
                    return false;
                total += audio.contains(track) ? 0 : files.at(track).size;
                bool needed = audio.insert(track).second;
                track.resize(track.size() - 4);
                if (needed) {
                    Vorbis v;
                    Track t(v);
                    if (total > (128u << 20) || !t.open(*this, track, false) || !t.channels ||
                        t.wavSize % (2 * t.channels) || !t.refill())
                        return false;
                }
            }
            pages.push_back({std::move(caption), std::move(track)});
        }
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return !pages.empty();
    }
};
struct Player {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    bool ended = false;
    const Scenario *script = nullptr;
    bool step(int selected = -1) {
        if (selected != -1 || !script || ended)
            return false;
        if (mark.page >= script->pages.size()) {
            ended = true;
            return false;
        }
        const auto &page = script->pages[mark.page++];
        text = page.caption;
        scene.voice = page.speech;
        return true;
    }
    bool restore(const Scenario &s, const string &, const Bookmark &save) {
        if (save.count || !save.page || save.page > s.pages.size())
            return false;
        script = &s;
        mark.page = save.page - 1;
        return step();
    }
};
struct Runtime : Reader<Player, Scenario> {
    Runtime() : Reader("tanuki") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".csv"))
            return ocha_index_only(env, "Tanuki 暂不支持打包的 TAC 剧本");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        auto parent = lower(base);
        if (parent != "datascn.tac/" && !parent.ends_with("/datascn.tac/"))
            return OCHA_DECLINED;
        auto root = base.substr(0, base.size() - string_view("datascn.tac/").size());
        char file[1025];
        auto list = ocha_list_files(env, ".csv");
        while (ocha_next_path(&list, file, sizeof(file)) > 0)
            if (entry != file && string_view(file).starts_with(base))
                return ocha_index_only(env, "Tanuki 多张表需要项目定义和场景调度");
        auto audio = ocha_list_files(env, ".wav");
        while (ocha_next_path(&audio, file, sizeof(file)) > 0) {
            if (!string_view(file).starts_with(root))
                continue;
            if (!ocha_valid_path(file))
                return OCHA_API_ERROR;
            auto src = path + "/" + file;
            auto size = fileSize(src);
            if (size > UINT32_MAX || arc.files.size() >= 8192 ||
                !arc.files
                     .emplace(resourceName(string(file).substr(root.size())),
                              Entry{src, 0, u32(size)})
                     .second)
                return ocha_index_only(env, "Tanuki 语音重名或过大");
        }
        auto src = path + "/" + entry;
        auto size = fileSize(src);
        if (size > (8u << 20) || !arc.parse(Entry{src, 0, u32(size)}.read()))
            return ocha_index_only(env, "Tanuki 场景列、行序或语音不支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Tanuki CSV");
        return OCHA_READY;
    }
};
} // namespace tanuki
