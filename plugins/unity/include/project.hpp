#pragma once
#include "io.hpp"

namespace ocha::unity {

struct Project {
    const char *managersRel = nullptr;
    u32 prefix = 0;
    const char *levelRel = nullptr;
    const char *levelAbs = nullptr;
    const char *sharedAbs = nullptr;
    const char *resourcesAbs = nullptr;
    const char *infoAbs = nullptr;
    const char *metadataRel = nullptr;

    void reset() noexcept {
        managersRel = nullptr;
        prefix = 0;
        levelRel = nullptr;
        levelAbs = nullptr;
        sharedAbs = nullptr;
        resourcesAbs = nullptr;
        infoAbs = nullptr;
        metadataRel = nullptr;
    }

    bool contains(const char *relPath) const noexcept {
        if (!relPath || !managersRel)
            return false;
        for (u32 i = 0; i < prefix; ++i)
            if (!relPath[i] || relPath[i] != managersRel[i])
                return false;
        return true;
    }

    const FileIndex::Entry *playerEntry(const FileIndex &files, const char *name) const noexcept {
        char path[1025];
        const u32 n = ocha_len(name);
        if (!n || prefix + n >= sizeof(path) || !managersRel)
            return nullptr;
        for (u32 i = 0; i < prefix; ++i)
            path[i] = managersRel[i];
        for (u32 i = 0; i <= n; ++i)
            path[prefix + i] = name[i];
        const FileIndex::Entry *e = files.findExact(path);
        return (e && e->relLen == prefix + n && contains(e->rel)) ? e : nullptr;
    }

    const char *playerFile(const FileIndex &files, const char *name) const noexcept {
        const auto *e = playerEntry(files, name);
        return e ? e->abs : nullptr;
    }

    int discover(const FileIndex &files) noexcept {
        reset();
        constexpr const char *marker = "globalgamemanagers";
        constexpr u32 markerLen = 18;
        const char *root = nullptr;
        for (u32 i = 0; i < files.count; ++i) {
            const char *rel = files.entries[i].rel;
            if (!ocha_suffix(rel, marker))
                continue;
            const u32 p = files.entries[i].relLen - markerLen;
            if (p && rel[p - 1] != '/')
                continue;
            if (root)
                return 0; // Ambiguous multi-player archive.
            root = rel;
            prefix = p;
        }
        if (!root)
            return 0;
        managersRel = root;
        if (const auto *e = playerEntry(files, "level0")) {
            levelRel = e->rel;
            levelAbs = e->abs;
        }
        sharedAbs = playerFile(files, "sharedassets0.assets");
        resourcesAbs = playerFile(files, "resources.assets");
        infoAbs = playerFile(files, "app.info");
        if (const auto *e = playerEntry(files, "il2cpp_data/Metadata/global-metadata.dat"))
            metadataRel = e->rel;
        return 1;
    }
};

} // namespace ocha::unity
