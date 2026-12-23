#pragma once
#include "lsb.hpp"
#include "runtime/reader.hpp"

namespace livemaker {
struct Machine {
    static constexpr int width = 800, height = 600;
    struct Cursor {
        const Chart *chart = nullptr;
        size_t offset = 0;
    };
    const Resources *arc = nullptr;
    map<string, Chart> charts;
    Expr::Vars vars;
    Cursor ip;
    vector<Cursor> returns;
    const Scenario *scenario = nullptr;
    size_t part = 0, total = 0;
    u32 instructions = 0;
    Scene scene;
    Bookmark mark;
    string text, error;
    vector<Choice> choices;
    bool ended = false;
    bool fail(string why) {
        error = std::move(why);
        return false;
    }
    bool enter(const string &name, int line, bool call) {
        auto *chart = ip.chart;
        if (!name.empty()) {
            if (!ocha_valid_path(name.c_str()) || !name.ends_with(".lsb"))
                return fail("无效的 LSB 路径");
            if (!charts.count(name)) {
                if (charts.size() >= 64)
                    return fail("章节过多");
                auto bytes = arc->read(name, 4 << 20);
                if (bytes.empty())
                    return fail("缺少章节 " + name);
                if ((total += bytes.size()) > (16u << 20))
                    return fail("脚本超限");
                auto &next = charts[name];
                if (!next.load(bytes))
                    return fail(name + " 的 LSB 格式或指令不受支持 " + to_string(next.bad));
            }
            chart = &charts.at(name);
        }
        if (!chart)
            return fail("缺少入口章节");
        if (line && !chart->labels.count(line))
            return fail("缺少目标标签 " + to_string(line));
        if (call) {
            if (returns.size() >= 64)
                return fail("章节调用过深");
            returns.push_back(ip);
        }
        ip = {chart, line ? chart->labels.at(line) : 0};
        return true;
    }
    bool leave() {
        if (returns.empty()) {
            ended = true;
            return false;
        }
        ip = returns.back();
        returns.pop_back();
        return true;
    }
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        text.clear();
        scene.fadeMs = 0;
        for (int budget = 0; budget < 4096 && ++instructions < 200000; ++budget) {
            if (scenario && part < scenario->pages.size()) {
                auto &page = scenario->pages[part++];
                if (!page.image.empty() && !arc->find(page.image))
                    return fail("缺少背景 " + page.image);
                if (page.color || !page.image.empty()) {
                    scene.background = page.image;
                    if (page.color)
                        scene.clearColor = page.color;
                }
                text = page.text;
                scene.fadeMs = page.fade;
                ++mark.page;
                return true;
            }
            scenario = nullptr;
            if (ip.offset >= ip.chart->code.size()) {
                if (!leave())
                    return false;
                continue;
            }
            auto &c = ip.chart->code[ip.offset++];
            if (c.muted)
                continue;
            Value value;
            if (!c.expr.eval(vars, value))
                return fail("表达式无效，行号 " + to_string(c.line));
            switch (c.op) {
            case 3:
            case 7:
            case 14:
            case 28:
                break;
            case 4:
            case 5:
                if (value.number && !enter(c.file, c.target, c.op == 5))
                    return false;
                break;
            case 6:
                if (value.number && !leave())
                    return false;
                break;
            case 15:
                if (vars.size() >= 1024)
                    return fail("变量过多");
                vars[c.name] = value;
                break;
            case 20:
                scenario = &c.scenario;
                part = 0;
                break;
            case 45:
                ended = true;
                return false;
            default:
                return fail("未知指令");
            }
        }
        return fail("程序未到达下一页");
    }
    bool restore(const Resources &files, const string &entry, const Bookmark &saved) {
        arc = &files;
        if (!saved.page || saved.page > 50000 || saved.count || !enter(entry, 0, false))
            return false;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine> {
    Runtime() : Reader("livemaker") {}
    int onParse(ocha_session env) {
        stop();
        string file = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(file.c_str()))
            return OCHA_API_ERROR;
        if (!lower(file).ends_with("gamemain.lsb"))
            return ocha_index_only(env, "未支持 VFF 封装的 LiveMaker 游戏");
        auto root = file.substr(0, file.rfind('/') + 1);
        path = ocha_data_dir(env);
        entry = "gamemain.lsb";
        for (auto ext : {".lsb", ".bmp", ".png", ".jpg"}) {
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
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, check.error.empty() ? "没有可显示的章节内容"
                                                            : check.error.c_str());
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, check.error.c_str());
        for (auto &[name, chart] : check.charts) {
            auto bytes = arc.read(name);
            arc.fingerprint =
                (arc.fingerprint ^ ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()))) *
                16777619u;
        }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "LiveMaker LSB");
        return OCHA_READY;
    }
};
} // namespace livemaker
