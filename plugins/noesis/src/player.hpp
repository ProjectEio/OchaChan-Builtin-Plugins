#pragma once
#include "runtime/reader.hpp"

namespace noesis {
using namespace ocha::playback;
struct Instruction {
    u8 op;
    u32 next = 0, arg = 0, value = 0, target = 0;
    string data;
    vector<pair<string, u32>> options;
};
struct Script : Resources {
    using Code = map<u32, Instruction>;
    map<string, Code> modules;
    string error;
    u32 total = 0;
    size_t bytes = 0;
    bool field(const Bytes &data, size_t &p, size_t n, string &value) {
        if (n > 255 || n > data.size() - p)
            return false;
        string_view raw((const char *)data.data() + p, n);
        p += n;
        while (!raw.empty() && !raw.back())
            raw.remove_suffix(1);
        if (n - raw.size() > 4 || raw.find('\0') != raw.npos)
            return false;
        value = utf8(raw);
        if (value.find("\xef\xbf\xbd") != string::npos || value.find('<') != string::npos)
            return false;
        size_t pos = 0;
        while ((pos = value.find("＄", pos)) != string::npos)
            value.replace(pos++, 3, "\n");
        return true;
    }
    // IGScript encodes the fixed size separately from any trailing string.
    // A selection is a single operation. Its interior is not a jump target.
    bool compile(const string &entry) {
        set<string> pending{entry};
        while (!pending.empty()) {
            auto file = *pending.begin();
            pending.erase(pending.begin());
            if (modules.contains(file))
                continue;
            auto b = read(file, 8u << 20);
            bytes += b.size();
            if (b.empty() || bytes > 32u << 20 || modules.size() >= 256) {
                error = "IGScript 文件缺失或过大 " + file;
                return false;
            }
            auto &code = modules[file];
            fingerprint = (fingerprint ^ ocha::runtime::fnv1a(b.data(), u32(b.size()))) * 16777619u;
            for (size_t p = 0; p < b.size();) {
                error = file + " +" + to_string(p) + " 指令或参数未支持";
                if (++total > 100000 || b.size() - p < 4)
                    return false;
                auto &ins = code[u32(p)];
                auto ptr = b.data() + p;
                ins.op = ptr[0];
                auto size = ptr[1];
                if (size < 4 || size > b.size() - p)
                    return false;
                p += size;
                ins.arg = le16(ptr + 2);
                switch (ins.op) {
                case 0:
                case 2:
                    if (size != 4 || ptr[2] || !field(b, p, ptr[3], ins.data) || ins.data.empty())
                        return false;
                    if (ins.op == 2) {
                        ins.data = resourceName(ins.data);
                        if (!ins.data.ends_with(".s") || !ocha_valid_path(ins.data.c_str()))
                            return false;
                        pending.insert(ins.data);
                    }
                    break;
                case 1:
                case 0x4c:
                    if (size != 4 || ins.arg)
                        return false;
                    break;
                case 0x54:
                    if (size != 4 || ins.arg > 2)
                        return false;
                    break;
                case 4:
                case 5:
                case 0x0c:
                case 0x0d:
                    if (size != 8 || (ins.op >= 0x0c && ins.arg))
                        return false;
                    ins.value = le(ptr + 4);
                    if (ins.op == 0x0d)
                        ins.target = ins.value;
                    break;
                case 6:
                    if (size != 16 || ins.arg || le16(ptr + 6))
                        return false;
                    ins.arg = le16(ptr + 4);
                    ins.value = le(ptr + 8);
                    ins.target = le(ptr + 12);
                    break;
                case 0x1c:
                    if (size != 4 || ins.arg)
                        return false;
                    while (b.size() - p >= 8 && b[p] == 0x1d) {
                        if (b[p + 1] != 8 || ins.options.size() >= 12)
                            return false;
                        auto n = le16(b.data() + p + 2);
                        auto dest = le(b.data() + p + 4);
                        p += 8;
                        string label;
                        if (!field(b, p, n, label) || label.empty())
                            return false;
                        ins.options.emplace_back(std::move(label), dest);
                    }
                    if (ins.options.empty() || b.size() - p < 4 || le(b.data() + p) != 0x041b)
                        return false;
                    p += 4;
                    break;
                default:
                    return false;
                }
                ins.next = u32(p);
            }
            for (auto &[addr, ins] : code) {
                error = file + " +" + to_string(addr) + " 跳转地址无效";
                if ((ins.op == 6 || ins.op == 0x0d) && !code.contains(ins.target))
                    return false;
                for (auto &[label, target] : ins.options)
                    if (!code.contains(target))
                        return false;
            }
        }
        error.clear();
        return true;
    }
};
struct Machine {
    static constexpr int width = 1280, height = 720;
    const Script *game = nullptr;
    const Script::Code *code = nullptr;
    Scene scene;
    Bookmark mark;
    string text, pending;
    vector<Choice> choices;
    map<u32, u32> vars;
    u32 pc = 0, budget = 500000, storage = 32u << 20;
    bool ended = false;

