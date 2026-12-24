#pragma once
#include "unit.hpp"

namespace winters {
struct Scripts {
    Unit unit;
    map<unsigned, Unit> chapters;
    string error;
    size_t unsupported = 0, bytes = 0;
    u32 digest = 2166136261u;
    size_t openTests = 0;
    bool fail(string message) {
        if (error.empty())
            error = "Winters " + std::move(message);
        return false;
    }
    bool add(unsigned id, const Bytes &data) {
        if ((bytes += data.size()) > (64u << 20) || chapters.size() >= 4096 ||
            (id ? chapters.contains(id) : !unit.code.empty()))
            return fail("脚本重复或容量超出上限");
        auto &u = id ? chapters[id] : unit;
        if (!u.parse(data))
            return fail("ISD 表或指令损坏，脚本 " + to_string(id));
        auto hash = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        if (!id && chapters.empty())
            digest = hash;
        else
            digest = ((digest ^ id) * 16777619u ^ hash) * 16777619u;
        return true;
    }
    const Unit &get(unsigned id) const { return id ? chapters.at(id) : unit; }

    bool linkUnit(unsigned id, Unit &u) {
        struct Test {
            size_t pos;
            unsigned id;
            bool alternate;
        };
        vector<Test> stack;
        size_t titles = 0;
        for (size_t i = 0; i < u.code.size(); ++i) {
            const auto &cmd = u.code[i];
            auto [op, a, b, c, named] = cmd;
            bool ok = true;
            switch (op) {
            case 0x10:
                ok = !b && !c;
                break;
            case 0x11:
                ok = b == 2 && !c;
                break;
            case 0x19:
                ok = u.capybara && a && b == 1 && !c;
                break;
            case 0x20:
                ok = cmd.is(op, 1, 1);
                break;
            case 0x30:
                ok = (b == 2 || b == 3) && c == 1;
                break;
            case 0x31:
                ok = b <= 3 && c <= 1;
                break;
            case 0x40: {
                size_t target;
                if (!u.jump(i, target))
                    return fail("跳转目标不存在");
                u.edges.emplace(i, target);
                break;
            }
            case 0x41: {
                if (!id)
                    return fail("主脚本不能递归调用主脚本");
                auto target = unit.locations.find(u.references[a]);
                if (target == unit.locations.end())
                    return fail("子脚本引用的标签不存在");
                u.edges.emplace(i, target->second);
                break;
            }
            case 0x4e:
            case 0x60:
                break;
            case 0x4f:
                ok = !id && cmd.is(op, 0);
                break;
            case 0x68: {
                Unit::Menu menu;
                if (!u.menu(i, menu))
                    return fail("选项与跳转目标不匹配");
                auto end = menu.end;
                u.menus.emplace(i, std::move(menu));
                i = end - 1;
                break;
            }
            case 0x7e:
            case 0x7f: {
                if (stack.empty() || stack.back().id != a || b || c)
                    return fail("条件块编号不匹配");
                auto &branch = stack.back();
                u.edges.emplace(branch.pos, i + 1);
                if (op == 0x7e) {
                    if (branch.alternate)
                        return fail("条件块重复指定否则分支");
                    branch = {i, a, true};
                } else
                    stack.pop_back();
                break;
            }
            case 0x80:
                ok =
                    a && b <= 1 && !c &&
                    (a <= 60000 || (u.capybara && b &&
                                    (a == 65535 || (a == 65530 && i && u.code[i - 1].op == 0x19))));
                break;
            case 0x88:
                ok = !c && ((a >= 1 && a <= 3 && b <= 1) ||
                            (!b && (a == 201 || (a == 444 && u.capybara) ||
                                    (a == 101 && !id && ++titles == 1))));
                break;
            case 0x8f:
                ok = cmd.is(op, 0);
                break;
            case 0x150:
            case 0x250:
                ok = !c;
                break;
            case 0x551:
            case 0x552:
            case 0xa51:
                break;
            case 0x470:
            case 0x472:
            case 0x474:
            case 0x475:
            case 0x870:
            case 0x873:
                if (stack.size() >= 256)
                    return fail("条件嵌套过深");
                stack.push_back({i, a, false});
                break;
            default:
                ok = false;
            }
            if (!ok) {
                unsupported = u.offset(i);
                char detail[130];
                snprintf(detail, sizeof(detail), "ISD %u 偏移 0x%zX 未支持的指令或参数 0x%04X", id,
                         unsupported, op);
                return fail(detail);
            }
        }
        // An open guard has no false destination. Some CAPYBARA scripts
        // end a test after an unconditional dispatch without writing 007F.
        // Only accept such a guard when every reachable state takes it.
        for (auto &guard : stack) {
            if (!u.capybara || guard.alternate || !u.menus.contains(guard.pos + 1) ||
                u.menus.at(guard.pos + 1).answers.size() != 1)
                return fail("条件块缺少结束标记");
            ++openTests;
        }
        return true;
    }
    bool link() {
        if (unit.code.empty())
            return fail("缺少 0 号主脚本");
        if (!linkUnit(0, unit))
            return false;
        for (auto &[id, u] : chapters) {
            if (u.capybara != unit.capybara)
                return fail("混用不同代的脚本");
            if (!linkUnit(id, u))
                return false;
        }
        return true;
    }
};
} // namespace winters
