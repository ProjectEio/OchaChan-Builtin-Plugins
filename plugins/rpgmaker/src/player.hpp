#pragma once
#include "json_mini.hpp"
#include "project_files.hpp"
#ifdef __ANDROID__
#include <dlfcn.h>
#endif

struct Runtime : ocha::retro::Player {
    Runtime() : Player("ocha_easyrpg") {}

    static std::string fold(std::string_view s) {
        std::string out(s);
        for (char &c : out)
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return out;
    }

    void detectCover(ocha_session env, const char *entry) {
        std::string e(entry);
        std::string_view suffix;
        if (ocha_suffix(entry, "js/rpg_core.js")) suffix = "js/rpg_core.js";
        else if (ocha_suffix(entry, "js/rmmz_core.js")) suffix = "js/rmmz_core.js";
        else return;
        std::string root = fold(std::string_view(e).substr(0, e.size() - suffix.size()));
        std::string cfgTarget = root + "data/system.json";
        const char *list = ocha_list_files(env, "System.json");
        char file[4096];
        std::string cfgPath;
        while (ocha_next_path(&list, file, sizeof(file)) > 0) {
            if (fold(file) == cfgTarget) {
                cfgPath = file;
                break;
            }
        }
        if (cfgPath.empty() || !ocha::retro::read(env, cfgPath.c_str(), bytes, 1u << 20)) return;
        namespace jm = ocha::playback::json_mini;
        jm::Value doc;
        std::string_view json(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (!jm::parse(json, doc)) return;
        const auto *titleNode = doc.get("title1Name");
        if (!titleNode || titleNode->type != jm::Value::String || titleNode->s.empty())
            return;
        std::string imgTarget = root + "img/titles1/" + fold(titleNode->s) + ".png";
        const char *pngs = ocha_list_files(env, ".png");
        while (ocha_next_path(&pngs, file, sizeof(file)) > 0) {
            if (fold(file) == imgTarget && ocha_valid_path(file)) {
                ocha_set(env, OCHA_FIELD_COVER, file);
                return;
            }
        }
    }

    int onParse(ocha_session env) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_suffix(entry, "rpg_rt.ldb")) {
            detectCover(env, entry);
            return ocha_index_game(env);
        }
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
