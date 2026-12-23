#pragma once
#include "package.hpp"
#include "runtime/reader.hpp"

namespace advhd {
using namespace ocha::playback;
struct Target {
    string file;
    u32 offset = 0;
};
struct Action {
    u8 opcode = 0;
    string value;
    vector<Target> next;
    vector<string> labels;
    unsigned depth = 0, menus = 0;
};
struct Ws2 {
    const Bytes &data;
    size_t at = 0;
    bool valid = true;
    u32 integer(unsigned n) {
        if (n > data.size() - at) {
            valid = false;
            return 0;
        }
        u32 result = 0;
        for (unsigned i = 0; i < n; ++i)
            result |= u32(data[at++]) << (8 * i);
        return result;
    }
    string field() {
        size_t begin = at;
        while (at < data.size() && data[at])
            ++at;
        if (at == data.size() || at - begin > 8192) {
            valid = false;
            return {};
        }
        auto name = utf8(string_view((const char *)data.data() + begin, at - begin));
        ++at;
        if (name.find("\xef\xbf\xbd") != string::npos)
            valid = false;
        return name;
    }
    Target jump(const string &file, u32 op) {
        if (op == 2 || op == 6)
            return {file, integer(4)};
        if (op != 7) {
            valid = false;
            return {};
        }
        auto name = resourceName(field());
        if (name.empty() || !ocha_valid_path(name.c_str()))
            valid = false;
        if (!name.ends_with(".ws2"))
            name += ".ws2";
        return {name, 0};
    }
    bool instruction(const string &name, Action &out) {
        auto op = out.opcode = u8(integer(1));
        if (op == 0xff)
            return valid;
        if (op == 2 || op == 6 || op == 7)
            out.next.push_back(jump(name, op));
        else if (op == 15) {
            u32 count = integer(1);
            if (!count || count > 16)
                return false;
            for (u32 i = 0; i < count; ++i) {
                integer(2);
                string option = field();
                if (option.empty())
                    return false;
                out.labels.push_back(std::move(option));
                integer(3);
                out.next.push_back(jump(name, integer(1)));
            }
        } else {
            if (op == 0x14) {
                integer(4);
                field();
                auto raw = field();
                while (raw.ends_with("%K") || raw.ends_with("%P"))
                    raw.resize(raw.size() - 2);
                if (raw.empty())
                    return false;
                for (size_t i = 0; i < raw.size(); ++i) {
                    if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n') {
                        out.value += '\n';
                        ++i;
                    } else
                        out.value += raw[i];
                }
            } else if (op == 0x15) {
                out.value = field();
                for (auto prefix : {"%LC", "%LR", "%LF"})
                    if (out.value.starts_with(prefix))
                        out.value.erase(0, 3);
            } else if (op == 0x33) {
                field();
                out.value = resourceName(field());
                if (integer(2) || !(out.value.ends_with(".bmp") || out.value.ends_with(".png") ||
                                    out.value.ends_with(".jpg")))
                    return false;
            } else
                return false;
            out.next.push_back({name, u32(at)});
        }
        return valid;
    }
};

