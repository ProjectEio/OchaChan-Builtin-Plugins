#pragma once
#include <cstring>
#include <string>
#include <string_view>
#include <cstdint>
namespace pvzfex {
enum class StringOp {
#define STRING_OP(op, n, name, narrow, wide) op,
#include "msvc90.inc"
#undef STRING_OP
    Count
};
constexpr unsigned stringCount = unsigned(StringOp::Count);

// The guest owns a 28-byte string with a 4-byte allocator slot, 16 bytes
// of inline storage, size and capacity. No host std::string escapes.
template <typename Char, typename Host, typename Args>
uint32_t string90(Host &h, StringOp op, uint32_t self, Args arg) {
    using Text = std::basic_string<Char>;
    using View = std::basic_string_view<Char>;
    using U = uint32_t;
    constexpr U unit = sizeof(Char), localCapacity = 16 / unit - 1, limit = (8 << 20) / unit - 1;
    auto fail = [&]() -> U {
        h.error = true;
        h.failure = "MSVC string: invalid guest range";
        return 0;
    };
    auto data = [&](U obj) { return h.read(obj + 24) > localCapacity ? h.read(obj + 4) : obj + 4; };
    auto view = [&](U p, U n = ~0u) -> View {
        if (!n)
            return {};
        if (!h.valid(p, unit)) {
            fail();
            return {};
        }
        U max = h.remaining(p) / unit;
        const auto *raw = h.address(p, unit);
        if (!raw) {
            fail();
            return {};
        }
        if (n == ~0u) {
            U scanMax = std::min(max, limit + 1);
            if constexpr (unit == 1) {
                const void *nul = std::memchr(raw, 0, scanMax);
                if (!nul) {
                    fail();
                    return {};
                }
                n = U(static_cast<const char *>(nul) - static_cast<const char *>(raw));
            } else {
                const auto *chars = static_cast<const Char *>(raw);
                n = 0;
                while (n < scanMax && chars[n])
                    ++n;
                if (n == scanMax) {
                    fail();
                    return {};
                }
            }
        }
        if (n > max || n > limit) {
            fail();
            return {};
        }
        return View(static_cast<const Char *>(raw), n);
    };
    auto copy = [&](U p, U n = ~0u) { return Text(view(p, n)); };
    auto getView = [&](U obj) { return view(data(obj), h.read(obj + 20)); };
    auto get = [&](U obj) { return Text(getView(obj)); };
    auto init = [&](U obj) {
        if (auto p = h.address(obj, 28)) {
            std::memset(p, 0, 28);
            h.write(obj + 24, localCapacity);
        }
    };
    auto put = [&](U obj, const Text &v, U reserve = 0) -> U {
        if (h.error || v.size() > limit || reserve > limit || !h.valid(obj, 28))
            return fail();
        U capacity = h.read(obj + 24), target = std::max<U>(v.size(), reserve), p = data(obj);
        if (target > capacity) {
            U next = target | localCapacity;
            U fresh = h.heapAlloc((next + 1) * unit, false);
            if (!fresh)
                return fail();
            if (capacity > localCapacity)
                h.heapFree(p);
            p = fresh;
            h.write(obj + 4, p);
            h.write(obj + 24, next);
        }
        void *dst = h.address(p, (v.size() + 1) * unit);
        if (!dst)
            return fail();
        std::memcpy(dst, v.c_str(), (v.size() + 1) * unit);
        h.write(obj + 20, v.size());
        return obj;
    };
    using enum StringOp;
    if (op >= Join && op <= JoinCh) {
        auto l = op == JoinLeft ? copy(arg(2)) : get(arg(2));
        auto r = op == JoinRight ? copy(arg(3)) : op == JoinCh ? Text(1, Char(arg(3))) : get(arg(3));
        init(arg(1));
        return put(arg(1), l + r);
    }
    if (op == Allocator || op == AllocCopy || op == Val)
        return self;
    if (op == Allocate)
        return arg(1) <= limit ? h.heapAlloc(arg(1) * unit, false) : 0;
    if (op == Deallocate) {
        h.heapFree(arg(1));
        return 0;
    }
    if (op == MaxSize)
        return limit;
    if (op >= Less && op <= GreaterEqual) {
        auto l = op == EqualLeft || op == DiffLeft ? view(arg(1)) : getView(arg(1));
        auto r = op == EqualRight || op == DiffRight ? view(arg(2)) : getView(arg(2));
        if (h.error)
            return 0;
        if (op == Less)
            return l < r;
        if (op == LessEqual)
            return l <= r;
        if (op == Greater)
            return l > r;
        if (op == GreaterEqual)
            return l >= r;
        return op >= Diff ? l != r : l == r;
    }
    if (!h.valid(self, 28))
        return fail();
    if (op <= Repeat)
        init(self);
    switch (op) {
    case Construct:
        return self;
    case FromText:
    case AssignZ:
        return put(self, copy(arg(1)));
    case FromRange:
        return put(self, copy(arg(1), arg(2)));
    case Copy:
    case Assign:
        return put(self, get(arg(1)));
    case Repeat:
        return arg(1) <= limit ? put(self, Text(arg(1), Char(arg(2)))) : fail();
    case AssignCh:
        return put(self, Text(1, Char(arg(1))));
    case Destroy:
    case Tidy: {
        bool free = op == Destroy || arg(1);
        U n = op == Destroy ? 0 : arg(2);
        if (n > localCapacity)
            return fail();
        if (!free) {
            init(self);
            return self;
        }
        if (n == 0) {
            if (h.read(self + 24) > localCapacity)
                h.heapFree(data(self));
            init(self);
            return self;
        }
        auto bytes = copy(data(self), n);
        if (h.read(self + 24) > localCapacity)
            h.heapFree(data(self));
        init(self);
        return put(self, bytes);
    }
    case Begin:
    case End:
    case ConstBegin:
    case ConstEnd:
    case ReverseBegin:
    case ReverseEnd:
        h.write(arg(1), self);
        h.write(arg(1) + 4,
                data(self) +
                    unit * ((op == End || op == ConstEnd || op == ReverseBegin) ? h.read(self + 20) : 0));
        return arg(1);
    case Myptr:
    case CStr:
        return data(self);
    case Size:
    case Length:
        return h.read(self + 20);
    case Empty:
        return h.read(self + 20) == 0;
    case Clear:
        return put(self, {});
    case Index:
    case WriteIndex:
    case At:
        return arg(1) <= h.read(self + 20) ? data(self) + unit * arg(1) : fail();
    case Swap:
        if (!h.valid(arg(1), 28))
            return fail();
        for (U i = 4; i < 28; i += 4) {
            U tmp = h.read(self + i);
            h.write(self + i, h.read(arg(1) + i));
            h.write(arg(1) + i, tmp);
        }
        return self;
    case Compare:
        return getView(self).compare(view(arg(1)));
    case Find:
        return getView(self).find(view(arg(1)), arg(2));
    case FindCh:
        return getView(self).find(Char(arg(1)), arg(2));
    case RFind:
        return getView(self).rfind(view(arg(1), arg(3)), arg(2));
    case RFindCh:
        return getView(self).rfind(Char(arg(1)), arg(2));
    case FirstOf:
        return getView(self).find_first_of(view(arg(1)), arg(2));
    case FirstNot:
        return getView(self).find_first_not_of(view(arg(1)), arg(2));
    case LastNot:
        return getView(self).find_last_not_of(view(arg(1)), arg(2));
    default:
        break;
    }
    Text v = get(self);
    switch (op) {
    case EraseRange:
    case ReplaceRange:
    case AssignRange:
    case InsertRange: {
        U first = op == EraseRange ? 2 : 1;
        U obj = arg(first), i = arg(first + 1), end = arg(first + 3);
        i = (i - data(obj)) / unit;
        end = (end - data(obj)) / unit;
        if (op == InsertRange) {
            if (i > v.size() || arg(3) > limit)
                return fail();
            v.insert(i, arg(3), Char(arg(4)));
            return put(self, v);
        }
        if (i > end || end > h.read(obj + 20))
            return fail();
        if (op == AssignRange)
            return put(self, get(obj).substr(i, end - i));
        if (end > v.size())
            return fail();
        if (op == ReplaceRange)
            return put(self, v.replace(i, end - i, get(arg(5))));
        v.erase(i, end - i);
        put(self, v);
        h.write(arg(1), self);
        h.write(arg(1) + 4, data(self) + i * unit);
        return arg(1);
    }
    case PutAt: {
        U i = (arg(3) - data(self)) / unit;
        if (i > v.size())
            return fail();
        v.insert(i, 1, Char(arg(4)));
        put(self, v);
        h.write(arg(1), self);
        h.write(arg(1) + 4, data(self) + i * unit);
        return arg(1);
    }
    case ReplaceObj:
    case AddAt:
    case InsertN:
        if (arg(1) > v.size())
            return fail();
        if (op == ReplaceObj)
            v.replace(arg(1), arg(2), get(arg(3)));
        else if (op == AddAt)
            v.insert(arg(1), get(arg(2)));
        else if (arg(2) <= limit)
            v.insert(arg(1), arg(2), Char(arg(3)));
        else
            return fail();
        break;
    case Reserve:
        return put(self, v, arg(1));
    case Resize:
        if (arg(1) > limit)
            return fail();
        v.resize(arg(1));
        break;
    case Add:
        v += get(arg(1));
        break;
    case AddZ:
        v += copy(arg(1));
        break;
    case AddCh:
    case Push:
        v += Char(arg(1));
        break;
    case Append:
        v += copy(arg(1), arg(2));
        break;
    case AppendN:
        if (arg(1) > limit)
            return fail();
        v.append(arg(1), Char(arg(2)));
        break;
    case Substr:
        if (arg(2) > v.size())
            return fail();
        init(arg(1));
        return put(arg(1), v.substr(arg(2), arg(3)));
    case Insert:
    case Replace:
    case Erase:
        if (arg(1) > v.size())
            return fail();
        if (op == Erase)
            v.erase(arg(1), arg(2));
        if (op == Insert)
            v.insert(arg(1), copy(arg(2)));
        if (op == Replace)
            v.replace(arg(1), arg(2), copy(arg(3)));
        break;
    default:
        return fail();
    }
    return put(self, v);
}
} // namespace pvzfex
