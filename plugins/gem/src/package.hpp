#pragma once
#include "archive_index.hpp"

namespace gem {
// AXRe can identify the engine, but the header contains no script entry.
// The player still requires the actual database pair and every referenced file.
inline bool hasAxrHeader(const char *path) {
    unsigned char h[17];
    return ocha::runtime::readFileAt(path, 0, h, sizeof(h)) == sizeof(h) &&
           !memcmp(h, "AXRe", 4);
}
} // namespace gem
