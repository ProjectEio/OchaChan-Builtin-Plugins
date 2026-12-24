#pragma once
#include "runtime/reader.hpp"
#include <cerrno>
namespace ism {
struct Input {
    int x = 0, y = 0, button = 0, key = 0;
    bool operator==(const Input &) const = default;
};
struct Progress {
    static constexpr u32 limit = 2000000, maxEvents = 262144;
    u32 page = 0, offset = 0;
    struct Event {
        u32 page;
        Input state;
    };
    vector<Event> events{};
    bool valid() const {
        if (page > limit || offset >= 3600000 || (!page && offset) || events.size() > maxEvents)
            return false;
        u32 prev = 0;
        Input last;
        for (const auto &e : events) {
            const auto &i = e.state;
            if (e.page <= prev || e.page > page || i == last || u32(i.x) >= 8192 ||
                u32(i.y) >= 8192 || u32(i.button) > 7 || u32(i.key) > 255)
                return false;
            prev = e.page;
            last = i;
        }
        return true;
    }
};
struct Storage : ReaderSaves<Progress> {
    static constexpr string_view magic = "OCHAISM\x01";
    static constexpr u32 budget = 16u << 20;
    bool locked = false;
    bool valid() const {
        return speed <= 4 && volume[0] <= 5 && volume[1] <= 5 && volume[2] <= 5 && latest.valid() &&
               quick.valid() &&
               all_of(std::begin(slots), std::end(slots), [](auto &m) { return m.valid(); });
    }
    Bytes pack() const {
        if (locked || !valid())
            return {};
        Bytes data(magic.begin(), magic.end());
        auto put = [&](u32 n) {
            for (int b = 0; b < 32; b += 8)
                data.push_back(u8(n >> b));
        };
        put(fingerprint);
        for (auto n : volume)
            put(n);
        put(speed);
        for (auto m : {&latest, &quick, &slots[0], &slots[1], &slots[2]}) {
            put(m->page);
            put(m->offset);
            put(u32(m->events.size()));
            for (const auto &event : m->events) {
                auto &s = event.state;
                put(event.page);
                put(u32(s.x) | (u32(s.y) << 16));
                data.push_back(u8(s.button));
                data.push_back(u8(s.key));
            }
        }
        put(ocha::runtime::fnv1a(data.data(), u32(data.size())));
        return data;
    }
    bool parse(const Bytes &b, u32 want) {
        if (b.size() > budget || b.size() < 92)
            return false;
        if (!equal(magic.begin(), magic.end(), b.begin())) {
            // Previous single-unit ISM saves stored linear reader bookmarks.
            Saves legacy;
            if (b.size() != sizeof(legacy))
                return false;
            memcpy(&legacy, b.data(), sizeof(legacy));
            if (legacy.format != 2 || legacy.fingerprint != want)
                return false;
            auto migrate = [](Progress &pos, const Bookmark &old) {
                if (old.count || old.page > 65536)
                    return false;
                pos.page = old.page;
                return true;
            };
            if (!migrate(latest, legacy.latest) || !migrate(quick, legacy.quick))
                return false;
            for (unsigned i = 0; i < 3; ++i) {
                if (!migrate(slots[i], legacy.slots[i]))
                    return false;
                volume[i] = legacy.volume[i];
            }
            fingerprint = want;
            speed = legacy.speed;
            return valid();
        }
        auto p = b.data() + 8, end = b.data() + b.size() - 4;
        if (le(end) != ocha::runtime::fnv1a(b.data(), u32(b.size() - 4)))
            return false;
        auto next = [&]() {
            u32 v = le(p);
            p += 4;
            return v;
        };
        fingerprint = next();
        if (fingerprint != want)
            return false;
        for (auto &level : volume)
            level = next();
        speed = next();
        for (auto m : {&latest, &quick, &slots[0], &slots[1], &slots[2]}) {
            if (end - p < 12)
                return false;
            m->page = next();
            m->offset = next();
            auto n = next();
            if (n > Progress::maxEvents || n > size_t(end - p) / 10)
                return false;
            m->events.resize(n);
            for (auto &e : m->events) {
                e.page = next();
                auto xy = next();
                e.state = {int(xy & 65535), int(xy >> 16), p[0], p[1]};
                p += 2;
            }
        }
        return p == end && valid();
    }
    bool unpack(const Bytes &b, u32 want) {
        Storage temp;
        if (!temp.parse(b, want))
            return false;
        *this = std::move(temp);
        return true;
    }
    void read(const char *dir, const char *name, u32 want) {
        using namespace ocha::runtime;
        *this = {};
        fingerprint = want;
        locked = true;
        char path[2048];
        if (!dir || !*dir || !name ||
            !joinPath(path, sizeof path, dir, (string(name) + ".save").c_str()))
            return;
        auto *f = openBinary(path, "rb");
        if (!f) {
            locked = errno != ENOENT;
            return;
        }
        auto n = seekOffset(f, 0, SEEK_END) ? tellOffset(f) : 0;
        fclose(f);
        if (n < 92 || n > budget)
            return;
        Bytes b(size_t(n), u8{});
        if (loadSaveFile(dir, name, b.data(), u32(n)))
            unpack(b, want);
    }
    bool write(const char *dir, const char *name) const {
        auto bytes = pack();
        return !bytes.empty() && bytes.size() <= budget &&
               ocha::runtime::writeSaveFile(dir, name, bytes.data(), u32(bytes.size()));
    }
};
} // namespace ism
