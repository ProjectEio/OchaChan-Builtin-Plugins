#pragma once
#include "archive_index.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"
#include <cctype>
#include <cstdlib>

// Ren'Py RPA-2.0 / RPA-3.0 / RPA-3.2 archive mounter (per Lattyware/unrpa).
// Uses Mark Adler's puff RFC1951 inflate + a strict, safe, zero-exec Python pickle
// subset parser accepting only dict[str, list[tuple[int, int, bytes?]]].
namespace ocha::playback::rpa {

struct PickleReader {
    const u8 *p, *end;
    struct Item {
        enum Kind { None, Int, Str, Bytes, Tuple, List, Dict, Mark } kind = None;
        long long i = 0;
        string s{};
        vector<Item> list{};
        vector<pair<string, Item>> dict{};
    };
    vector<Item> stack{};
    vector<Item> memo{};
    size_t steps = 0;

    bool readBytes(size_t n, const u8 *&out) {
        if (n > size_t(end - p))
            return false;
        out = p;
        p += n;
        return true;
    }
    bool readLine(string &out) {
        out.clear();
        while (p < end) {
            char c = char(*p++);
            if (c == '\n')
                return true;
            if (c != '\r')
                out += c;
            if (out.size() > 4096)
                return false;
        }
        return false;
    }
    bool readU32(u32 &out) {
        const u8 *b = nullptr;
        if (!readBytes(4, b))
            return false;
        out = le(b);
        return true;
    }
    bool readU16(unsigned &out) {
        const u8 *b = nullptr;
        if (!readBytes(2, b))
            return false;
        out = le16(b);
        return true;
    }
    bool popMark(vector<Item> &out) {
        out.clear();
        for (size_t i = stack.size(); i-- > 0;) {
            if (stack[i].kind == Item::Mark) {
                out.assign(make_move_iterator(stack.begin() + long(i) + 1),
                           make_move_iterator(stack.end()));
                stack.resize(i);
                return true;
            }
        }
        return false;
    }
    bool setItem(Item &dict, Item key, Item val) {
        if (dict.kind != Item::Dict || (key.kind != Item::Str && key.kind != Item::Bytes))
            return false;
        dict.dict.emplace_back(std::move(key.s), std::move(val));
        return true;
    }
    static Item makeKind(Item::Kind k) {
        Item it;
        it.kind = k;
        return it;
    }
    static Item makeInt(long long v) {
        Item it;
        it.kind = Item::Int;
        it.i = v;
        return it;
    }
    static Item makeStr(Item::Kind k, const u8 *b, size_t n) {
        Item it;
        it.kind = k;
        it.s.assign(reinterpret_cast<const char *>(b), n);
        return it;
    }
    bool parse(Item &root) {
        while (p < end) {
            if (++steps > 2000000 || stack.size() > 65536)
                return false;
            u8 op = *p++;
            switch (op) {
            case 0x80: // PROTO
                if (p >= end)
                    return false;
                ++p;
                break;
            case 0x95: { // FRAME
                const u8 *b = nullptr;
                if (!readBytes(8, b))
                    return false;
                break;
            }
            case '.': // STOP
                if (stack.size() != 1)
                    return false;
                root = std::move(stack.back());
                return true;
            case '(': // MARK
                stack.push_back(makeKind(Item::Mark));
                break;
            case '}': // EMPTY_DICT
                stack.push_back(makeKind(Item::Dict));
                break;
            case ']': // EMPTY_LIST
                stack.push_back(makeKind(Item::List));
                break;
            case ')': // EMPTY_TUPLE
                stack.push_back(makeKind(Item::Tuple));
                break;
            case 'K': // BININT1
                if (p >= end)
                    return false;
                stack.push_back(makeInt(*p++));
                break;
            case 'M': { // BININT2
                unsigned v = 0;
                if (!readU16(v))
                    return false;
                stack.push_back(makeInt(v));
                break;
            }
            case 'J': { // BININT
                u32 v = 0;
                if (!readU32(v))
                    return false;
                stack.push_back(makeInt(static_cast<int32_t>(v)));
                break;
            }
            case 'I': { // INT (ASCII decimal)
                string ln;
                if (!readLine(ln))
                    return false;
                stack.push_back(makeInt(strtoll(ln.c_str(), nullptr, 10)));
                break;
            }
            case 0x8a: { // LONG1
                if (p >= end)
                    return false;
                u8 n = *p++;
                if (n > 8 || size_t(end - p) < n)
                    return false;
                long long v = 0;
                for (u8 i = 0; i < n; ++i)
                    v |= (static_cast<long long>(p[i]) << (8 * i));
                p += n;
                stack.push_back(makeInt(v));
                break;
            }
            case 'X': { // BINUNICODE
                u32 n = 0;
                const u8 *b = nullptr;
                if (!readU32(n) || n > 4096 || !readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Str, b, n));
                break;
            }
            case 0x8c: { // SHORT_BINUNICODE
                if (p >= end)
                    return false;
                u8 n = *p++;
                const u8 *b = nullptr;
                if (!readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Str, b, n));
                break;
            }
            case 'U': { // SHORT_BINSTRING
                if (p >= end)
                    return false;
                u8 n = *p++;
                const u8 *b = nullptr;
                if (!readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Str, b, n));
                break;
            }
            case 'C': { // SHORT_BINBYTES
                if (p >= end)
                    return false;
                u8 n = *p++;
                const u8 *b = nullptr;
                if (!readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Bytes, b, n));
                break;
            }
            case 'B': { // BINBYTES
                u32 n = 0;
                const u8 *b = nullptr;
                if (!readU32(n) || n > 65536 || !readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Bytes, b, n));
                break;
            }
            case 'T': { // BINSTRING
                u32 n = 0;
                const u8 *b = nullptr;
                if (!readU32(n) || n > 4096 || !readBytes(n, b))
                    return false;
                stack.push_back(makeStr(Item::Str, b, n));
                break;
            }
            case 0x85: { // TUPLE1
                if (stack.empty())
                    return false;
                Item t = makeKind(Item::Tuple);
                t.list.push_back(std::move(stack.back()));
                stack.pop_back();
                stack.push_back(std::move(t));
                break;
            }
            case 0x86: { // TUPLE2
                if (stack.size() < 2)
                    return false;
                Item t = makeKind(Item::Tuple);
                t.list.push_back(std::move(stack[stack.size() - 2]));
                t.list.push_back(std::move(stack.back()));
                stack.resize(stack.size() - 2);
                stack.push_back(std::move(t));
                break;
            }
            case 0x87: { // TUPLE3
                if (stack.size() < 3)
                    return false;
                Item t = makeKind(Item::Tuple);
                t.list.push_back(std::move(stack[stack.size() - 3]));
                t.list.push_back(std::move(stack[stack.size() - 2]));
                t.list.push_back(std::move(stack.back()));
                stack.resize(stack.size() - 3);
                stack.push_back(std::move(t));
                break;
            }
            case 't': { // TUPLE
                vector<Item> items;
                if (!popMark(items))
                    return false;
                Item t = makeKind(Item::Tuple);
                t.list = std::move(items);
                stack.push_back(std::move(t));
                break;
            }
            case 'l': { // LIST
                vector<Item> items;
                if (!popMark(items))
                    return false;
                Item l = makeKind(Item::List);
                l.list = std::move(items);
                stack.push_back(std::move(l));
                break;
            }
            case 'd': { // DICT
                vector<Item> items;
                if (!popMark(items) || items.size() % 2 != 0)
                    return false;
                Item d = makeKind(Item::Dict);
                for (size_t i = 0; i < items.size(); i += 2)
                    if (!setItem(d, std::move(items[i]), std::move(items[i + 1])))
                        return false;
                stack.push_back(std::move(d));
                break;
            }
            case 'a': { // APPEND
                if (stack.size() < 2)
                    return false;
                Item v = std::move(stack.back());
                stack.pop_back();
                if (stack.back().kind != Item::List)
                    return false;
                stack.back().list.push_back(std::move(v));
                break;
            }
            case 'e': { // APPENDS
                vector<Item> items;
                if (!popMark(items) || stack.empty() || stack.back().kind != Item::List)
                    return false;
                for (auto &it : items)
                    stack.back().list.push_back(std::move(it));
                break;
            }
            case 's': { // SETITEM
                if (stack.size() < 3)
                    return false;
                Item v = std::move(stack.back());
                stack.pop_back();
                Item k = std::move(stack.back());
                stack.pop_back();
                if (!setItem(stack.back(), std::move(k), std::move(v)))
                    return false;
                break;
            }
            case 'u': { // SETITEMS
                vector<Item> items;
                if (!popMark(items) || items.size() % 2 != 0 || stack.empty() ||
                    stack.back().kind != Item::Dict)
                    return false;
                for (size_t i = 0; i < items.size(); i += 2)
                    if (!setItem(stack.back(), std::move(items[i]), std::move(items[i + 1])))
                        return false;
                break;
            }
            case 'q': { // BINPUT
                if (p >= end || stack.empty())
                    return false;
                u8 idx = *p++;
                if (memo.size() <= idx)
                    memo.resize(idx + 1);
                memo[idx] = stack.back();
                break;
            }
            case 'r': { // LONG_BINPUT
                u32 idx = 0;
                if (!readU32(idx) || idx > 65536 || stack.empty())
                    return false;
                if (memo.size() <= idx)
                    memo.resize(idx + 1);
                memo[idx] = stack.back();
                break;
            }
            case 0x94: // MEMOIZE
                if (stack.empty() || memo.size() > 65536)
                    return false;
                memo.push_back(stack.back());
                break;
            case 'h': { // BINGET
                if (p >= end)
                    return false;
                u8 idx = *p++;
                if (idx >= memo.size())
                    return false;
                stack.push_back(memo[idx]);
                break;
            }
            case 'j': { // LONG_BINGET
                u32 idx = 0;
                if (!readU32(idx) || idx >= memo.size())
                    return false;
                stack.push_back(memo[idx]);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }
};

