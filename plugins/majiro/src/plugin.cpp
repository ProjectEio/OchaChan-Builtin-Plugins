#include "formats.hpp"
#include "script.hpp"
#include "reader.hpp"

namespace ocha::majiro {
namespace {
struct Game : Reader<Player, Archive> {
    Game() : Reader("majiro-v2") {}
    int onParse(ocha_session h) {
        stop();
        if (!arc.scan(ocha_data_dir(h)))
            return OCHA_DECLINED;
        path = ocha_data_dir(h);
        ocha_set(h, OCHA_FIELD_RUNTIME, "Majiro");
        if (arc.multiple)
            return ocha_index_only(h, "发现多个独立的 Majiro 游戏目录，请分别导入");
        const auto &env = arc.environment;
        title = setting(env, "APPNAME");
        if (title.empty())
            title = setting(env, "TITLEBAR");
        if (title.empty())
            title = ocha_get(h, OCHA_FIELD_TITLE);
        ocha_set(h, OCHA_FIELD_TITLE, title.c_str());
        ocha_set(h, OCHA_FIELD_ENTRY, arc.entry.c_str());
        ocha_set(h, OCHA_FIELD_VERSION, setting(env, "VERSION").c_str());
        auto exe = setting(env, "EXENAME");
        if (!exe.empty())
            ocha_set(h, OCHA_FIELD_BINARY, (arc.root + exe).c_str());
        entry.clear();
        vector<string> candidates;
        auto add = [&](string key) {
            if (key.empty())
                return;
            key = resourceName(key);
            if (!key.ends_with(".mjo"))
                key += ".mjo";
            if (!arc.files.count(key)) {
                auto alias = arc.aliases.find(key);
                if (alias != arc.aliases.end())
                    key = alias->second;
            }
            if (binary_search(arc.scripts.begin(), arc.scripts.end(), key) &&
                find(candidates.begin(), candidates.end(), key) == candidates.end())
                candidates.push_back(key);
        };
        auto startup = resourceName(setting(env, "STARTUP"));
        // Some titles use start.mjo for the system menu and game.mjo for the story.
        if (startup == "start" || startup == "start.mjo")
            add("game");
        add(startup);
        for (auto key : {"game", "main", "scenario", "start", "opening", "prologue", "first"})
            add(key);
        if (arc.scripts.size() == 1)
            add(arc.scripts.front());
        if (candidates.empty())
            return ocha_index_only(h, "发现多个剧本，无法确定启动入口");
        for (auto &key : candidates) {
            if (player.start(arc, key)) {
                entry = key;
                break;
            }
        }
        auto &chosen = entry.empty() ? candidates.front() : entry;
        const Entry &source = *arc.find(chosen);
        string format =
            (source.archiveVersion ? "ARC V" + to_string(source.archiveVersion) + " / " : "") +
            scriptFormat(source);
        ocha_set(h, OCHA_FIELD_FORMAT, format.c_str());
        ocha_set(h, OCHA_FIELD_ENTRY, source.path.substr(path.size() + 1).c_str());
        ocha_set(h, OCHA_FIELD_METADATA, chosen.c_str());
        if (entry.empty())
            return ocha_index_only(h, "启动剧本未能到达首段对白或选项");
        cover.clear();
        theme.clear();
        for (string name : {"title_base", "title", "title_off", "menu"})
            if (arc.hasImage(name)) {
                cover = name;
                break;
            }
        for (string name : {"pl_v", "title", "bgm_title"})
            if (arc.find(name + ".ogg") || arc.find(name + ".wav")) {
                theme = name;
                break;
            }
        return OCHA_READY;
    }
};

} // namespace
} // namespace ocha::majiro

constexpr ModuleSpec spec{"majiro", "Majiro", {
    ocha_create_detector(".arc", ocha_signature("MajiroArcV1.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".arc", ocha_signature("MajiroArcV2.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".arc", ocha_signature("MajiroArcV3.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MajiroObjV1.000\0"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MajiroObjX1.000\0"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MjPlainBytecode\0"), ocha_min_size(32),
                         ocha_preview()),
}};

OCHA_MODULE("majiro", OCHA_ENGINE, ocha_register_player<ocha::majiro::Game>)
