#pragma once
#include "archive.hpp"
namespace lambda_cls {
inline vector<string> split(const string &s) {
    vector<string> fields;
    size_t i = 0;
    do {
        auto pos = s.find(':', i);
        fields.emplace_back(s.substr(i, pos - i));
        if (pos == s.npos)
            break;
        i = pos + 1;
    } while (i <= s.size() && fields.size() <= 18);
    return fields;
}
inline bool integer(string_view token, unsigned &n) {
    auto end = token.data() + token.size();
    auto r = from_chars(token.data(), end, n);
    return r.ec == errc() && r.ptr == end;
}
struct Selection {
    string condition;
    vector<string> labels;
    map<unsigned, size_t> jump;
    size_t resume = 0;
};
struct Program : Archive {
    map<size_t, Selection> selects;
    map<size_t, string> resolved;
    map<size_t, size_t> exits;
    bool compile() {
        if (!load())
            return false;
        if (introduction.empty())
            return true;
        vector<size_t> stack;
        bool end = false;
        for (size_t i = 1; i < introduction.size(); ++i) {
            const auto &line = introduction[i];
            if (line.empty())
                continue;
            auto args = split(line);
            auto &tag = args[0];
            if (end && tag != "#FADEOUT_BK" && tag != "#FADE_OUT_BK" && tag != "#TITLE")
                return fail("Lambda 开场结束后有意外指令");
            if (!stack.empty() && selects.at(stack.back()).jump.empty() &&
                !tag.starts_with("#FSEL_") && !tag.starts_with("#VSEL_"))
                return fail("Lambda 分支缺少入口");
            if (tag == "#VSEL" || tag == "#FSEL") {
                bool flag = tag == "#FSEL";
                if ((flag ? args.size() != 2 : args.size() < 3) || args.size() > 17 ||
                    stack.size() >= 32 ||
                    any_of(args.begin() + 1, args.end(), [](const auto &s) { return s.empty(); }))
                    return fail("Lambda 选项参数无效");
                auto &group = selects[i];
                if (flag)
                    group.condition = args[1];
                else
                    group.labels.assign(args.begin() + 1, args.end());
                stack.push_back(i);
                continue;
            }
            if (tag.starts_with("#FSEL_") || tag.starts_with("#VSEL_") || tag == "#FEND" ||
                tag == "#VEND") {
                if (stack.empty() || args.size() != 1)
                    return fail("Lambda 分支结构无效");
                auto &group = selects.at(stack.back());
                bool flag = !group.condition.empty();
                if ((tag[1] == 'F') != flag)
                    return fail("Lambda 选择类型不匹配");
                if (tag == "#FEND" || tag == "#VEND") {
                    if (group.jump.empty() || (!flag && group.jump.size() != group.labels.size()))
                        return fail("Lambda 选项与分支不匹配");
                    group.resume = i + 1;
                    for (auto [key, pos] : group.jump)
                        exits[pos - 1] = group.resume;
                    exits[i] = group.resume;
                    stack.pop_back();
                } else {
                    auto id = tag.substr(6);
                    unsigned number = 0;
                    if (flag && id == "ON")
                        number = 1;
                    else if (flag && id == "OFF")
                        number = 0;
                    else if (!integer(id, number))
                        return fail("Lambda 分支编号无效");
                    if (number >= (flag ? 2 : group.labels.size()) ||
                        !group.jump.emplace(number, i + 1).second)
                        return fail("Lambda 分支重复或越界");
                }
                continue;
            }
            if (tag == "#TYPE_OP_END" || tag == "#TITLE") {
                if (!stack.empty() || args.size() != 1)
                    return fail("Lambda 分支没有闭合");
                end = true;
            }
            if (tag == "#BG" || tag == "#STM" || tag == "#STR" || tag == "#STL" || tag == "#CG" ||
                tag == "#CG0" || tag == "#CG1") {
                if (args.size() != 2 || !link(MediaKind::Picture, args[1], resolved[i]))
                    return fail("Lambda 图层无效");
            }
            if (tag == "#BGM" || tag == "#SE") {
                if (args.size() != 2 || !link(tag == "#BGM" ? MediaKind::Music : MediaKind::Effect,
                                              args[1], resolved[i]))
                    return fail("Lambda 声音无效");
            }
            if (line[0] == '[') {
                auto close = line.find(']');
                if (close == string::npos || close < 2 || close == line.size() - 1 ||
                    !bind(lower(line.substr(1, close - 1)), false))
                    return fail("Lambda 语音标签损坏");
            }
        }
        if (!stack.empty() || !end)
            return fail("Lambda #TYPE_OP 消息组没有闭合");
        return true;
    }
};
} // namespace lambda_cls
