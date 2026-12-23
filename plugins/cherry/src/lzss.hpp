#pragma once
#include "archive_index.hpp"
#include <array>

namespace cherry {
using namespace ocha::pack;
// GsWin uses the same 4096-byte LZSS window for the directory and SCW data.
inline bool expand(const vector<u8> &source, vector<u8> &dest) {
    array<u8, 4096> window{};
    size_t read = 0, write = 0, cursor = 0xfee;
    auto emit = [&](u8 c) {
        dest[write++] = c;
        window[cursor++ & 4095] = c;
    };
    while (write < dest.size()) {
        if (read == source.size())
            return false;
        unsigned flags = source[read++];
        for (int bit = 0; bit < 8 && write < dest.size(); ++bit, flags >>= 1) {
            if (read == source.size())
                return false;
            unsigned lo = source[read++];
            if (flags & 1) {
                emit(u8(lo));
            } else {
                if (read == source.size())
                    return false;
                unsigned hi = source[read++];
                unsigned offset = lo | ((hi & 0xf0) << 4);
                unsigned n = (hi & 15) + 3;
                if (n > dest.size() - write)
                    return false;
                while (n--)
                    emit(window[offset++ & 4095]);
            }
        }
    }
    return read == source.size();
}
} // namespace cherry
