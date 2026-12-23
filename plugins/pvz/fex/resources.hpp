#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>
#include <cstring>

namespace pvzfex {
struct Resource {
    uint32_t type, id, offset, size;
    std::string name;
};
// Extract just the resource directory while section offsets are available.
// Use the first language variant for each (type, name) pair.
template <class Read>
bool indexResources(std::vector<Resource> &result, const std::vector<unsigned char> &bytes, uint32_t root,
                    uint32_t size, Read read) {
    using U = uint32_t;
    if (!root || !size)
        return true;
    if (root > bytes.size() || size > bytes.size() - root)
        return false;
    auto get = [&](U off, U n = 4) { return read(bytes, root + off, n); };
    U budget = 65536;
    auto walk = [&](auto &next, U dir, U level, U type, U id, std::string name) -> bool {
        if (dir > size || size - dir < 16)
            return false;
        U n = get(dir + 12, 2) + get(dir + 14, 2);
        if (n > (size - dir - 16) / 8 || n > budget)
            return false;
        budget -= n;
        for (U k = 0; k < n; ++k) {
            U row = dir + 16 + k * 8, key = get(row), child = get(row + 4);
            if (level < 2) {
                if (!(child >> 31))
                    return false;
                if (level == 1) {
                    name.clear();
                    if (key >> 31) {
                        U pos = key & 0x7fffffff;
                        if (pos > size || size - pos < 2)
                            return false;
                        U len = get(pos, 2);
                        if (len > 512 || len > (size - pos - 2) / 2)
                            return false;
                        for (U j = 0; j < len; ++j)
                            name += char(get(pos + 2 + 2 * j, 2));
                    }
                }
                if (!next(next, child & 0x7fffffff, level + 1, level ? type : key, level ? key : 0, name))
                    return false;
            } else {
                if (child > size || size - child < 16)
                    return false;
                U offset = get(child), len = get(child + 4);
                if (offset > bytes.size() || len > bytes.size() - offset)
                    return false;
                result.push_back({type, id, offset, len, name});
                break;
            }
        }
        return true;
    };
    return walk(walk, 0, 0, 0, 0, {});
}
} // namespace pvzfex
