#pragma once
#include "layout.hpp"

namespace construct {
struct Game : Layout {
    using Selection = unordered_map<string, size_t>;
    struct Pending {
        const Json *block;
        size_t next;
        double wake;
        Selection picked;
    };
    vector<Pending> pending;
    unordered_map<const Json *, double> timers;
    set<const Json *> touching;
    double time = 0;
    int budget = 0, top = 0;
    bool restart = false, interactive = false;
    string error;
    bool fail(string message) {
        valid = false;
        error = std::move(message);
        return false;
    }
    bool check(const Json &events) {
        static const set<string> conditions = {"on-start-of-layout",
                                               "on-key-pressed",
                                               "every-x-seconds",
                                               "every-tick",
                                               "pick-all",
                                               "is-within-angle",
                                               "compare-boolean-eventvar",
                                               "is-overlapping-another-object",
                                               "on-collision-with-another-object"};
        static const set<string> actions = {"set-position",
                                            "set-angle",
                                            "move-forward",
                                            "set-eventvar-value",
                                            "set-boolean-eventvar",
                                            "add-to-eventvar",
                                            "subtract-from-eventvar",
                                            "set-x",
                                            "set-y",
                                            "follow-object",
                                            "flash",
                                            "set-delay",
                                            "set-max-delay",
                                            "move-to-top",
                                            "create-object",
                                            "set-text",
                                            "wait",
                                            "reset-global-variables",
                                            "restart-layout",
                                            "destroy"};
        for (const auto &e : events.arr) {
            const auto kind = str(e, "eventType");
            if (kind == "comment" || get(e, "isDisabled").b)
                continue;
            if (kind == "variable") {
                if (str(e, "type") != "boolean" && str(e, "type") != "number")
                    return fail("变量类型 " + str(e, "type"));
                defaults[lower(str(e, "name"))] = eval(str(e, "initialValue"));
                continue;
            }
            if (kind != "block")
                return fail("事件 " + kind);
            for (auto &c : get(e, "conditions").arr) {
                auto id = str(c, "id");
                if (!conditions.count(id))
                    return fail("条件 " + id);
                if (id == "on-key-pressed") {
                    auto key = number(get(c, "parameters"), "key");
                    if (key != 13 && key != 32 && key != 37 && key != 38 && key != 39 && key != 40)
                        return fail("按键 " + to_string(key));
                    interactive = true;
                }
            }
            for (auto &a : get(e, "actions").arr)
                if (str(a, "type") != "comment" && !actions.count(str(a, "id")))
                    return fail("动作 " + str(a, "id"));
            if (!check(get(e, "children")))
                return false;
        }
        return valid;
    }
    bool test(const Json &c, int trigger, Selection &picked) {
        const auto &p = get(c, "parameters");
        string id = str(c, "id"), type = lower(str(c, "objectClass"));
        if (id == "on-start-of-layout")
            return trigger == -1;
        if (id == "on-key-pressed")
            return trigger > 0 && trigger == number(p, "key");
        if (id == "every-tick")
            return trigger == 0;
        if (id == "pick-all") {
            auto other = lower(str(p, "object"));
            picked.erase(other);
            return first(other);
        }
        if (id == "compare-boolean-eventvar")
            return eval(str(p, "variable")) != 0;
        if (id == "every-x-seconds") {
            auto duration = eval(str(p, "interval-seconds"));
            if (duration <= 0)
                return fail("事件间隔必须为正");
            if (time - timers[&c] + 1e-8 < duration)
                return false;
            timers[&c] = time;
            return true;
        }
        if (id == "is-within-angle") {
            auto obj = first(type);
            return obj && abs(remainder(obj->angle - eval(str(p, "angle")), 360.)) <=
                              eval(str(p, "within"));
        }
        auto target = lower(str(p, "object"));
        for (size_t i = 0; i < objects.size(); ++i) {
            if (objects[i].type != type || objects[i].dead)
                continue;
            for (size_t j = 0; j < objects.size(); ++j) {
                if (--budget < 0)
                    return fail("碰撞检测量超限");
                if (i == j || objects[j].dead || objects[j].type != target ||
                    !objects[i].overlaps(objects[j]))
                    continue;
                picked[type] = i;
                picked[target] = j;
                return id != "on-collision-with-another-object" || touching.insert(&c).second;
            }
        }
        touching.erase(&c);
        return false;
    }
    string text(const string &source, const Object &obj) {
        string result;
        if (source.size() > 2048) {
            valid = false;
            return {};
        }
        for (size_t i = 0; i < source.size();) {
            size_t j = i;
            bool quoted = false;
            for (; j < source.size(); ++j) {
                if (source[j] == '"')
                    quoted = !quoted;
                if (source[j] == '&' && !quoted)
                    break;
            }
            string part = source.substr(i, j - i);
            part.erase(0, part.find_first_not_of(" \t"));
            part.erase(part.find_last_not_of(" \t") + 1);
            if (part.size() >= 2 && part.front() == '"' && part.back() == '"')
                result += part.substr(1, part.size() - 2);
            else {
                auto n = eval(part, &obj);
                result += n == floor(n) ? to_string((int)n) : to_string(n);
            }
            i = j + 1;
        }
        return result;
    }
    void action(const Json &a, Selection &picked) {
        auto id = str(a, "id"), type = lower(str(a, "objectClass"));
        auto &p = get(a, "parameters");
        if (id == "reset-global-variables") {
            variables = defaults;
            return;
        }
        if (id == "restart-layout") {
            restart = true;
            return;
        }
        if (id == "create-object") {
            auto target = lower(str(p, "object-to-create"));
            auto prototype =
                find_if(initial.begin(), initial.end(), [&](auto &o) { return o.type == target; });
            if (prototype == initial.end() || objects.size() >= 1024) {
                fail("无法创建对象 " + target);
                return;
            }
            auto x = eval(str(p, "x")), y = eval(str(p, "y"));
            objects.push_back(*prototype);
            auto &o = objects.back();
            o.x = x;
            o.y = y;
            o.z = ++top;
            picked[target] = objects.size() - 1;
            return;
        }
        if (p.get("variable")) {
            auto it = variables.find(lower(str(p, "variable")));
            if (it == variables.end()) {
                fail("未知变量 " + str(p, "variable"));
                return;
            }
            auto value = eval(str(p, "value"));
            if (id == "add-to-eventvar")
                it->second += value;
            else if (id == "subtract-from-eventvar")
                it->second -= value;
            else
                it->second = value;
            return;
        }
        auto which = picked.find(type);
        for (size_t i = 0; i < objects.size(); ++i) {
            auto &o = objects[i];
            if (o.dead || o.type != type || (which != picked.end() && which->second != i))
                continue;
            if (--budget < 0) {
                fail("事件执行量超限");
                return;
            }
            auto arg = [&](const char *name) { return eval(str(p, name), &o); };
            if (id == "move-forward") {
                auto d = arg("distance"), radians = o.angle * 3.141592653589793 / 180;
                o.x += cos(radians) * d;
                o.y += sin(radians) * d;
            } else if (id == "set-position") {
                auto x = arg("x"), y = arg("y");
                o.x = x;
                o.y = y;
            } else if (id == "set-x")
                o.x = arg("x");
            else if (id == "set-y")
                o.y = arg("y");
            else if (id == "set-angle")
                o.angle = arg("angle");
            else if (id == "set-text")
                o.text = text(str(p, "text"), o);
            else if (id == "set-max-delay")
                o.limit = arg("max-delay");
            else if (id == "set-delay")
                o.delay = arg("delay");
            else if (id == "move-to-top")
                o.z = ++top;
            else if (id == "destroy")
                o.dead = true;
            else if (id == "follow-object") {
                o.target = lower(str(p, "object"));
                if (auto b = first(o.target); b && b != &o)
                    o.track = {{b->x, b->y}, {o.x, o.y}};
                else
                    fail("无效跟随对象 " + o.target);
            } else if (id == "flash") {
                o.on = arg("on-time");
                o.off = arg("off-time");
                o.flash = time + arg("duration");
            } else
                fail("无法执行 " + id);
        }
    }
    void execute(const Json &block, size_t start, Selection &picked) {
        auto &actions = get(block, "actions").arr;
        for (size_t i = start; i < actions.size() && valid && !restart; ++i) {
            if (--budget < 0) {
                fail("事件执行量超限");
                return;
            }
            auto &a = actions[i];
            if (str(a, "type") == "comment")
                continue;
            if (str(a, "id") == "wait") {
                if (pending.size() >= 128) {
                    fail("等待事件过多");
                    return;
                }
                pending.push_back(
                    {&block, i + 1, time + eval(str(get(a, "parameters"), "seconds")), picked});
                return;
            }
            action(a, picked);
        }
        if (valid && !restart)
            run(get(block, "children"), 0, picked, true);
    }
    void run(const Json &events, int trigger, const Selection &inherited = {},
             bool nested = false) {
        for (auto &e : events.arr) {
            if (!valid || restart)
                return;
            if (str(e, "eventType") != "block" || get(e, "isDisabled").b)
                continue;
            auto &conditions = get(e, "conditions").arr;
            auto id = conditions.empty() ? string{} : str(conditions.front(), "id");
            if (!nested && ((id == "on-start-of-layout") != (trigger == -1) ||
                            (id == "on-key-pressed") != (trigger > 0)))
                continue;
            Selection picked = inherited;
            bool either = get(e, "isOrBlock").b, ok = !either;
            for (auto &c : conditions) {
                if (--budget < 0) {
                    fail("事件执行量超限");
                    return;
                }
                bool yes = test(c, trigger, picked) != get(c, "isInverted").b;
                if (yes == either) {
                    ok = yes;
                    break;
                }
            }
            if (ok && valid)
                execute(e, 0, picked);
        }
    }
    bool start() {
        top = int(initial.size());
        objects = initial;
        timers.clear();
        pending.clear();
        touching.clear();
        restart = false;
        time = 0;
        budget = 100000;
        run(get(sheet, "events"), -1);
        if (restart)
            return fail("布局启动循环");
        return valid;
    }
    bool open(const Resources &arc, const string &entry) {
        if (!load(arc, entry))
            return fail("工程结构、布局、对象或图像不完整，或包含未实现的对象类型");
        if (!check(get(sheet, "events")) || !interactive)
            return fail(error.empty() ? "缺少可执行的交互事件" : error);
        variables = defaults;
        return start() && step(0);
    }
    bool step(double dt, int key = 0) {
        if (!valid)
            return false;
        budget = 100000;
        time += dt;
        for (size_t i = pending.size(); i-- > 0;) {
            if (pending[i].wake > time + 1e-8)
                continue;
            auto task = std::move(pending[i]);
            pending.erase(pending.begin() + i);
            execute(*task.block, task.next, task.picked);
            if (restart)
                break;
        }
        run(get(sheet, "events"), key);
        if (restart)
            return valid && start();
        if (!key)
            for (auto &o : objects)
                if (!o.dead && !o.target.empty()) {
                    if (auto b = first(o.target))
                        o.follow(*b);
                }
        return valid;
    }
};
} // namespace construct