inline bool mount(Resources &arc, const string &path) {
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 size = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    char hdr[64]{};
    bool ok = size > 16 && runtime::seekOffset(f, 0, SEEK_SET) &&
              fgets(hdr, sizeof(hdr), f) != nullptr;
    if (!ok) {
        fclose(f);
        return false;
    }
    int version = 0;
    unsigned long long idxOff = 0, key = 0;
    if (!memcmp(hdr, "RPA-3.0 ", 8) || !memcmp(hdr, "RPA-3.2 ", 8)) {
        version = 3;
        if (sscanf(hdr + 8, "%llx %llx", &idxOff, &key) != 2) {
            fclose(f);
            return false;
        }
    } else if (!memcmp(hdr, "RPA-2.0 ", 8)) {
        version = 2;
        if (sscanf(hdr + 8, "%llx", &idxOff) != 1) {
            fclose(f);
            return false;
        }
    } else {
        fclose(f);
        return false;
    }
    if (idxOff >= size || size - idxOff > (32ull << 20)) {
        fclose(f);
        return false;
    }
    size_t compLen = size_t(size - idxOff);
    Bytes comp(compLen);
    ok = runtime::seekOffset(f, idxOff, SEEK_SET) && fread(comp.data(), 1, compLen, f) == compLen;
    fclose(f);
    if (!ok)
        return false;
    Bytes raw;
    if (!codec::inflateZlib(comp, raw))
        return false;
    PickleReader pr{raw.data(), raw.data() + raw.size(), {}, {}, 0};
    PickleReader::Item root;
    if (!pr.parse(root) || root.kind != PickleReader::Item::Dict)
        return false;
    for (const auto &[rawName, val] : root.dict) {
        if (arc.files.size() >= 200000)
            return false;
        if (val.kind != PickleReader::Item::List || val.list.empty())
            continue;
        const auto &tup = val.list.front();
        if (tup.kind != PickleReader::Item::Tuple || tup.list.size() < 2 ||
            tup.list[0].kind != PickleReader::Item::Int ||
            tup.list[1].kind != PickleReader::Item::Int)
            continue;
        u64 off = static_cast<u64>(tup.list[0].i) ^ (version == 3 ? key : 0ull);
        u64 len = static_cast<u64>(tup.list[1].i) ^ (version == 3 ? key : 0ull);
        string prefix = (tup.list.size() >= 3 && tup.list[2].kind == PickleReader::Item::Bytes)
                            ? tup.list[2].s
                            : "";
        if (off > size || len > size - off || len > UINT32_MAX || len + prefix.size() > (128u << 20))
            continue;
        string name = resourceName(rawName);
        if (!ocha_valid_path_n(name.data(), name.size()))
            continue;
        Entry entry{path, u32(off), u32(len + prefix.size())};
        if (!prefix.empty()) {
            entry.unpack = [path, off, len, prefix] {
                Bytes out(prefix.size() + size_t(len));
                memcpy(out.data(), prefix.data(), prefix.size());
                if (len && runtime::readFileAt(path.c_str(), off, out.data() + prefix.size(),
                                               u32(len)) != int(len))
                    return Bytes{};
                return out;
            };
        }
        arc.put(std::move(name), std::move(entry));
    }
    return !arc.files.empty();
}

} // namespace ocha::playback::rpa
