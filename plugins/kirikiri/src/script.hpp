#pragma once
#include "archive_resources.hpp"
#include "tagged_story.hpp"
#include "xp3.hpp"

namespace ocha::playback {
namespace {
struct KiriKiri : TaggedStory {
    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        if (!safeRel(selected) || !lower(selected).ends_with(".xp3")) return false;
        auto root = string(ocha_data_dir(h)) + "/";
        const auto paths = siblingArchives(h, dirOf(selected), ".xp3");
        for (const auto &path : paths)
            if (!xp3::mount(arc, root + path)) return false;
        for (auto first : {"scenario/first.ks", "data/scenario/first.ks", "first.ks"})
            if (arc.find(first)) {
                entry = first;
                return true;
            }
        return false;
    }
    void execute(const string &line) override { runTags(line); }
};
} // namespace
} // namespace ocha::playback
