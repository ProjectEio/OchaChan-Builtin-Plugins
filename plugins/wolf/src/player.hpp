#pragma once
#include "runtime/reader.hpp"
#include "project.hpp"

namespace wolf {
struct Machine : Project {
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    unordered_map<string, size_t> labels;
    unordered_map<int, int> variables;
    vector<size_t> cases;
    vector<size_t> ends;
    size_t pc = 0;
    unsigned instructions = 0;

    static bool variable(int id) { return id >= 2000000 && id < 3000000; }
    static bool numeric(int n) { return n < 1000000 || variable(n); }
    int value(int n) { return variable(n) ? variables[n] : n; }
    bool prepare(const Resources &arc) {
        vector<size_t> stack;
        cases.assign(commands.size(), commands.size());
        ends = cases;
        for (size_t i = 0; i < commands.size(); ++i) {
            auto &c = commands[i];
            auto &a = c.args;
            switch (c.code) {
            case 0:
            case 103:
            case 172:
            case 175:
                break;
            case 101:
                if (c.strings.size() != 1 || c.text().empty())
                    return fail("无效的对话");
                break;
            case 102:
            case 111: {
                if (a.empty() || !(a[0] & 15) || (a[0] & 15) > 8)
                    return fail("分支数量无效");
                size_t count = a[0] & 15;
                if (c.code == 102) {
                    if (c.strings.size() < count || (a[0] & 0x700))
                        return fail("不支持动态选项");
                } else {
                    if (a.size() != 1 + 3 * count)
                        return fail("条件参数无效");
                    for (size_t j = 1; j < a.size(); j += 3)
                        if (!numeric(a[j]) || !numeric(a[j + 1]) || u32(a[j + 2]) > 6)
                            return fail("不支持的条件运算");
                }
                stack.push_back(i);
                break;
            }
            case 401:
            case 420:
            case 499: {
                if (stack.empty() || commands[stack.back()].indent != c.indent)
                    return fail("分支缩进不匹配");
                size_t prev = stack.back();
                if (c.code == 499) {
                    stack.pop_back();
                    for (size_t j = prev; j <= i; j = cases[j]) {
                        ends[j] = i + 1;
                        if (cases[j] == commands.size())
                            break;
                    }
                } else {
                    while (cases[prev] != commands.size())
                        prev = cases[prev];
                    cases[prev] = i;
                }
                break;
            }
            case 121:
                if (a.size() != 4 || !variable(a[0]) || !numeric(a[1]) || !numeric(a[2]) ||
                    (a[3] & 0xff) || u32(a[3]) > 65535 || ((a[3] >> 8) & 15) > 8 ||
                    ((a[3] >> 12) > 3 && (a[3] >> 12) != 15))
                    return fail("不支持的变量操作");
                break;
            case 140:
                if (a.size() != 6 || a[0] != 0x02000020 || a[4] != 100 || a[5] != 100)
                    return fail("当前仅支持文件音效");
                c.file = resourceName(c.text());
                if (!arc.find(c.file))
                    return fail("缺少音效 " + c.file);
                break;
            case 150:
                if (a.size() < 2)
                    return fail("图像命令缺少参数");
                if (a[0] == 2)
                    break;
                if (a.size() != 11 || (a[0] & ~0xf001) || ((a[0] >> 12) & 15) > 4 || a[2] != 0 ||
                    a[3] != 1 || a[4] != 1 || a[5] != 1 || a[6] < 0 || a[6] > 255 ||
                    !numeric(a[7]) || !numeric(a[8]) || a[9] < 0 || a[9] > 10000 || !numeric(a[10]))
                    return fail("不支持的图像变换");
                if (!(a[0] & 1)) {
                    c.file = resourceName(c.text());
                    if (!arc.find(c.file))
                        return fail("缺少图像 " + c.file);
                }
                break;
            case 212:
            case 213:
                if (c.text().empty())
                    return fail("标签为空");
                if (c.code == 212 && !labels.emplace(c.text(), i + 1).second)
                    return fail("标签重复");
                break;
            default:
                return fail("未实现的地图事件指令 " + to_string(c.code));
            }
        }
        for (auto &c : commands)
            if (c.code == 213 && !labels.count(c.text()))
                return fail("不存在的标签 " + c.text());
        return stack.empty() || fail("缺少分支结束符");
    }
    bool condition(int x, int y, int op) {
        switch (op) {
        case 0:
            return x > y;
        case 1:
            return x >= y;
        case 2:
            return x == y;
        case 3:
            return x <= y;
        case 4:
            return x < y;
        case 5:
            return x != y;
        default:
            return (x & y) != 0;
        }
    }
    bool assign(const vector<int> &a) {
        int64_t left = value(a[1]), right = value(a[2]), v = right;
        switch (a[3] >> 12) {
        case 0:
            v = left + right;
            break;
        case 1:
            v = left - right;
            break;
        case 2:
            v = left * right;
            break;
        case 3:
            if (!right)
                return false;
            v = left / right;
            break;
        }
        v = int32_t(v);
        int64_t current = variables[a[0]];
        switch ((a[3] >> 8) & 15) {
        case 1:
            v = current + v;
            break;
        case 2:
            v = current - v;
            break;
        case 3:
            v = current * v;
            break;
        case 4:
            if (!v)
                return false;
            v = current / v;
            break;
        case 5:
            if (!v)
                return false;
            v = current % v;
            break;
        case 6:
            v = min(current, v);
            break;
        case 7:
            v = max(current, v);
            break;
        case 8:
            v = abs(v);
            break;
        }
        variables[a[0]] = int32_t(v);
        return true;
    }
    bool picture(const Command &c) {
        auto &a = c.args;
        if (a[0] == 2) {
            scene.sprites.erase(a[1]);
            return true;
        }
        if ((a[0] & 1) && !scene.sprites.count(a[1]))
            return false;
        auto &sp = scene.sprites[a[1]];
        if (!(a[0] & 1)) {
            sp.file = c.file;
            int origin = (a[0] >> 12) & 15;
            sp.anchorX = origin == 1 ? .5f : float(origin >= 3);
            sp.anchorY = origin == 1 ? .5f : float(origin == 2 || origin == 4);
        }
        sp.x = float(value(a[7]));
        sp.y = float(value(a[8]));
        sp.alpha = a[6] / 255.f;
        sp.scale = a[9] / 100.f;
        sp.rotation = float(value(a[10]));
        return scene.sprites.size() <= 128;
    }
    bool step(int answer = -1) {
        if (ended)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            pc = size_t(choices[answer].result);
            choices.clear();
        } else if (answer != -1)
            return false;
        text.clear();
        scene.effect.clear();
        for (unsigned budget = 0; budget < 4096 && ++instructions <= 500000; ++budget) {
            if (pc >= commands.size()) {
                ended = true;
                return false;
            }
            auto i = pc++;
            auto &c = commands[i];
            auto &a = c.args;
            switch (c.code) {
            case 0:
            case 103:
            case 212:
            case 499:
                break;
            case 101:
                text = c.text();
                ++mark.page;
                return true;
            case 102: {
                auto j = cases[i];
                for (int k = 0; k < (a[0] & 15); ++k) {
                    if (j >= commands.size() || commands[j].code != 401)
                        return false;
                    if (!c.strings[k].empty())
                        choices.push_back({c.strings[k], int(j + 1)});
                    j = cases[j];
                }
                if (choices.empty())
                    return false;
                ++mark.page;
                return true;
            }
            case 111: {
                pc = ends[i];
                size_t k = 1;
                for (auto j = cases[i]; j < commands.size(); j = cases[j], k += 3) {
                    if (commands[j].code == 420 ||
                        (k + 2 < a.size() && condition(value(a[k]), value(a[k + 1]), a[k + 2]))) {
                        pc = j + 1;
                        break;
                    }
                }
                break;
            }
            case 121:
                if (!assign(a))
                    return false;
                break;
            case 140:
                scene.effect = c.file;
                break;
            case 150:
                if (!picture(c))
                    return false;
                break;
            case 172:
            case 175:
                ended = true;
                return false;
            case 213:
                pc = labels.at(c.text());
                break;
            case 401:
            case 420:
                pc = ends[i];
                break;
            default:
                return false;
            }
        }
        return fail("事件执行量超限");
    }
    bool restore(const Resources &arc, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 100000 || saved.count > saved.answers.size() ||
            !read(arc) || !prepare(arc))
            return false;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        return mark.count == saved.count;
    }
};
struct Runtime : Reader<Machine> {
    Runtime() : Reader("wolf") {}
    int onParse(ocha_session env) {
        stop();
        constexpr string_view suffix = "basicdata/game.dat";
        string file = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(file.c_str()))
            return OCHA_API_ERROR;
        if (!lower(file).ends_with(suffix))
            return ocha_index_only(env, "尚未支持 Data.wolf 封装的游戏");
        auto root = file.substr(0, file.size() - suffix.size());
        entry = string(suffix);
        path = ocha_data_dir(env);
        for (auto ext : {".dat", ".mps", ".bmp", ".png", ".jpg", ".webp", ".ogg", ".wav"}) {
            auto list = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                    continue;
                auto full = path + "/" + name;
                auto size = fileSize(full);
                if (size && size <= 32u << 20)
                    arc.files[resourceName(name + root.size())] = Entry{full, 0, u32(size)};
            }
        }
        if (!player.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, player.error.empty() ? "未到达可执行的地图事件"
                                                             : player.error.c_str());
        auto data = arc.read(player.mapFile);
        arc.fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "WOLF RPG Editor");
        return OCHA_READY;
    }
};
} // namespace wolf
