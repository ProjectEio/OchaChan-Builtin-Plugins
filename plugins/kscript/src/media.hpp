#pragma once
#include "script.hpp"
#include "runtime/bitmap.hpp"

namespace kscript {
using Bitmap = ocha::runtime::Bitmap;
// KGP and KSL layout follows GARbro/ArcFormats/KScript/ImageKGP.cs and ImageKSL.cs.
// Compile the declared successor graph once. A repeated tail can start at
// any record. A -1 successor ends the sequence on its last cell.
struct Timeline {
    vector<pair<u64, unsigned>> until;
    u64 cycle = 0;
    template <class T> bool compile(const vector<T> &steps) {
        if (steps.empty())
            return false;
        vector<int> entered(steps.size(), -1);
        u64 ticks = 0;
        for (int i = 0; i >= 0;) {
            if (size_t(i) >= steps.size())
                return false;
            if (entered[i] >= 0) {
                int first = entered[i];
                cycle = ticks - (first ? until[first - 1].first : 0);
                return cycle > 0;
            }
            entered[i] = int(until.size());
            if (!steps[i].ticks)
                return false;
            ticks += steps[i].ticks;
            until.emplace_back(ticks, unsigned(i));
            i = steps[i].next;
        }
        return true;
    }
    unsigned at(u64 ms) const {
        if (until.empty())
            return 0;
        auto tick = ms * 60 / 1000;
        u64 all = until.back().first;
        if (tick >= all) {
            if (!cycle)
                return until.back().second;
            tick = all - cycle + (tick - all) % cycle;
        }
        auto it = upper_bound(until.begin(), until.end(), tick,
                              [](u64 t, const auto &step) { return t < step.first; });
        return it->second;
    }
};
struct Frame {
    unsigned ticks = 0;
    int next = -1;
    unsigned cell = 0;
};
struct Art : Timeline {
    int x = 0, y = 0;
    unsigned cells = 1, w = 0, h = 0;
    vector<Frame> timeline;
    static bool png(BytesView bytes, Bitmap &bitmap) {
        if (bytes.size() < 20 || memcmp(bytes.data(), "GRPH", 4))
            return false;
        auto p = bytes.data();
        u32 units = le(p + 16), size = le(p + 8);
        u64 offset = 20 + u64(units / 16) * 24;
        if (units % 16 || offset > bytes.size() || size != bytes.size() - offset || size < 45 ||
            size > 16u << 20)
            return false;
        Bytes compressed(bytes.begin() + offset, bytes.end());
        const u8 mask = p[4] ^ p[5];
        for (auto &byte : compressed)
            byte ^= mask;
        size_t budget = 8u << 20;
        return !memcmp(compressed.data(), "\x89PNG\r\n\x1a\n", 8) &&
               !memcmp(compressed.data() + size - 8, "IEND", 4) &&
               bitmap.decode(compressed, budget);
    }
    bool parse(BytesView bytes, Bitmap &result) {
        if (!png(bytes, result))
            return false;
        auto p = bytes.data();
        unsigned count = le(p + 16) / 16;
        if (le(p + 12) != (count ? 1u : 0u) || count > 4096 || count == 1)
            return false;
        if (count) {
            x = int32_t(le(p + 20));
            y = int32_t(le(p + 24));
            cells = le(p + 28);
            if (x < -16384 || x > 16384 || y < -16384 || y > 16384 || !cells || cells >= count ||
                result.h % cells)
                return false;
            for (unsigned i = 1; i < count; ++i) {
                auto r = p + 20 + 24 * i;
                Frame frame{le(r), int32_t(le(r + 4)), le(r + 8)};
                if (!frame.ticks || frame.ticks > 36000 || frame.next < -1 ||
                    frame.next >= int(count) - 1 || frame.cell >= cells)
                    return false;
                timeline.push_back(frame);
            }
        }
        w = result.w;
        h = result.h / cells;
        return w && h && (timeline.empty() || compile(timeline));
    }
    unsigned cell(u64 time) const { return timeline.empty() ? 0 : timeline[at(time)].cell; }
};
struct Mask {
    unsigned width = 0, height = 0;
    Bytes pixels;
    bool parse(BytesView bytes) {
        if (bytes.size() < 20 || memcmp(bytes.data(), "KSLM", 4))
            return false;
        auto p = bytes.data();
        width = le(p + 12);
        height = le(p + 16);
        if (!width || !height || width > 8192 || height > 8192 || u64(width) * height > 8u << 20 ||
            bytes.size() != 20ull + u64(width) * height || le(p + 8) != width * height)
            return false;
        pixels.assign(bytes.begin() + 20, bytes.end());
        for (auto &value : pixels)
            value ^= p[4] ^ p[5];
        return true;
    }
    u8 hit(int x, int y) const {
        return unsigned(x) < width && unsigned(y) < height ? pixels[size_t(y) * width + x] : 0;
    }
};
struct Step {
    string image;
    unsigned ticks = 0;
    int next = -1;
    unsigned flags = 0;
    float sx = 0, sy = 0;
};
struct Animation : Timeline {
    vector<Step> sequence;
    bool parse(BytesView bytes) {
        if (bytes.size() < 12 || memcmp(bytes.data(), "KSAW", 4))
            return false;
        auto count = le(bytes.data() + 8);
        if (!count || count > 8192 || 12ull + 44 * count != bytes.size())
            return false;
        for (unsigned i = 0; i < count; ++i) {
            auto r = bytes.data() + 12 + i * 44;
            auto length = find(r, r + 24, 0) - r;
            auto key = lower(decode932({r, size_t(length)}));
            if (!identifier(key))
                return false;
            Step frame{key + ".kgp",
                       le(r + 24),
                       int32_t(le(r + 28)),
                       le(r + 32),
                       bit_cast<float>(le(r + 36)),
                       bit_cast<float>(le(r + 40))};
            if (!frame.ticks || frame.ticks > 36000 || frame.next < -1 ||
                frame.next >= int(count) || !isfinite(frame.sx) || !isfinite(frame.sy) ||
                frame.sx <= 0 || frame.sy <= 0 || frame.sx > 16 || frame.sy > 16)
                return false;
            sequence.push_back(std::move(frame));
        }
        return compile(sequence);
    }
};
} // namespace kscript
