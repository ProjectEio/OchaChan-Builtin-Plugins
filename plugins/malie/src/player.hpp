#pragma once
#include "runtime/reader.hpp"
extern "C" {
#include "puff/puff.h"
}
namespace malie {
using namespace ocha::playback;

// The original MLS format contains a single RFC 1950 stream of CP932 source.
// Require exact consumption, including the final Adler-32.
inline string source(const Bytes &b) {
    if (b.size() < 21 || memcmp(b.data(), "MalieScenario", 13) || (b[13] & 15) != 8 ||
        b[13] > 0x78 || (b[14] & 32) || ((b[13] << 8) + b[14]) % 31)
        return {};
    unsigned long n = 4u << 20, len = static_cast<unsigned long>(b.size() - 19);
    Bytes out(n);
    if (puff(out.data(), &n, b.data() + 15, &len) || len != b.size() - 19 || !n)
        return {};
    u32 x = 1, y = 0;
    for (unsigned long i = 0; i < n; ++i) {
        if (!out[i])
            return {};
        x = (x + out[i]) % 65521;
        y = (y + x) % 65521;
    }
    auto sum = b.data() + b.size() - 4;
    if (y != u32(sum[0] * 256 + sum[1]) || x != u32(sum[2] * 256 + sum[3]))
        return {};
    auto text = utf8({reinterpret_cast<char *>(out.data()), n});
    if (text.find("\xef\xbf\xbd") != string::npos)
        return {};
    return text;
}
inline string strip(string s) {
    auto a = s.find_first_not_of(" \t\r");
    return a == string::npos ? string() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}
inline bool symbol(const string &s) {
    if (s.empty() || s.size() > 128 || s.find_first_of("0123456789@$") == 0)
        return false;
    return s.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@$") == string::npos;
}
struct Op {
    enum Kind { Text, Page, Goto, End } kind;
    string arg;
    size_t target = 0;
};
struct Scenario : Resources {
    vector<Op> code;
    map<string, size_t> labels;
    bool parseLine(string s) {
        if (s.empty())
            return true;
        if (s.ends_with(':')) {
            string label = strip(s.substr(0, s.size() - 1));
            return symbol(label) && labels.emplace(label, code.size()).second;
        }
        if (s[0] == '&') {
            if (s.ends_with(';'))
                s.pop_back();
            s = strip(s.substr(1));
            size_t i = s.find_first_of(" \t");
            auto name = lower(s.substr(0, i));
            auto param = i == string::npos ? string() : strip(s.substr(i));
            if (name == "goto" && symbol(param))
                code.push_back({Op::Goto, param});
            else if (name == "end" && param.empty())
                code.push_back({Op::End, {}});
            else if (name == "page" && param.empty())
                code.push_back({Op::Page, {}});
            else
                return false;
            return true;
        }
        if (s[0] == '#') {
            auto first = s.find_first_not_of("0123456789", 1);
            if (first == 1 || first == string::npos || first > 5)
                return false;
            auto pos = min({s.find("「", first), s.find('"', first), s.find("“", first)});
            if (pos == string::npos)
                return false;
            string who = strip(s.substr(first, pos - first));
            if (who.find_first_of("()$") != string::npos)
                return false;
            s = (who.empty() ? "" : who + "\n") + s.substr(pos);
        }
        for (size_t p = 0; p < s.size();) {
            auto e = s.find('$', p);
            if (e != p)
                code.push_back({Op::Text, s.substr(p, e - p)});
            if (e == string::npos)
                break;
            if (s.compare(e, 2, "$e"))
                return false;
            code.push_back({Op::Page, {}});
            p = e + 2;
        }
        return true;
    }
    bool parse(const Bytes &bytes) {
        auto s = source(bytes);
        bool comment = false;
        for (size_t i = 0; i < s.size();) {
            size_t e = s.find('\n', i);
            if (e == string::npos)
                e = s.size();
            if (e - i > 8192 || code.size() > 50000 || labels.size() > 10000)
                return false;
            string line = strip(s.substr(i, e - i));
            i = e + 1;
            if (!comment && line.starts_with("/*"))
                comment = true;
            if (comment) {
                auto j = line.find("*/");
                if (j == string::npos)
                    continue;
                if (j + 2 != line.size())
                    return false;
                comment = false;
                continue;
            }
            if (line.find("/*") != string::npos || line.find("*/") != string::npos ||
                line.find('\r') != string::npos || !parseLine(line))
                return false;
        }
        if (comment || code.empty())
            return false;
        for (size_t i = 0; i < code.size(); ++i) {
            auto &op = code[i];
            if (op.kind != Op::Goto)
                continue;
            auto it = labels.find(op.arg);
            if (it == labels.end() || it->second <= i || it->second >= code.size())
                return false;
            op.target = it->second;
        }
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Bookmark mark;
    Scene scene;
    string text;
    vector<Choice> choices;
    const Scenario *script = nullptr;
    size_t pc = 0;
    bool ended = false;
    bool step(int choice = -1) {
        if (!script || ended || choice != -1)
            return false;
        text.clear();
        while (pc < script->code.size()) {
            const auto &op = script->code[pc++];
            if (op.kind == Op::Goto)
                pc = op.target;
            else if (op.kind == Op::End) {
                pc = script->code.size();
                break;
            } else if (op.kind == Op::Page) {
                if (!text.empty())
                    break;
            } else {
                if (!text.empty())
                    text += '\n';
                text += op.arg;
                if (text.size() > 16384)
                    return false;
            }
        }
        if (text.empty()) {
            ended = true;
            return false;
        }
        ++mark.page;
        return true;
    }
    bool restore(const Scenario &src, const string &, const Bookmark &saved) {
        if (saved.count || !saved.page || saved.page > src.code.size())
            return false;
        script = &src;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Scenario> {
    Runtime() : Reader("malie") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".mls"))
            return ocha_index_only(env, "Malie 需要独立的 MalieScenario 剧本");
        auto list = ocha_list_files(env, ".mls");
        char file[1025];
        auto base = entry.substr(0, entry.rfind('/') + 1);
        while (ocha_next_path(&list, file, sizeof(file)) > 0)
            if (entry != file && string_view(file).starts_with(base))
                return ocha_index_only(env, "多个 MLS 需要主控脚本");
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (n > 8u << 20 || !arc.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, "MLS 压缩流、命令或标签无效");
        Machine test;
        test.script = &arc;
        while (test.step()) {
        }
        if (!test.ended || !test.mark.page)
            return ocha_index_only(env, "MLS 分页过长或场景为空");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "MalieScenario MLS");
        return OCHA_READY;
    }
};
} // namespace malie
