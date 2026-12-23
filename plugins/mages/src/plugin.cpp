#include "formats.hpp"
#include "game.hpp"

namespace ocha::mages {
namespace {
int Game::onParse(ocha_session h) {
    stop();
    string file = ocha_get(h, OCHA_FIELD_ENTRY);
    if (!ocha_valid_path(file.c_str()))
        return OCHA_API_ERROR;
    if (!arc.open(h, file))
        return ocha_index_only(h, arc.error.c_str());
    if (!arc.loadStory())
        return arc.error.empty() ? OCHA_DECLINED : ocha_index_only(h, arc.error.c_str());
    if (!arc.loadFont())
        return ocha_index_only(h, "无法读取 STEINS;GATE 的 48 像素字库 FONT.PNG");
    Player first;
    bool valid = first.restore(arc, "", Bookmark{1});
    while (valid && first.filmActive())
        valid = first.step();
    if (!valid || first.text.empty())
        return ocha_index_only(h, "序章没有可读对白");
    cover = first.scene.background;
    if (cover.empty())
        return ocha_index_only(h, "bg.mpk 中缺少序章背景");
    title = "STEINS;GATE";
    theme = arc.find("bgm/0.ogg") ? "bgm/0" : "";
    string info = to_string(arc.story.size()) + " 个剧本 · " + to_string(arc.messages) +
                  " 条对白 · " + to_string(arc.mail.size()) + " 封邮件 · " +
                  to_string(arc.movies.size()) + " 段影片";
    if (ocha_set_entry(h, file.c_str(), "MAGES.", "MPK v2 / SC3", info.c_str()) ||
        ocha_set(h, OCHA_FIELD_TITLE, title.c_str()))
        return OCHA_API_ERROR;
    return OCHA_READY;
}
} // namespace
} // namespace ocha::mages

constexpr ModuleSpec spec{
    "mages",
    "MAGES.",
    {
        ocha_create_detector("script.mpk", "MAGES. MPK", ocha_signature("MPK\0\0\0\2\0"),
                             ocha_contains("SG00_01.SCX"), ocha_min_size(320), ocha_preview()),
    }};

OCHA_MODULE("mages", OCHA_ENGINE, ocha_register_player<ocha::mages::Game>)
