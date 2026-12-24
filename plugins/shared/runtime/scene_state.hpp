#pragma once
#include "resources.hpp"
#include <cmath>

namespace ocha::playback {
struct Choice {
    string label;
    int result;
    float x = 0, y = 0, w = 0, h = 0;
};

struct Sprite {
    string file;
    float x = 0, y = 0, scale = 1, rotation = 0, alpha = 1;
    bool flip = false, centered = false;
    float offsetX = 0, offsetY = 0, scaleX = 1, scaleY = 1;
    float brightness = 1, contrast = 1, saturation = 1;
    int z = INT32_MIN;
    float width = 0, height = 0, anchorX = -1, anchorY = -1;
    bool hidden = false, flipY = false;
    unsigned cells = 1, cell = 0;
    unsigned interval = 0, loop = 3;
    u32 tint = 0xffffff;
    unsigned frame(u64 elapsed) const {
        if (!interval || cells < 2 || loop >= 3) return cell;
        auto n = elapsed / interval;
        if (loop == 1) return unsigned(min<u64>(n, cells - 1));
        if (loop == 2) {
            unsigned period = (cells - 1) * 2, i = unsigned(n % period);
            return i < cells ? i : period - i;
        }
        return unsigned(n % cells);
    }
    bool playing(u64 elapsed) const {
        return !hidden && interval && cells > 1 && loop < 3 &&
               (loop != 1 || elapsed / interval < cells - 1);
    }
};
struct Keyframe {
    Sprite sprite;
    int endMs;
    bool linear;
};
struct Scene {
    string background, actor, overlay, face, music, voice, effect;
    map<int, Sprite> sprites;
    map<int, Sprite> entrances;
    map<int, vector<Keyframe>> tracks;
    int fadeMs = 0, motionMs = 0, shakeMs = 0;
    float shakeX = 0, shakeY = 0;
    bool linear = false;
    int duration() const { return (std::max)({fadeMs, motionMs, shakeMs}); }
    bool stopEffect = false;
    u32 clearColor = 0xff0b101b;
    bool animate(int slot, const Sprite &target, int durationMs, bool straight) {
        auto &frames = tracks[slot];
        if (frames.size() >= 129 || tracks.size() > 64) return false;
        auto &current = sprites[slot];
        if (frames.empty()) frames.push_back({current, 0, true});
        int end = min(60000, frames.back().endMs + clamp(durationMs, 0, 10000));
        frames.push_back({target, end, straight});
        motionMs = max(motionMs, end);
        current = target;
        return true;
    }
    void remove(int slot) {
        sprites.erase(slot);
        tracks.erase(slot);
        entrances.erase(slot);
    }
    void setBackground(const string &name) {
        background = name;
        actor.clear();
        overlay.clear();
        face.clear();
        sprites.clear();
        entrances.clear();
        tracks.clear();
    }
};

struct Bookmark {
    static constexpr size_t maxAnswers = 256;
    u32 page = 0, count = 0;
    array<u8, maxAnswers> answers{};

    bool valid(size_t pageLimit, size_t answerLimit = maxAnswers) const {
        return page && page <= pageLimit && count <= answerLimit;
    }

    bool replayLinear(auto &player) const {
        while (player.mark.page < page)
            if (!player.step()) return false;
        return true;
    }

    bool replayChoices(auto &player) const {
        const auto &current = player.mark;
        while (current.page < page) {
            int pick = -1;
            if (!player.choices.empty()) {
                if (current.count >= count) return false;
                pick = answers.at(current.count);
            }
            if (!player.step(pick)) return false;
        }
        return current.count == count;
    }
};

} // namespace ocha::playback
