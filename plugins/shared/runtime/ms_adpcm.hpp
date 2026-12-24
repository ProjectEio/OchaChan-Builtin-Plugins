#pragma once
#include "resources.hpp"
namespace ocha::playback {
// Microsoft ADPCM (WAVE format 2). Prediction coefficients belong to the
// file, predictors and histories to one independently decodable block.
// https://learn.microsoft.com/windows/win32/xaudio2/adpcm-overview
struct MsAdpcmState {
    int a, b, last, previous, step;
    int sample(unsigned nibble) {
        static constexpr int scale[16] = {230, 230, 230, 230, 307, 409, 512, 614,
                                          768, 614, 512, 409, 307, 230, 230, 230};
        // Signed division truncates toward zero, including for negative predictions.
        auto predicted = (int64_t(last) * a + int64_t(previous) * b) / 256;
        int error = int(nibble) - (nibble >= 8 ? 16 : 0);
        int value = int(clamp<int64_t>(predicted + error * step, -32768, 32767));
        previous = last;
        last = value;
        step = clamp((step * scale[nibble]) >> 8, 16, INT32_MAX / 768);
        return value;
    }
};

// Decode only the supplied blocks. The container selects the format and
// coefficient table, and may specify a shorter final frame count.
template <class Coefficients>
inline Bytes decodeMsAdpcm(const u8 *data, u32 bytes, u32 channels, u32 rate, u32 block, u32 frames,
                           u32 count, Coefficients coefficient) {
    if (!data || !bytes || bytes > (32u << 20) || !channels || channels > 2 || rate < 8000 ||
        rate > 192000 || block < 7 * channels || block > 65535 || !count || count > 256)
        return {};
    const u32 full = block * 2 / channels - 12, tail = bytes % block;
    if (tail && tail < 7 * channels)
        return {};
    const u64 capacity = u64(full) * (bytes / block) + (tail ? tail * 2 / channels - 12 : 0);
    // A final odd sample can be rounded up by one in a mono fact field.
    if (!capacity || capacity * channels * 2 > (64u << 20) || frames > capacity + (channels == 1))
        return {};
    frames = frames ? min(frames, u32(capacity)) : u32(capacity);
    const u32 n = frames * channels * 2;
    Bytes out(44 + n);
    memcpy(out.data(), "RIFF\0\0\0\0WAVEfmt ", 16);
    auto put = [&](size_t i, u32 x, int length = 4) {
        for (int j = 0; j < length; ++j)
            out[i + j] = u8(x >> (8 * j));
    };
    put(4, n + 36);
    put(16, 16);
    put(20, 1, 2);
    put(22, channels, 2);
    put(24, rate);
    put(28, rate * channels * 2);
    put(32, channels * 2, 2);
    put(34, 16, 2);
    memcpy(out.data() + 36, "data", 4);
    put(40, n);
    size_t cursor = 44;
    auto emit = [&](int sample) {
        if (cursor < out.size()) {
            put(cursor, u32(sample), 2);
            cursor += 2;
        }
    };
    for (u32 offset = 0; offset < bytes; offset += block) {
        auto p = data + offset;
        auto length = min(block, bytes - offset);
        MsAdpcmState state[2]{};
        for (unsigned c = 0; c < channels; ++c) {
            if (p[c] >= count)
                return {};
            auto [a, b] = coefficient(p[c]);
            auto field = [&](int i) { return int16_t(le16(p + i * channels + c * 2)); };
            state[c] = {a, b, field(3), field(5), field(1)};
            if (state[c].step < 0)
                return {};
        }
        for (unsigned c = 0; c < channels; ++c)
            emit(state[c].previous);
        for (unsigned c = 0; c < channels; ++c)
            emit(state[c].last);
        for (unsigned j = 7 * channels; j < length; ++j) {
            emit(state[0].sample(p[j] >> 4));
            emit(state[channels - 1].sample(p[j] & 15));
        }
    }
    return cursor == out.size() ? std::move(out) : Bytes{};
}

} // namespace ocha::playback