struct Book : Resources {
    using Address = pair<string, u32>;
    map<Address, Action> code;
    string error;
    bool openArchives(ocha_session env, const string &root, const string &selected) {
        const auto folder = selected.substr(0, selected.rfind('/') + 1);
        auto list = ocha_list_files(env, ".arc");
        bool script = false, chip = false;
        size_t seen = 0, items = 0;
        char name[1025];
        while (ocha_next_path(&list, name, sizeof(name)) > 0) {
            string rel = name;
            if (rel.substr(0, rel.rfind('/') + 1) != folder)
                continue;
            ocha::pack::MountedPack pack;
            if (++seen > 128 || !ocha_valid_path(name) ||
                !ocha::pack::mountArchive<ocha::pack::mountAdvHdArc>((root + "/" + rel).c_str(), pack) ||
                (items += pack.entries.size()) > 200000) {
                error = "无法读取 WillPlus ARC 目录 " + rel;
                return false;
            }
            if (lower(rel.substr(folder.size())) == "chip.arc") {
                if (chip) {
                    error = "存在多个 Chip.arc";
                    return false;
                }
                chip = true;
            }
            for (const auto &part : pack.entries) {
                auto key = resourceName(utf8(part.name));
                if (key.ends_with(".ws2")) {
                    if (rel != selected) {
                        error = "存在多个 WS2 剧本包";
                        return false;
                    }
                    script = true;
                } else if (!key.ends_with(".bmp") && !key.ends_with(".png") &&
                           !key.ends_with(".jpg"))
                    continue;
                if (key.find("\xef\xbf\xbd") != string::npos || !ocha_valid_path(key.c_str()) ||
                    !files.emplace(key, Entry{pack.path, u32(part.offset), u32(part.size)}).second) {
                    error = "资源名无效或重复 " + key;
                    return false;
                }
            }
        }
        if (chip && script)
            return true;
        error = "缺少 Chip.arc 或 WS2 剧本";
        return false;
    }
    bool decode(string &entry) {
        map<string, bool> roots;
        size_t bytes = 0;
        for (auto &[name, item] : files) {
            if (!name.ends_with(".ws2"))
                continue;
            bytes += item.size;
            if (bytes > (32u << 20) || roots.size() > 1024)
                return false;
            roots[name] = true;
        }
        set<string> checkedImages;
        for (auto &[name, isRoot] : roots) {
            auto data = read(name);
            if (data.empty())
                return false;
            fingerprint =
                (fingerprint ^ ocha::runtime::fnv1a(data.data(), u32(data.size()))) * 16777619u;
            Ws2 stream{data};
            while (stream.at < data.size()) {
                auto offset = u32(stream.at);
                Action &row = code[{name, offset}];
                if (code.size() > 100000 || !stream.instruction(name, row)) {
                    error = name + " +" + to_string(offset) + " 损坏或未支持的 WS2 指令 " +
                            to_string(row.opcode);
                    return false;
                }
                if (row.opcode == 0x33 && checkedImages.insert(row.value).second) {
                    Image decoded;
                    auto image = files.find(row.value);
                    bool valid = image != files.end();
                    if (valid && row.value.ends_with(".bmp"))
                        valid = loadBitmap(image->second.read(), decoded);
                    else if (valid) {
#ifdef __ANDROID__
                        valid = platformImage(image->second.read(), decoded);
#else
                        // The desktop test host has no platform image decoder.
                        valid = false;
#endif
                    }
                    if (!valid) {
                        error = "背景缺失、损坏或格式未支持 " + row.value;
                        return false;
                    }
                }
                for (auto &edge : row.next) {
                    if (!roots.count(edge.file)) {
                        error = "缺少脚本 " + edge.file;
                        return false;
                    }
                    if (edge.file != name)
                        roots[edge.file] = false;
                }
            }
        }
        entry.clear();
        for (auto &[key, root] : roots)
            if (root) {
                if (!entry.empty()) {
                    error = "WS2 含多个独立入口";
                    return false;
                }
                entry = key;
            }
        if (entry.empty())
            return false;
        // Backwards traversal proves every possible selection reaches FileEnd.
        // Also bounds replay length without enumerating every path in a diamond.
        map<Action *, vector<Action *>> incoming;
        map<Action *, size_t> pending;
        vector<Action *> ready;
        for (auto &[key, action] : code) {
            if (action.next.empty())
                ready.push_back(&action);
            pending[&action] = action.next.size();
            for (auto &target : action.next) {
                auto it = code.find({target.file, target.offset});
                if (it == code.end()) {
                    error = "WS2 跳转目标不在指令边界";
                    return false;
                }
                incoming[&it->second].push_back(&action);
            }
        }
        size_t checked = 0;
        while (!ready.empty()) {
            auto a = ready.back();
            ready.pop_back();
            ++checked;
            for (auto parent : incoming[a]) {
                parent->depth = max(parent->depth, a->depth + 1);
                parent->menus = max(parent->menus, a->menus + unsigned(parent->opcode == 15));
                if (parent->depth > 50000 || parent->menus > 256)
                    return false;
                if (!--pending[parent])
                    ready.push_back(parent);
            }
        }
        if (checked != code.size()) {
            error = "WS2 存在循环或缺少结束指令";
            return false;
        }
        return true;
    }
};
struct Machine {
    static constexpr int width = 1280, height = 720;
    const Book *book = nullptr;
    const Action *current = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string speaker, text;
    bool ended = false;
    const Action *resolve(const Target &dst) const {
        return &book->code.at({dst.file, dst.offset});
    }
    bool step(int answer = -1) {
        if (ended)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            current = resolve(current->next[answer]);
            choices.clear();
        } else if (answer != -1)
            return false;
        for (;;) {
            auto &action = *current;
            if (action.opcode == 0xff) {
                ended = true;
                return false;
            }
            if (action.opcode == 15) {
                for (auto &label : action.labels)
                    choices.push_back({label, int(choices.size())});
                ++mark.page;
                return true;
            }
            current = resolve(action.next.front());
            if (action.opcode == 0x15)
                speaker = action.value;
            else if (action.opcode == 0x33)
                scene.setBackground(action.value);
            else if (action.opcode == 0x14) {
                text = speaker.empty() ? action.value : speaker + "\n" + action.value;
                ++mark.page;
                return true;
            }
        }
    }
    bool restore(const Book &arc, const string &name, const Bookmark &saved) {
        if (!saved.page || saved.page > 50000 || saved.count > saved.answers.size() ||
            !arc.code.count({name, 0}))
            return false;
        book = &arc;
        current = &book->code.at({name, 0});
        while (mark.page < saved.page) {
            int pick = -1;
            if (!choices.empty()) {
                if (mark.count == saved.count)
                    return false;
                pick = saved.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == saved.count;
    }
};
struct Runtime : Reader<Machine, Book> {
    Runtime() : Reader("advhd") {}
    int onParse(ocha_session env) {
        stop();
        string archive = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(archive.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        if (!arc.openArchives(env, path, archive))
            return ocha_index_only(env, arc.error.c_str());
        if (!arc.decode(entry))
            return ocha_index_only(env, arc.error.empty() ? "需要有唯一入口的明文 WS2 V1 剧本"
                                                          : arc.error.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "WS2 未到达交互画面");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "AdvHD WS2");
        return OCHA_READY;
    }
};
} // namespace advhd
