#pragma once
#include "machine.hpp"
#include "runtime/reader.hpp"
#include <cerrno>

namespace flyingshine {
struct Storage : ReaderSaves<Mark> {
    vector<int32_t> profile;
    bool locked = false;
    static constexpr size_t maxBytes = 128u << 10;
    static constexpr string_view tag = "OCHADSF\1";

    static bool valid(const Mark &mark) {
        if (mark.intro)
            return false;
        if (!mark.page)
            return mark.initial.empty() && mark.answers.empty();
        return mark.valid() &&
               all_of(mark.answers.begin(), mark.answers.end(), [](u8 x) { return x < 8; });
    }
    bool settings() const {
        return profile.size() <= 1024 && speed <= 4 &&
               all_of(begin(volume), end(volume), [](u32 x) { return x <= 5; });
    }
    void update(const Program &p) {
        profile.clear();
        for (auto &id : p.globals)
            profile.push_back(p.profile.at(id));
    }
    bool install(Program &p) const {
        if (profile.empty())
            return true;
        if (profile.size() != p.globals.size())
            return false;
        for (size_t i = 0; i < profile.size(); ++i)
            p.profile.at(p.globals[i]) = profile[i];
        return true;
    }
    Bytes pack() const {
        if (locked || !settings())
            return {};
        Bytes b(tag.begin(), tag.end());
        auto put = [&](u32 n) {
            for (int i = 0; i < 4; ++i)
                b.push_back(u8(n >> (8 * i)));
        };
        auto bank = [&](auto &v) {
            put(u32(v.size()));
            for (auto n : v)
                put(u32(n));
        };
        put(fingerprint);
        for (auto v : volume)
            b.push_back(u8(v));
        b.push_back(u8(speed));
        bank(profile);
        for (auto m : {&latest, &quick, &slots[0], &slots[1], &slots[2]}) {
            if (!valid(*m))
                return {};
            put(m->page);
            put(u32(m->answers.size()));
            b.insert(b.end(), m->answers.begin(), m->answers.end());
            bank(m->initial);
        }
        put(ocha::runtime::fnv1a(b.data(), u32(b.size())));
        return b;
    }
    bool parse(const Bytes &b, u32 expected) {
        if (b.size() < 84 || b.size() > maxBytes)
            return false;
        if (memcmp(b.data(), tag.data(), tag.size())) {
            // Old standalone games used the fixed, 256-answer reader record.
            if (b.size() != sizeof(ReaderSaves<Bookmark>))
                return false;
            ReaderSaves<Bookmark> old;
            memcpy(&old, b.data(), b.size());
            if (old.format != 2 || old.fingerprint != expected)
                return false;
            fingerprint = expected;
            speed = old.speed;
            copy(begin(old.volume), end(old.volume), begin(volume));
            auto copyMark = [](const Bookmark &a, Mark &m) {
                if (a.count > a.answers.size())
                    return false;
                m.page = a.page;
                m.answers.assign(a.answers.begin(), a.answers.begin() + a.count);
                return valid(m);
            };
            if (!settings() || !copyMark(old.latest, latest) || !copyMark(old.quick, quick))
                return false;
            for (unsigned i = 0; i < 3; ++i)
                if (!copyMark(old.slots[i], slots[i]))
                    return false;
            return true;
        }
        auto end = b.size() - 4;
        if (le(b.data() + end) != ocha::runtime::fnv1a(b.data(), u32(end)))
            return false;
        size_t pos = tag.size();
        auto get = [&]() {
            auto n = le(b.data() + pos);
            pos += 4;
            return n;
        };
        fingerprint = get();
        if (fingerprint != expected)
            return false;
        for (auto &v : volume)
            v = b[pos++];
        speed = b[pos++];
        auto bank = [&](auto &v) {
            if (end - pos < 4)
                return false;
            auto size = get();
            if (size > 1024 || size > (end - pos) / 4)
                return false;
            v.resize(size);
            for (auto &n : v)
                n = int32_t(get());
            return true;
        };
        if (!bank(profile) || !settings())
            return false;
        for (auto m : {&latest, &quick, &slots[0], &slots[1], &slots[2]}) {
            if (end - pos < 8)
                return false;
            m->page = get();
            auto n = get();
            if (n > 16384 || n > end - pos)
                return false;
            m->answers.assign(b.begin() + pos, b.begin() + pos + n);
            pos += n;
            if (!bank(m->initial) || !valid(*m))
                return false;
        }
        return pos == end;
    }
    void read(const char *dir, const char *name, u32 expected) {
        *this = {};
        fingerprint = expected;
        locked = true;
        using namespace ocha::runtime;
        char path[2048];
        if (!dir || !name || !joinPath(path, sizeof(path), dir, (string(name) + ".save").c_str()))
            return;
        errno = 0;
        auto f = openBinary(path, "rb");
        if (!f) {
            locked = errno != ENOENT;
            return;
        }
        auto n = seekOffset(f, 0, SEEK_END) ? tellOffset(f) : 0;
        fclose(f);
        if (n < 84 || n > maxBytes)
            return;
        Bytes data(size_t(n), 0);
        Storage loaded;
        if (loadSaveFile(dir, name, data.data(), u32(n)) && loaded.parse(data, expected))
            *this = std::move(loaded);
    }
    bool write(const char *dir, const char *name) const {
        auto data = pack();
        return !data.empty() && data.size() <= maxBytes &&
               ocha::runtime::writeSaveFile(dir, name, data.data(), u32(data.size()));
    }
};
} // namespace flyingshine
