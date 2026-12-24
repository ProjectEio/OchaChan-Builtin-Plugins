#pragma once
#include "archive.hpp"
#include <bit>
#include <span>

namespace ocha::majiro {
struct Value {
    int i = 0;
    string s;
    shared_ptr<const u32> arrayId;
    Value() = default;
    Value(int v) : i(v) {}
    Value(string v) : s(std::move(v)) {}
    static Value real(float x) { return Value(bit_cast<int>(x)); }
    float asReal() const { return bit_cast<float>(i); }
};

// Parameter passing and assignment preserve array identity. Cell storage is
// owned by this VM, so a copy used to inspect a menu cannot modify the game.
struct Dimensions {
    struct Array {
        weak_ptr<const u32> key;
        int type = 0;
        u32 size = 0;
        array<u32, 3> bounds{};
        unordered_map<u32, Value> cells;
    };
    u32 serial = 0;
    size_t used = 0;
    unordered_map<u32, Array> arrays;
    void collect() {
        erase_if(arrays, [&](auto &item) {
            if (!item.second.key.expired())
                return false;
            used -= item.second.cells.size();
            return true;
        });
    }
    Value *element(u32 id, span<const u32> at) {
        auto it = arrays.find(id);
        if (it == arrays.end() || it->second.size != at.size())
            return nullptr;
        auto &a = it->second;
        u32 index = 0;
        for (size_t i = 0; i < at.size(); ++i) {
            // MJO coordinates wrap independently, including negative subscripts.
            int n = int(a.bounds[i]);
            int offset = int32_t(at[i]) % n;
            if (offset < 0)
                offset += n;
            index = index * a.bounds[i] + u32(offset);
        }
        if (auto old = a.cells.find(index); old != a.cells.end())
            return &old->second;
        if (used >= 65536) {
            collect();
            if (used >= 65536)
                return nullptr;
        }
        ++used;
        return &a.cells[index];
    }
    bool run(u32 id, const vector<Value> &args, Value &ret, bool &failed) {
        static constexpr u32 operations[][3] = {
            {0x96b07aee, 0xa6ac6ccc, 0x1f57b724}, // dim_create
            {0x7fcf3c82, 0xe2413ef9, 0x5bbae511}, // dim_copy
            {0x3a49e325, 0xaab68e6d, 0x134d5585}  // dim_release
        };
        for (int op = 0; op < 3; ++op) {
            for (int type = 0; type < 3; ++type) {
                if (operations[op][type] != id)
                    continue;
                if (arrays.size() >= 128 && (arrays.size() >= 2048 || serial % 64 == 0))
                    collect();
                if (arrays.size() >= 2048 || serial == UINT32_MAX)
                    return failed = true;
                Array a;
                a.type = type;
                if (op == 0) {
                    if (args.empty() || args.size() > 3)
                        return failed = true;
                    u64 capacity = 1;
                    for (auto &v : args) {
                        if (v.i <= 0 || (capacity *= u32(v.i)) > UINT32_MAX)
                            return failed = true;
                        a.bounds[a.size++] = u32(v.i);
                    }
                } else if (op == 1) {
                    if (args.size() != 1 || !args[0].arrayId)
                        return failed = true;
                    auto it = arrays.find(*args[0].arrayId);
                    if (it == arrays.end() || it->second.type != type)
                        return failed = true;
                    if (it->second.cells.size() > 65536 - used)
                        return failed = true;
                    a = it->second;
                    used += a.cells.size();
                } else {
                    if (!args.empty())
                        return failed = true;
                    a.size = 1;
                    a.bounds[0] = 1;
                }
                ret.arrayId = make_shared<const u32>(++serial);
                a.key = ret.arrayId;
                arrays.emplace(serial, std::move(a));
                return true;
            }
        }
        return false;
    }
};
} // namespace ocha::majiro
