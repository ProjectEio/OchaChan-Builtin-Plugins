#pragma once
#include "machine.hpp"
namespace kscript {
struct Player : Machine {
    Bookmark mark;
    size_t pc = 0;
    bool ended = false, hasText = false;
    vector<size_t> returns;
    vector<map<unsigned, Value>> scopes;
    size_t executed = 0;
    bool begin(Archive &pack) {
        game = &pack;
        return !game->script.code.empty();
    }
    bool snapshot(Page kind) {
        page = kind;
        if (page == Page::Dialogue && window && !text.empty())
            hasText = true;
        return ++mark.page <= 300000 || fail("存档页数超过上限");
    }
    bool jump(u32 address) {
        auto it = game->script.index.find(address);
        if (it == game->script.index.end())
            return fail("跳转不在指令边界");
        pc = it->second;
        return true;
    }
    bool choose(int index) {
        if (page != Page::Choice)
            return index == -1;
        if (index < 0 || size_t(index) >= areas.size() || mark.count == mark.answers.size())
            return false;
        int id = areas[index];
        globals[0] = id;
        globals[1] = 1;
        cursor = id;
        pressed = true;
        mark.answers[mark.count++] = u8(index);
        areas.clear();
        choices.clear();
        return true;
    }
    bool step(int answer = -1) {
        if (!choose(answer))
            return fail("选择无效");
        if (page != Page::Choice)
            pressed = page == Page::Click;
        settle();
        auto &script = game->script;
        auto invoke = [&](unsigned op, const Values &values, Value &result) {
            return query(op, values, result);
        };
        for (unsigned guard = 0; guard < 100000; ++guard) {
            if (++executed > 12000000)
                return fail("剧本执行次数过多");
            if (pc == script.code.size()) {
                if (!returns.empty())
                    return fail("子程序缺少返回");
                ended = true;
                return false;
            }
            auto &c = script.code[pc++];
            offset = c.offset;
            Values v(c.args.size());
            for (size_t i = 0; i < c.args.size(); ++i) {
                if (!evaluate(script, c.args[i], v[i], invoke,
                              (c.op == 10 || c.op == 11) && i == 1 ? 1 : 0))
                    return fail("表达式错误");
            }
            int value = 0;
            switch (c.op) {
            case 0:
            case 2:
            case 3:
                if (!v[0].number(value))
                    return fail("条件表达式不是数字");
                if (!value && !jump(c.args[1][0].n))
                    return false;
                break;
            case 1:
            case 4:
            case 6:
                if (!jump(c.args[0][0].n))
                    return false;
                break;
            case 5:
            case 7: {
                auto it = script.symbols.find(v[0].str());
                if (it == script.symbols.end())
                    return fail("符号未定义 " + v[0].str());
                if (c.op == 7) {
                    if (returns.size() >= 64)
                        return fail("调用层级超过限制");
                    returns.push_back(pc);
                    scopes.push_back(std::move(locals));
                    locals.clear();
                    for (size_t j = 1; j < v.size(); ++j)
                        locals[unsigned(j)] = v[j];
                }
                if (!jump(it->second))
                    return false;
                break;
            }
            case 8:
                if (returns.empty())
                    return fail("没有对应调用的返回");
                pc = returns.back();
                returns.pop_back();
                locals = std::move(scopes.back());
                scopes.pop_back();
                break;
            case 10:
            case 11: {
                if (!v[0].number(value) || !range(value))
                    return fail("变量下标越界");
                auto &scope = c.op == 10 ? globals : locals;
                if (v.size() == 1)
                    scope.try_emplace(unsigned(value));
                else
                    scope.insert_or_assign(unsigned(value), std::move(v[1]));
                break;
            }
            case 52:
                ended = true;
                return false;
            default:
                if (!command(c.op, v))
                    return fail("未支持的指令或参数 " + to_string(c.op));
                if (page != Page::Entry)
                    return snapshot(page);
                break;
            }
        }
        return fail("连续指令超过限制");
    }
    bool restore(Archive &a, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 300000 || saved.count > saved.answers.size() || !begin(a))
            return false;
        while (mark.page < saved.page) {
            int choice = -1;
            if (page == Page::Choice) {
                if (mark.count >= saved.count)
                    return false;
                choice = saved.answers[mark.count];
            }
            if (!step(choice))
                return false;
        }
        return mark.count == saved.count;
    }
    static bool verify(Archive &pack) {
        Player first;
        if (!first.begin(pack))
            return pack.fail("入口为空");
        vector<pair<Player, int>> work;
        work.emplace_back(std::move(first), -1);
        unsigned frames = 1000000;
        while (!work.empty()) {
            auto [p, choice] = std::move(work.back());
            work.pop_back();
            while (!p.ended) {
                if (!frames--)
                    return pack.fail("验证分支过多");
                if (!p.step(choice)) {
                    if (!p.ended) {
                        if (pack.error.empty())
                            pack.error = p.error;
                        return false;
                    }
                    if (!p.hasText)
                        return pack.fail("脚本没有可操作的对话");
                    break;
                }
                choice = -1;
                if (p.page == Page::Choice) {
                    if (work.size() + p.choices.size() > 256)
                        return pack.fail("选项过多");
                    for (size_t i = 1; i < p.areas.size(); ++i)
                        work.emplace_back(p, int(i));
                    choice = 0;
                }
            }
        }
        return true;
    }
};
} // namespace kscript