    bool step(int answer = -1) {
        if (ended || !code || mark.page >= 50000)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= 32)
                return false;
            mark.answers[mark.count++] = u8(answer);
            pc = code->at(pc).options[answer].second;
            choices.clear();
        } else if (answer != -1)
            return false;
        while (budget && code->contains(pc)) {
            --budget;
            auto &i = code->at(pc);
            if (i.op == 0x1c) {
                if (!pending.empty())
                    return false;
                for (auto &option : i.options)
                    choices.push_back({option.first, int(choices.size())});
                ++mark.page;
                return true;
            }
            pc = i.next;
            switch (i.op) {
            case 0:
                if (i.data.size() > storage)
                    return false;
                storage -= u32(i.data.size());
                if (i.data.starts_with("＃")) {
                    if (!pending.empty())
                        return false;
                    pending = i.data.substr(3) + "\n";
                } else
                    pending += i.data;
                if (pending.size() > 8192)
                    return false;
                break;
            case 1:
                ended = pending.empty();
                return false;
            case 2:
                if (!pending.empty())
                    return false;
                code = &game->modules.at(i.data);
                pc = 0;
                break;
            case 4:
            case 5:
                if (vars.size() >= 4096)
                    return false;
                vars[i.arg] = i.op == 4 ? i.value : vars[i.arg] + i.value;
                break;
            case 6:
                if (!vars.contains(i.arg))
                    return false;
                if (vars.at(i.arg) == i.value)
                    pc = i.target;
                break;
            case 0x0c:
                break; // dialogue serial number
            case 0x0d:
                pc = i.target;
                break;
            case 0x4c:
                if (!pending.empty())
                    return false;
                text.clear();
                break;
            case 0x54:
                if (pending.empty())
                    return false;
                text.clear();
                text.swap(pending);
                ++mark.page;
                return true;
            default:
                return false;
            }
        }
        return false;
    }
    bool restore(const Script &s, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.page > 50000 || saved.count > 32)
            return false;
        game = &s;
        code = &s.modules.at(entry);
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : int(saved.answers[mark.count])))
                return false;
        }
        return mark.count == saved.count;
    }
    bool check(u32 &remaining, u32 &bytes, int pick = -1) {
        for (;;) {
            budget = remaining;
            storage = bytes;
            bool stopped = step(pick);
            remaining = budget;
            bytes = storage;
            if (!stopped)
                return ended;
            if (!choices.empty()) {
                for (size_t i = 0; i < choices.size(); ++i) {
                    Machine child = *this;
                    if (!child.check(remaining, bytes, int(i)))
                        return false;
                }
                return true;
            }
            pick = -1;
        }
    }
};
struct Runtime : Reader<Machine, Script> {
    Runtime() : Reader("noesis") {}
    int onParse(ocha_session env) {
        stop();
        string boot = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(boot.c_str()) || !lower(boot).ends_with(".s"))
            return ocha_index_only(env, "需要独立的 IGScript start.s，暂不支持 IGA0 包");
        path = ocha_data_dir(env);
        auto base = boot.substr(0, boot.rfind('/') + 1);
        entry = resourceName(boot.substr(base.size()));
        auto list = ocha_list_files(env, ".s");
        char item[1025];
        while (ocha_next_path(&list, item, sizeof(item)) > 0) {
            if (!ocha_valid_path(item) || !string_view(item).starts_with(base))
                continue;
            string full = path + "/" + item;
            auto n = fileSize(full);
            if (n && n <= 8u << 20 &&
                !arc.files.emplace(resourceName(item + base.size()), Entry{full, 0, u32(n)}).second)
                return ocha_index_only(env, "IGScript 文件重名");
        }
        if (!arc.compile(entry))
            return ocha_index_only(env, arc.error.c_str());
        Machine test;
        test.game = &arc;
        test.code = &arc.modules.at(entry);
        u32 limit = test.budget, bytes = test.storage;
        if (!test.check(limit, bytes) || !test.mark.page)
            return ocha_index_only(env, "IGScript 分支未正常结束或没有输入");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Noesis IGScript");
        return OCHA_READY;
    }
};
} // namespace noesis
