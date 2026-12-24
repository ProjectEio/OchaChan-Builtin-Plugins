#pragma once
#include "isd.hpp"
#include "runtime/reader.hpp"

namespace winters {
struct Disk : ReaderSaves<Mark> {
    Values global{};
    u32 checksum = 0;
    u32 sum() const {
        return ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(this),
                                    u32(sizeof(*this) - sizeof(u32)));
    }
};
static_assert(is_trivially_copyable_v<Disk> && alignof(Disk) == alignof(u32));

struct Storage : Disk {
    bool locked = false;
    static bool valid(const auto &data, u32 expected) {
        return data.fingerprint == expected && data.speed <= 4 &&
               all_of(begin(data.volume), end(data.volume), [](u32 v) { return v <= 5; });
    }
    static bool correct(const Mark &m) {
        return m.initialized <= 1 && ((m.page == 0 && !m.count) || m.valid(131072));
    }
    void read(const char *dir, const char *name, u32 expected) {
        if (!dir || !*dir)
            return;
        auto file = string(dir) + "/" + name + ".save";
        auto n = fileSize(file);
        if (!n) {
            if (auto *handle = ocha::runtime::openBinary(file.c_str(), "rb")) {
                fclose(handle);
                locked = true;
            }
            return;
        }
        locked = true;
        if (n == sizeof(Disk)) {
            Disk data;
            if (!ocha::runtime::loadSaveFile(dir, name, &data, sizeof(data)) || data.format != 3 ||
                !valid(data, expected) || data.checksum != data.sum() || !correct(data.latest) ||
                !correct(data.quick) || !all_of(begin(data.slots), end(data.slots), correct))
                return;
            static_cast<Disk &>(*this) = data;
        } else if (n == sizeof(ReaderSaves<Bookmark>)) {
            // Earlier standalone ISD saves have no persistent registers.
            ReaderSaves<Bookmark> old;
            if (!ocha::runtime::loadSaveFile(dir, name, &old, sizeof(old)) || old.format != 2 ||
                !valid(old, expected))
                return;
            auto convert = [](const Bookmark &value, Mark &converted) {
                static_cast<Bookmark &>(converted) = value;
                converted.initialized = 1;
                return correct(converted);
            };
            Disk data;
            if (!convert(old.latest, data.latest) || !convert(old.quick, data.quick))
                return;
            for (size_t i = 0; i < size(old.slots); ++i)
                if (!convert(old.slots[i], data.slots[i]))
                    return;
            data.fingerprint = expected;
            data.speed = old.speed;
            copy(begin(old.volume), end(old.volume), begin(data.volume));
            static_cast<Disk &>(*this) = data;
        } else
            return;
        locked = false;
    }
    bool write(const char *dir, const char *name) {
        if (locked || !valid(*this, fingerprint) || !correct(latest) || !correct(quick) ||
            !all_of(begin(slots), end(slots), correct))
            return false;
        format = 3;
        checksum = sum();
        return ocha::runtime::writeSaveFile(dir, name, static_cast<const Disk *>(this),
                                            sizeof(Disk));
    }
};
} // namespace winters
