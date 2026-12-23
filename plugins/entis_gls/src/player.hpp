#pragma once
#include "package.hpp"
#include "archive_resources.hpp"
#include "runtime/reader.hpp"
#include <charconv>

namespace entis_gls {
using namespace ocha::playback;
struct Source : Resources {
    string xml;
    bool append(string &out, u32 ch) const {
        if ((ch < 32 && ch != 9 && ch != 10 && ch != 13) || ch == 0xfffe || ch == 0xffff ||
            ch > 0x10ffff || (ch >= 0xd800 && ch <= 0xdfff))
            return false;
        if (ch < 128)
            out += char(ch);
        else {
            if (ch < 2048)
                out += char(192 | (ch >> 6));
            else {
                if (ch < 65536)
                    out += char(224 | (ch >> 12));
                else {
                    out += char(240 | (ch >> 18));
                    out += char(128 | ((ch >> 12) & 63));
                }
                out += char(128 | ((ch >> 6) & 63));
            }
            out += char(128 | (ch & 63));
        }
        return true;
    }
    bool decode(const Bytes &raw) {
        if (raw.size() < 8)
            return false;
        fingerprint = ocha::runtime::fnv1a(raw.data(), u32(raw.size()));
        auto bom = le16(raw.data());
        if (bom != 0xfeff && bom != 0xfffe) {
            if (memchr(raw.data(), 0, raw.size()))
                return false;
            xml.assign((const char *)raw.data(), raw.size());
            if (xml.starts_with("\xef\xbb\xbf"))
                xml.erase(0, 3);
            return true;
        }
        if (raw.size() % 2)
            return false;
        auto word = [&](size_t i) -> u32 {
            return bom == 0xfeff ? le16(raw.data() + i) : u32(raw[i]) * 256 + raw[i + 1];
        };
        for (size_t i = 2; i < raw.size(); i += 2) {
            u32 ch = word(i);
            if (ch >= 0xd800 && ch < 0xdc00) {
                i += 2;
                if (i >= raw.size())
                    return false;
                auto lo = word(i);
                if (lo < 0xdc00 || lo >= 0xe000)
                    return false;
                ch = 65536 + ((ch - 0xd800) << 10) + (lo - 0xdc00);
            }
            if (!append(xml, ch))
                return false;
        }
        return true;
    }
};

// A non-recursive reader for the xscript/code/msg grammar. Never expand
// external entities or skip arbitrary nodes in the executable section.
struct Parser {
    const Source *source = nullptr;
    string_view rest;
    bool take(string_view s) {
        if (!rest.starts_with(s))
            return false;
        rest.remove_prefix(s.size());
        return true;
    }
    void space() {
        while (!rest.empty() &&
               (rest[0] == ' ' || rest[0] == '\t' || rest[0] == '\r' || rest[0] == '\n'))
            rest.remove_prefix(1);
    }
    bool gap() {
        space();
        while (take("<!--")) {
            auto end = rest.find("--");
            if (end == rest.npos)
                return false;
            rest.remove_prefix(end);
            if (!take("-->"))
                return false;
            space();
        }
        return true;
    }
    bool attribute(string &out) {
        space();
        if (!take("="))
            return false;
        space();
        if (rest.empty() || (rest.front() != 39 && rest.front() != 34))
            return false;
        auto quote = rest.front();
        rest.remove_prefix(1);
        while (!rest.empty() && rest.front() != quote) {
            if (out.size() >= 8192 || rest[0] == '<')
                return false;
            if (take("&")) {
                auto len = rest.find(';');
                if (len == rest.npos || len > 12)
                    return false;
                auto entity = rest.substr(0, len);
                rest.remove_prefix(len + 1);
                if (entity == "amp")
                    out += '&';
                else if (entity == "lt")
                    out += '<';
                else if (entity == "gt")
                    out += '>';
                else if (entity == "quot")
                    out += '"';
                else if (entity == "apos")
                    out += char(39);
                else if (entity.starts_with("#")) {
                    int base = entity.starts_with("#x") ? 16 : 10;
                    entity.remove_prefix(base == 16 ? 2 : 1);
                    u32 ch = 0;
                    auto [end, err] =
                        from_chars(entity.data(), entity.data() + entity.size(), ch, base);
                    if (err != errc() || end != entity.data() + entity.size() ||
                        !source->append(out, ch))
                        return false;
                } else
                    return false;
            } else {
                out += rest.front();
                rest.remove_prefix(1);
            }
        }
        if (rest.empty())
            return false;
        rest.remove_prefix(1);
        return true;
    }
    using Attributes = map<string, string>;
    bool tag(string &name, Attributes &attrs) {
        if (!take("<"))
            return false;
        auto element = [&](string &value) {
            size_t len = rest.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789-.");
            if (!len || len == rest.npos || len > 64)
                return false;
            value = string(rest.substr(0, len));
            rest.remove_prefix(len);
            return true;
        };
        if (!element(name))
            return false;
        for (;;) {
            auto before = rest.size();
            space();
            if (take("/>"))
                return true;
            if (take(">"))
                return gap() && take("</" + name + ">");
            if (before == rest.size() || attrs.size() >= 32)
                return false;
            string key, value;
            if (!element(key) || !attribute(value) || !attrs.emplace(key, value).second)
                return false;
        }
    }
    bool start() {
        space();
        if (take("<?xml ")) {
            auto end = rest.find("?>");
            if (end == rest.npos || end > 512)
                return false;
            rest.remove_prefix(end + 2);
        }
        if (!gap() || !take("<xscript>") || !gap())
            return false;
        if (rest.starts_with("<debug ")) {
            string name;
            Attributes attrs;
            if (!tag(name, attrs) || name != "debug" || !gap())
                return false;
        }
        return take("<code>");
    }
};
struct Project : Resources {
    struct Op {
        string name, arg, label, voice;
        u32 time = 0;
    };
    struct Unit {
        map<string, size_t> labels;
        vector<Op> ops;
    };
    map<string, Unit> units;
    size_t bytes = 0, count = 0;
    string issue;
    bool compile(const string &file, unsigned depth = 0) {
        if (units.count(file))
            return true;
        if (depth > 48 || units.size() > 512 || !ocha_valid_path(file.c_str()))
            return false;
        auto data = read(file, 8u << 20);
        bytes += data.size();
        Source source;
        if (bytes > 16u << 20 || !source.decode(data))
            return false;
        fingerprint = (fingerprint ^ source.fingerprint) * 16777619u;
        auto &unit = units[file];
        Parser in{&source, source.xml};
        if (!in.start())
            return false;
        auto base = file.substr(0, file.rfind('/') + 1);
        while (in.gap()) {
            if (in.take("</code>")) {
                if (!in.gap() || !in.take("</xscript>") || !in.gap() || !in.rest.empty())
                    return false;
                for (auto &op : unit.ops) {
                    if (op.name == "call" && !compile(op.arg, depth + 1))
                        return false;
                    if (!op.label.empty()) {
                        auto &target = op.name == "call" ? units.at(op.arg) : unit;
                        if (!target.labels.count(op.label))
                            return false;
                    }
                }
                return true;
            }
            Op op;
            Parser::Attributes attrs;
            if (++count > 60000 || !in.tag(op.name, attrs))
                return false;
            auto attr = [&](const string &key) {
                auto i = attrs.find(key);
                if (i == attrs.end())
                    return string{};
                auto s = std::move(i->second);
                attrs.erase(i);
                return s;
            };
            attr("l"); // editor line metadata
            if (op.name == "msg") {
                auto speaker = attr("name");
                op.arg = attr("text");
                if (op.arg.empty())
                    return false;
                if (!speaker.empty())
                    op.arg = speaker + "\n" + op.arg;
                for (auto key : {"frame_id", "char_id"}) {
                    auto id = attr(key);
                    if (!id.empty() && id != "-1")
                        return false;
                }
                auto voice = resourceName(attr("voices"));
                if (!voice.empty()) {
                    if (!(voice.ends_with(".wav") || voice.ends_with(".ogg")) ||
                        !files.count(base + voice))
                        return false;
                    op.voice = base + voice;
                }
            } else if (op.name == "description")
                attr("text");
            else if (op.name == "label") {
                auto label = attr("id");
                if (label.empty() || !unit.labels.emplace(label, unit.ops.size()).second)
                    return false;
            } else if (op.name == "call") {
                auto ref = attr("target");
                auto at = ref.find('@');
                if (at != string::npos) {
                    op.label = ref.substr(at + 1);
                    ref.resize(at);
                }
                if (!ocha_valid_path(ref.c_str()))
                    return false;
                op.arg = resourceName(base + ref + ".srcxml");
            } else if (op.name == "goto") {
                op.label = attr("label");
                if (op.label.empty() || !attr("cond").empty())
                    return false;
            } else if (op.name == "return") {
                if (!attr("value").empty())
                    return false;
            } else if (op.name == "bg" || op.name == "ev") {
                auto image = resourceName(attr("src"));
                if (!ocha_valid_path(image.c_str()) ||
                    !(image.ends_with(".bmp") || image.ends_with(".jpg") ||
                      image.ends_with(".png")))
                    return false;
                op.arg = base + image;
                if (!files.count(op.arg))
                    return false;
                auto time = attr("time");
                if (!time.empty()) {
                    auto [end, err] = from_chars(time.data(), time.data() + time.size(), op.time);
                    if (err != errc() || end != time.data() + time.size() || op.time > 60000)
                        return false;
                }
            } else {
                issue = file + " 未支持的 xscript 命令 " + op.name;
                return false;
            }
            if (!attrs.empty())
                return false;
            unit.ops.push_back(std::move(op));
        }
        return false;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    const Project *project = nullptr;
    struct Position {
        const Project::Unit *unit;
        size_t index;
    };
    vector<Position> stack;
    u32 work = 0;
    bool step(int answer = -1) {
        if (answer != -1 || ended)
            return false;
        scene.fadeMs = 0;
        scene.voice.clear();
        while (!stack.empty()) {
            if (++work > 200000 || stack.size() > 64)
                return false;
            auto &cur = stack.back();
            if (cur.index == cur.unit->ops.size()) {
                stack.pop_back();
                continue;
            }
            auto &op = cur.unit->ops[cur.index++];
            if (op.name == "msg") {
                if (mark.page >= 50000)
                    return false;
                text = op.arg;
                scene.voice = op.voice;
                ++mark.page;
                return true;
            }
            if (op.name == "call") {
                auto &next = project->units.at(op.arg);
                stack.push_back({&next, op.label.empty() ? 0 : next.labels.at(op.label)});
            } else if (op.name == "return")
                stack.pop_back();
            else if (op.name == "goto")
                cur.index = cur.unit->labels.at(op.label);
            else if (op.name == "bg" || op.name == "ev") {
                scene.setBackground(op.arg);
                scene.fadeMs = op.time;
            }
        }
        ended = true;
        return false;
    }
    bool restore(const Project &arc, const string &entry, const Bookmark &saved) {
        if (saved.count || !saved.page || saved.page > 50000 || !arc.units.count(entry))
            return false;
        project = &arc;
        stack.push_back({&arc.units.at(entry), 0});
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Project> {
    Runtime() : Reader("entis_gls") {}
    int onParse(ocha_session env) {
        stop();
        string name = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(name.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        if (lower(name).ends_with(".srcxml")) {
            auto root = name.substr(0, name.rfind('/') + 1);
            for (auto ext : {".srcxml", ".bmp", ".png", ".jpg", ".ogg", ".wav"}) {
                auto list = ocha_list_files(env, ext);
                char file[1025];
                while (ocha_next_path(&list, file, sizeof(file)) > 0)
                    if (ocha_valid_path(file) && string_view(file).starts_with(root))
                        registerLooseAsset(arc, file + root.size(), path + "/" + file);
            }
        } else if (!readArchiveResources<ocha::pack::mountEntisNoa>(arc, path + "/" + name))
            return ocha_index_only(env, "NOA 目录无效或不支持");
        entry.clear();
        size_t scenes = 0;
        for (auto &[key, data] : arc.files)
            if (key.ends_with(".srcxml")) {
                ++scenes;
                entry = key;
            }
        if (scenes > 1) {
            if (!arc.files.count("main.srcxml"))
                return ocha_index_only(env, "有多个场景，缺少 main.srcxml");
            entry = "main.srcxml";
        }
        if (entry.empty() || !arc.compile(entry))
            return ocha_index_only(env, arc.issue.empty() ? "SRCXML 文件、参数或跳转目标无效"
                                                          : arc.issue.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "无法执行首个 xscript 消息");
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, "xscript 调用或执行量超限");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Entis GLS xscript");
        return OCHA_READY;
    }
};
} // namespace entis_gls
