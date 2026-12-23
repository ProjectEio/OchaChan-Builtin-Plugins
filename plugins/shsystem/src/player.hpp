#pragma once
#include "package.hpp"
#include "archive_resources.hpp"
#include "runtime/reader.hpp"

namespace shsystem {
using namespace ocha::playback;

// SHSysSC uses 24-bit big-endian file positions, including for scripts
// embedded in the little-endian Him4/SHS6 resource directory.
struct Hst {
    const Bytes &bytes;
    size_t at = 8;
    bool ok = true;
    u32 take(unsigned n) {
        if (at > bytes.size() || n > bytes.size() - at) {
            ok = false;
            return 0;
        }
        u32 v = 0;
        while (n--)
            v = v << 8 | bytes[at++];
        return v;
    }
    string literal() {
        size_t begin = at;
        while (at < bytes.size() && bytes[at])
            ++at;
        if (at >= bytes.size() || at - begin > 8192) {
            ok = false;
            return {};
        }
        auto s = utf8(string_view((const char *)bytes.data() + begin, at - begin));
        ++at;
        if (s.find("\xef\xbf\xbd") != string::npos)
            ok = false;
        return s;
    }
    u32 number() {
        auto tag = take(1);
        if (tag < 13 || tag > 15) {
            ok = false;
            return 0;
        }
        auto data = take(1u << (tag - 13));
        if (take(1) != 0xff)
            ok = false;
        return data;
    }
    bool dialogue(string &out) {
        if (number() != 0x33)
            return false;
        for (int i = 0; i < 5 && ok; ++i) {
            auto type = take(1);
            if (!type || (i == 4 && type != 1))
                return false;
            if (type != 1) {
                number();
                continue;
            }
            if (at == bytes.size() || (bytes[at] && bytes[at] < 32))
                return false;
            auto raw = literal();
            if (i != 4)
                continue;
            for (size_t p = 0; p < raw.size(); ++p) {
                if (raw[p] == '\\' && p + 1 < raw.size() && raw[p + 1] == 'n') {
                    out += '\n';
                    ++p;
                } else
                    out += raw[p];
            }
        }
        return !out.empty() && take(1) == 0 && ok;
    }
};
struct Scenario : Resources {
    struct Instruction {
        string dialogue;
        u32 next = 0;
    };
    map<u32, Instruction> instructions;
    u32 start = 0;
    string issue;
    bool parse(const Bytes &file) {
        if (file.size() < 17 || memcmp(file.data(), "SHSysSC\0", 8))
            return false;
        Hst in{file};
        if (in.take(3) != file.size())
            return false;
        auto debug = in.take(1);
        if (debug > 1)
            return false;
        in.take(4);
        if (debug)
            in.literal();
        start = u32(in.at);
        vector<u32> targets;
        while (in.ok && in.at < file.size()) {
            auto pc = u32(in.at);
            if (instructions.size() >= 100000)
                return false;
            auto &inst = instructions[pc];
            auto line = debug ? in.take(2) : 0;
            u32 op = in.take(1);
            if (op == 0xff)
                continue;
            if (op == 0x29) {
                inst.next = in.take(3);
                targets.push_back(inst.next);
            } else if (op == 0x2a) {
                auto index = in.number(), count = in.take(2);
                if (!in.ok || index >= count || count > 4096)
                    return false;
                for (u32 i = 0; i < count; ++i) {
                    auto addr = in.take(3);
                    targets.push_back(addr);
                    if (index == i)
                        inst.next = addr;
                }
            } else if (op == 3 && in.dialogue(inst.dialogue)) {
                inst.next = u32(in.at);
            } else {
                issue = "HST " +
                        (debug ? "第 " + to_string(line) + " 行" : "偏移 " + to_string(pc)) +
                        " 未支持的指令或参数 " + to_string(op);
                return false;
            }
        }
        if (!in.ok)
            return false;
        for (auto dst : targets)
            if (!instructions.count(dst))
                return false;
        // Literal switches and unconditional jumps have one deterministic path.
        set<u32> visited;
        for (u32 pc = start; pc;) {
            if (visited.size() >= 50000 || !instructions.count(pc) || !visited.insert(pc).second)
                return false;
            pc = instructions.at(pc).next;
        }
        fingerprint = ocha::runtime::fnv1a(file.data(), u32(file.size()));
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    u32 pc = 0;
    const Scenario *story = nullptr;
    bool step(int answer = -1) {
        if (answer != -1 || ended)
            return false;
        while (pc) {
            const auto &op = story->instructions.at(pc);
            pc = op.next;
            if (!op.dialogue.empty()) {
                text = op.dialogue;
                ++mark.page;
                return true;
            }
        }
        ended = true;
        return false;
    }
    bool restore(const Scenario &arc, const string &, const Bookmark &saved) {
        if (saved.count || !saved.page || saved.page > 50000)
            return false;
        story = &arc;
        pc = arc.start;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Scenario> {
    Runtime() : Reader("shsystem") {}
    int onParse(ocha_session env) {
        stop();
        string input = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(input.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        auto full = path + "/" + input;
        if (lower(input).ends_with(".hst")) {
            registerLooseAsset(arc, input, full);
        } else if (!readArchiveResources<ocha::pack::mountShSystemHxp>(arc, full)) {
            return ocha_index_only(env, "未支持的 HXP 版本或目录损坏");
        }
        entry.clear();
        for (auto &[name, member] : arc.files) {
            char head[8];
            if (member.size < 8 ||
                ocha::runtime::readFileAt(full.c_str(), member.offset, head, 8) != 8 ||
                memcmp(head, "SHSysSC\0", 8))
                continue;
            if (!entry.empty())
                return ocha_index_only(env, "HXP 含多个 HST，无法确定启动剧本");
            entry = name;
        }
        if (entry.empty())
            return ocha_index_only(env, "找不到 SHSysSC 剧本");
        if (!arc.parse(arc.read(entry, 16u << 20)))
            return ocha_index_only(env, arc.issue.empty() ? "HST 长度、跳转或参数错误"
                                                          : arc.issue.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "HST 没有对话等待");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "SH System HST");
        return OCHA_READY;
    }
};
} // namespace shsystem
