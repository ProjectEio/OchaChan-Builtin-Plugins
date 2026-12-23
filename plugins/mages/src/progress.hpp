#pragma once
#include "player.hpp"

namespace ocha::mages {
using StorySaves = ReaderSaves<StoryMark, 12>;

// The old progress file is never modified. Only migrate bookmarks which can
// actually be replayed against this version of the script and video set.
inline bool upgrade(const Book &book, const Saves &old, StorySaves &output) {
    if (old.format != 2 || old.fingerprint != book.fingerprint || old.speed > 4 ||
        any_of(begin(old.volume), end(old.volume), [](auto v) { return v > 5; }))
        return false;
    output = {};
    output.fingerprint = book.fingerprint;
    output.speed = old.speed;
    copy(begin(old.volume), end(old.volume), begin(output.volume));
    vector<pair<Bookmark, StoryMark>> converted;
    auto migrate = [&](const Bookmark &in, StoryMark &out) {
        if (!in.page)
            return;
        for (auto &[key, value] : converted) {
            if (key.page == in.page && key.count == in.count && key.answers == in.answers) {
                out = value;
                return;
            }
        }
        Player replay;
        if (replay.restore(book, "", in)) {
            out = replay.mark;
            converted.emplace_back(in, out);
        }
    };
    migrate(old.latest, output.latest);
    migrate(old.quick, output.quick);
    for (size_t i = 0; i < size(old.slots); ++i)
        migrate(old.slots[i], output.slots[i]);
    return !converted.empty() || !old.latest.page;
}

struct Progress {
    u32 fingerprint = 0;
    array<u8, 12500> lines{};
    array<u8, 27> boards{};
    u8 skipAll = 0;
    bool visit(u32 id) {
        if (id / 8 >= lines.size())
            return false;
        auto &entry = lines[id / 8];
        u8 mask = u8(1u << (id % 8));
        bool seen = entry & mask;
        entry |= mask;
        return seen;
    }
    u32 countRead() const {
        u32 result = 0;
        for (auto byte : lines)
            result += popcount(byte);
        return result;
    }
};
} // namespace ocha::mages
