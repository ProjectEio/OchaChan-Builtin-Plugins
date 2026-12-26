#pragma once
#include "audio.hpp"
#include "project.hpp"
#include "serialized.hpp"
#include "textures.hpp"

namespace ocha::unity {

struct Ref {
    u32 name = 0;
    u32 variant = 0;
    u32 lo = 0;
    u32 hi = 0;
    u32 width = 0;
    u32 height = 0;
    u32 format = 0;
    int x = 0;
    int y = 0;
    float scale = 1.0f;
    int order = 0;
    const char *file = nullptr; // Absolute path for textures, string value for aliases.
};

struct ResourceTable {
    static constexpr u32 kMask = 16383u;
    static constexpr u32 kAudioMask = 8191u;

    Ref *table = nullptr;
    AudioRef *audioTable = nullptr;
    u32 *audioKeys = nullptr;
    Archive resources{};
    Archive shared{};
    Archive level{};
    TextureCache cache{};
    const char *sharedPath = nullptr;

    void reset(GpuRenderer &gpu) noexcept {
        cache.reset(gpu);
        table = nullptr;
        audioTable = nullptr;
        audioKeys = nullptr;
        resources.reset();
        shared.reset();
        level.reset();
        sharedPath = nullptr;
    }

    static u32 stemHash(const char *s, u32 n) noexcept {
        u32 first = 0, last = n;
        for (u32 i = 0; i < n; ++i) {
            if (s[i] == '/' || s[i] == '\\') {
                first = i + 1;
                last = n;
            } else if (s[i] == '.') {
                last = i;
            }
        }
        u32 result = 2166136261u;
        for (u32 i = first; i < last; ++i)
            result = (result ^ static_cast<u8>(lowerChar(s[i]))) * 16777619u;
        return result;
    }

    Ref *slot(u32 a, u32 b, bool insert) noexcept {
        if (!a || !table)
            return nullptr;
        u32 i = (a * 31u + b) & kMask;
        for (u32 n = 0; n <= kMask; ++n, i = (i + 1u) & kMask) {
            Ref *r = table + i;
            if (!r->name) {
                if (!insert)
                    return nullptr;
                r->name = a;
                r->variant = b;
            }
            if (r->name == a && r->variant == b)
                return r;
        }
        return nullptr;
    }

    const Ref *lookup(const char *name, const char *variant) const noexcept {
        return lookup(keyHash(name), keyHash(variant));
    }

    const Ref *lookup(u32 name, u32 variant) const noexcept {
        return const_cast<ResourceTable *>(this)->slot(name, variant, false);
    }

    Ref *add(const char *name, const char *variant) noexcept {
        return slot(keyHash(name), keyHash(variant), true);
    }

    AudioRef *audioSlot(u32 key, bool insert) noexcept {
        if (!key || !audioTable || !audioKeys)
            return nullptr;
        u32 i = key & kAudioMask;
        for (u32 n = 0; n <= kAudioMask; ++n, i = (i + 1u) & kAudioMask) {
            if (!audioKeys[i]) {
                if (!insert)
                    return nullptr;
                audioKeys[i] = key;
            }
            if (audioKeys[i] == key)
                return audioTable + i;
        }
        return nullptr;
    }

    const AudioRef *lookupAudio(const char *name) const noexcept {
        if (!name || !*name)
            return nullptr;
        auto *self = const_cast<ResourceTable *>(this);
        const u32 stem = stemHash(name, ocha_len(name));
        if (const AudioRef *a = self->audioSlot(stem, false))
            return a;
        if (const Ref *alias = lookup(name, "sound"))
            if (alias->file)
                return self->audioSlot(stemHash(alias->file, ocha_len(alias->file)), false);
        return nullptr;
    }

    // Index Unity v22 AudioClip (type 83) objects pointing into *.resource FSB5 streams.
    void indexAudioClips(const FileIndex &files, const Project &proj, Archive &a) noexcept {
        const char *stream = nullptr;
        for (u32 i = 0; i < a.count; ++i) {
            Object *o = a.items + i;
            if (o->type != 83 || o->size < 64)
                continue;
            u8 *s = o->data;
            const u32 n = le(s);
            if (!n || n > o->size - 60)
                continue;
            u32 p = aligned4(4 + n);
            if (p + 36 > o->size)
                continue;
            const u32 loadType = le(s + p);
            const u32 channels = le(s + p + 4);
            const u32 sampleRate = le(s + p + 8);
            const float lengthSec = real(s + p + 16);
            p += 32; // loadType, channels, frequency, bits, length, preload, legacy, ambisonic
            const u32 nameLen = le(s + p);
            p += 4;
            if (!nameLen || nameLen >= 512 || p + nameLen > o->size)
                continue;
            char resName[512];
            for (u32 j = 0; j < nameLen; ++j)
                resName[j] = static_cast<char>(s[p + j]);
            resName[nameLen] = 0;
            p = aligned4(p + nameLen);
            if (p + 16 > o->size)
                continue;
            const u64 offset = static_cast<u64>(le(s + p)) | (static_cast<u64>(le(s + p + 4)) << 32);
            const u32 size = le(s + p + 8);
            if (!size || !channels || !sampleRate)
                continue;
            if (!stream || !ocha_suffix(stream, resName))
                stream = proj.playerFile(files, resName);
            if (!stream)
                continue;
            const u32 id = stemHash(reinterpret_cast<const char *>(s + 4), n);
            if (AudioRef *dst = audioSlot(id, true)) {
                dst->file = stream;
                dst->offset = offset;
                dst->size = size;
                dst->channels = channels;
                dst->sampleRate = sampleRate;
                dst->lengthSec = lengthSec;
                dst->loadType = loadType;
            }
        }
    }

