#pragma once
#include "mes.hpp"
#include "runtime/reader.hpp"

namespace ai5win {
struct Machine : Program {
    static constexpr int width = 640, height = 400;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    bool step(int answer = -1) {
        if (ended || answer != -1 || !error.empty())
            return false;
        text.clear();
        for (unsigned count = 0; count < 8192 && ++budget < 500000 && error.empty(); ++count) {
            auto op = fetch();
            if (!error.empty())
                return false;
            if (op == 0) {
                if (stack.empty()) {
                    ended = true;
                    return false;
                }
                ip = stack.back();
                stack.pop_back();
            } else if (op == 1 || op == 2) {
                if (!dialogue(text, op == 1))
                    return false;
            } else if (op == 3 || op == 4 || op == 5 || op == 0x14) {
                if (!assign(op))
                    return false;
            } else if (op == 9 || op == 10) {
                u32 condition = 0;
                if (op == 9 && !expr(condition))
                    return false;
                auto dst = fetch(4);
                if (condition != 1 && !jump(dst))
                    return false;
            } else if (op == 0x11) {
                if (!fetch())
                    text += '\n';
            } else if (op == 0x12) {
                u32 id;
                if (!expr(id) || id >= 4096)
                    return fail("过程编号无效");
                auto end = fetch(4);
                procs[id] = ip;
                if (!jump(end))
                    return false;
            } else if (op == 0xb || op == 0xc || op == 0xd || op == 0xf) {
                u32 fn = 0;
                if (op == 0xb && !expr(fn))
                    return false;
                vector<Arg> args;
                if (!params(args))
                    return false;
                if (op == 0xb) {
                    if (fn == 11 && (args.empty() ||
                                     (args.size() == 1 && args[0].type == 2 && !args[0].number))) {
                        if (text.empty() && scene.background.empty())
                            return fail("等待时尚未绘制内容");
                        ++mark.page;
                        return true;
                    }
                    if (fn == 1 && args.size() == 1 && args[0].type == 2)
                        text += to_string(args[0].number);
                    else if (fn == 8 && args.size() == 1 && args[0].type == 1) {
                        auto &name = args[0].name;
                        if (!(name.ends_with(".bmp") || name.ends_with(".png") ||
                              name.ends_with(".jpg")) ||
                            !arc->find(name))
                            return fail("未支持或缺失的图像 " + name);
                        scene.setBackground(name);
                    } else
                        return fail("未实现的系统调用 " + to_string(fn));
                } else if (op == 0xf) {
                    if (args.size() != 1 || args[0].type != 2 || !procs.count(args[0].number) ||
                        stack.size() >= 64)
                        return fail("无效的过程调用");
                    stack.push_back(ip);
                    ip = procs.at(args[0].number);
                } else {
                    if (args.size() != 1 || args[0].type != 1)
                        return fail("缺少脚本文件名");
                    if (!enter(args[0].name, op == 0xd))
                        return false;
                }
            } else
                return fail("未实现的语句 " + to_string(op));
        }
        return fail("执行量超限");
    }
    bool restore(const Resources &files, const string &entry, const Bookmark &saved) {
        arc = &files;
        if (!saved.page || saved.page > 50000 || saved.count || !enter(entry, false))
            return false;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine> {
    Runtime() : Reader("ai5win") {}
    int onParse(ocha_session env) {
        stop();
        string config = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(config.c_str()))
            return OCHA_API_ERROR;
        if (!lower(config).ends_with(".ini"))
            return ocha_index_only(env, "尚未支持 AI5WIN 的 MES 归档入口");
        string root = config.substr(0, config.rfind('/') + 1);
        path = ocha_data_dir(env);
        for (auto ext : {".ini", ".mes", ".bmp", ".png", ".jpg"}) {
            auto list = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                    continue;
                string full = path + "/" + name;
                auto length = fileSize(full);
                if (length && length <= 32u << 20)
                    arc.files[resourceName(name + root.size())] = Entry{full, 0, u32(length)};
            }
        }
        entry = startScript(arc.config(config.substr(root.size())));
        if (entry.empty())
            return ocha_index_only(env, "需要 CONFIG 段指定的独立 STARTMES 剧本");
        // This subset has no implicit input or random branches. Verify the
        // entire path, including calls after the first wait, before claiming it.
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, check.error.empty() ? "MES 未到达交互等待"
                                                            : check.error.c_str());
        while (check.step()) {
        }
        if (!check.ended || !check.error.empty())
            return ocha_index_only(env, check.error.c_str());
        for (auto &[name, data] : check.modules) {
            arc.fingerprint =
                (arc.fingerprint ^ ocha::runtime::fnv1a(data.data(), u32(data.size()))) * 16777619u;
        }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "AI5WIN MES");
        return OCHA_READY;
    }
};
} // namespace ai5win
