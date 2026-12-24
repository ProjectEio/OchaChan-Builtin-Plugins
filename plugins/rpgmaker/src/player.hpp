#pragma once
#include "project_files.hpp"
#ifdef __ANDROID__
#include <dlfcn.h>
#endif

struct Runtime : ocha::retro::Player {
    Runtime() : Player("ocha_easyrpg") {}

    int onParse(ocha_session env) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_suffix(entry, "rpg_rt.ldb")) return ocha_index_game(env);
        auto directory = [](const std::string &name) { return name.substr(0, name.rfind('/') + 1); };
        auto parent = directory(entry);
        auto valid = [&](const char *filter, const char *magic) {
            const char *list = ocha_list_files(env, filter);
            char file[4096];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                if (directory(file) == parent && ocha::retro::read(env, file, bytes, 32, true)
                    && bytes.size() > strlen(magic) && !memcmp(bytes.data(), magic, strlen(magic)))
                    return true;
            }
            return false;
        };
        if (!valid("RPG_RT.ldb", "\013LcfDataBase") || !valid("RPG_RT.lmt", "\012LcfMapTree")
            || !valid(".lmu", "\012LcfMapUnit")) return ocha_index_game(env);
        files = ocha::rpg::projectFiles;
        return accept(env, "EasyRPG", "RPG Maker 2000/2003");
    }

    int onStart(ocha_session env, ocha_event event) {
        std::error_code ec;
        if (!saveDir.empty())
            std::filesystem::create_directory(ocha::rpg::fromUtf8(saveDir.c_str()) / "easyrpg-player", ec);
#ifdef __ANDROID__
        // EasyRPG has process-wide C++ objects referenced from thread-local
        // destructors. Keep the code resident between game threads. The SDK
        // still owns each session handle and runs unload_game + deinit.
        const char *path = ocha_lib_path(env, library);
        if (!path) return -1;
        void *resident = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
        if (!resident) return -1;
        dlclose(resident);
#endif
        return ocha::retro::Player::onStart(env, event);
    }
};