    void indexTextures(const FileIndex &files, const Project &proj, Archive &a, bool linkIds) noexcept {
        const char *stream = nullptr;
        const u32 texVariant = keyHash("texture");
        const u32 idVariant = keyHash("texture-id");
        for (u32 i = 0; i < a.count; ++i) {
            Object *o = a.items + i;
            if (o->type != 28 || o->size < 112)
                continue;
            u8 *s = o->data;
            const u32 n = le(s);
            if (n > o->size - 112)
                continue;
            const u32 p = aligned4(4 + n);
            if (p + 104 > o->size)
                continue;
            const u32 width = le(s + p + 8);
            const u32 height = le(s + p + 12);
            const u32 fmt = le(s + p + 24);
            const u32 len = le(s + p + 100);
            if (!len || len > o->size - p - 104 || len >= 512 || !width || !height)
                continue;
            if (fmt != 3 && fmt != 4 && fmt != 10 && fmt != 12)
                continue;
            char name[512];
            for (u32 j = 0; j < len; ++j)
                name[j] = static_cast<char>(s[p + 104 + j]);
            name[len] = 0;
            if (!stream || !ocha_suffix(stream, name))
                stream = proj.playerFile(files, name);
            if (!stream)
                continue;
            const u32 id = stemHash(reinterpret_cast<const char *>(s + 4), n);
            Ref *r = slot(id, texVariant, true);
            if (!r)
                continue;
            r->width = width;
            r->height = height;
            r->format = fmt;
            r->file = stream;
            r->lo = le(s + p + 88);
            r->hi = le(s + p + 92);
            if (linkIds) {
                if (Ref *link = slot(o->id, idVariant, true))
                    link->lo = id;
            }
        }
    }

    void aliasImage(const char *name, const char *variant, const char *file, int x, int y,
                    float scale = 1.0f) noexcept {
        if (!name || !*name || !file || !*file)
            return;
        const Ref *tex = slot(stemHash(file, ocha_len(file)), keyHash("texture"), false);
        if (!tex)
            return;
        if (Ref *r = add(name, variant)) {
            r->file = tex->file;
            r->lo = tex->lo;
            r->hi = tex->hi;
            r->format = tex->format;
            r->width = tex->width;
            r->height = tex->height;
            r->x = x;
            r->y = y;
            r->scale = scale > 0.0f ? scale : 1.0f;
        }
    }

    const Ref *sprite(u32 id) const noexcept {
        Object *o = shared.find(id);
        if (!o || o->type != 213 || o->size < 116)
            return nullptr;
        const u32 n = le(o->data);
        if (n > o->size - 116)
            return nullptr;
        const u32 offset = aligned4(4 + n) + 100;
        if (offset + 12 > o->size)
            return nullptr;
        auto *self = const_cast<ResourceTable *>(this);
        if (const Ref *r = self->slot(le(o->data + offset + 4), keyHash("texture-id"), false))
            return self->slot(r->lo, keyHash("texture"), false);
        return self->slot(stemHash(reinterpret_cast<const char *>(o->data + 4), n), keyHash("texture"),
                          false);
    }

    void drawImage(GpuRenderer &gpu, const Ref *r, float x, float y, float w, float height,
                   u32 tint = 0xffffffffu, bool flipX = false) noexcept {
        if (!r || !r->width || !r->file)
            return;
        cache.drawTo(gpu, r->file, (static_cast<u64>(r->hi) << 32) | r->lo, r->width, r->height,
                     r->format, x, y, w, height, tint, flipX);
    }

    bool load(Arena &arena, const FileIndex &files, const Project &proj) noexcept {
        table = static_cast<Ref *>(arena.alloc((kMask + 1u) * sizeof(Ref)));
        audioTable = static_cast<AudioRef *>(arena.alloc((kAudioMask + 1u) * sizeof(AudioRef)));
        audioKeys = static_cast<u32 *>(arena.alloc((kAudioMask + 1u) * sizeof(u32)));
        if (!table || !audioTable || !audioKeys)
            return false;
        sharedPath = proj.sharedAbs;
        if (!shared.open(arena, sharedPath) ||
            (proj.resourcesAbs && !resources.open(arena, proj.resourcesAbs)) ||
            !level.open(arena, proj.levelAbs))
            return false;
        indexTextures(files, proj, resources, false);
        indexTextures(files, proj, shared, true);
        indexAudioClips(files, proj, resources);
        indexAudioClips(files, proj, shared);
        return true;
    }
};

} // namespace ocha::unity
