#pragma once
#include "tagged_story.hpp"

namespace ocha::playback {
namespace {
struct Tyrano : TaggedStory {
    void execute(const string &line) override { runTags(line); }
};
} // namespace
} // namespace ocha::playback
