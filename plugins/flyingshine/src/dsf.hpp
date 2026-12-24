#pragma once
#include "compiler.hpp"

namespace flyingshine {

struct Program : Compiler {
    size_t story = 0;
    map<string, int> profile;
    struct MovieInfo {
        unsigned frames = 0;
        double fps = 0;
    };
    map<string, MovieInfo> movies;
    bool resolve() {
        bool complete = true;
        for (auto &ins : code) {
            if (ins.op != Op::Call && ins.op != Op::File)
                continue;
            ins.target = offsets.at(ins.name);
            if (ins.target >= code.size()) {
                locate(ins);
                fail("缺少调用脚本 " + ins.name);
                complete = false;
            }
        }
        return complete;
    }
    bool link() {
        if (!definitions() || !linkFile("start"))
            return false;
        for (size_t i = 0; i < scripts.size(); ++i) {
            string name = scripts[i]; // compiling can grow the script list
            if (!find(name)) {
                for (auto &ins : code)
                    if ((ins.op == Op::Call || ins.op == Op::File) && ins.name == name) {
                        locate(ins);
                        return fail("缺少调用脚本 " + name);
                    }
                current = name;
                row = 0;
                return fail("缺少入口文件");
            }
            if (!compile(name))
                return false;
            // The title window dispatches New Game to the DSF startup
            // subprogram. It is never a substitute for START.DSF.
            if (title && !linkFile("adstart"))
                return false;
        }
        if (!resolve())
            return false;
        if (title)
            story = offsets.at("adstart.dsf");
        for (auto &key : globals)
            profile.emplace(key, variables.at(key));
        return true;
    }

    bool bind(Instruction &ins, initializer_list<string_view> extensions) {
        locate(ins);
        auto &key = ins.name;
        auto dot = key.rfind('.');
        string base = key.substr(0, dot);
        string found;
        for (auto ext : extensions) {
            string path = base + string(ext);
            if (!find(path))
                continue;
            if (!found.empty())
                return fail("资源名不唯一 " + base);
            found = std::move(path);
        }
        if (found.empty() || (dot != key.npos && key != found))
            return fail("找不到资源 " + key);
        key = ins.op == Op::Audio || ins.op == Op::Stop ? base : found;
        return true;
    }
    bool connect() {
        for (auto &ins : code) {
            if (ins.op == Op::Graphic && !ins.name.empty()) {
                if (!bind(ins, {".bmp", ".png", ".jpg", ".jpeg"}))
                    return false;
            } else if ((ins.op == Op::Audio || ins.op == Op::Stop) && !ins.name.empty()) {
                if (!bind(ins, {".ogg", ".wav"}))
                    return false;
            } else if (ins.op == Op::Movie) {
                if (!bind(ins, {".avi", ".mpg", ".mpeg"}))
                    return false;
                movies.try_emplace(ins.name);
            }
        }
        return true;
    }
    bool parse() { return link() && connect(); }
};
} // namespace flyingshine
