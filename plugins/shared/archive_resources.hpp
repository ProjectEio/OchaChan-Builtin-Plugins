#pragma once
#include "archive_index.hpp"
#include "runtime/resources.hpp"
#include <functional>

namespace ocha::playback {

// Insert a validated archive entry with alias tracking into Resources.
inline bool addArchiveEntry(Resources &arc, const string &prefix, const string &rawName,
                            const string &path, u64 off, u64 sz,
                            std::function<Bytes()> unpack = {}) {
    if (arc.files.size() >= 200000 || off > UINT32_MAX || sz > UINT32_MAX)
        return false;
    string name = resourceName(prefix + rawName);
    if (!ocha_valid_path_n(name.data(), name.size())) return false;
    arc.put(std::move(name), Entry{path, u32(off), u32(sz), 0, std::move(unpack)});
    return true;
}

// Adapt any verified ocha::pack::mount* parser directly into ocha::playback::Resources.
template <auto parser>
inline bool readArchiveResources(Resources &arc, const string &path, const string &prefix = "") {
    pack::MountedPack pack;
    if (!pack::mountArchive<parser>(path.c_str(), pack))
        return false;
    size_t added = 0;
    for (const auto &e : pack.entries)
        if (addArchiveEntry(arc, prefix, e.name, path, e.offset, e.size))
            ++added;
    return added > 0;
}

// The host has already validated and indexed the paths during detection.
template <class Visit>
inline void forEachSibling(ocha_session h, string_view base, const char *suffix, Visit visit,
                           size_t limit = SIZE_MAX) {
    const char *list = ocha_list_files(h, suffix);
    char path[1025];
    while (limit && ocha_next_path(&list, path, sizeof path) > 0) {
        const string_view rel(path);
        if (rel.substr(0, rel.rfind('/') + 1) != base) continue;
        visit(path);
        --limit;
    }
}

inline vector<string> siblingArchives(ocha_session h, string_view base, const char *suffix) {
    vector<string> paths;
    forEachSibling(h, base, suffix, [&](const char *path) { paths.emplace_back(path); }, 128);
    sort(paths.begin(), paths.end());
    return paths;
}

inline void registerLooseAsset(Resources &arc, const string &rel, const string &fullPath) {
    const auto size = fileSize(fullPath);
    if (size && size <= UINT32_MAX)
        arc.files.try_emplace(resourceName(rel), Entry{fullPath, 0, u32(size)});
}

// The selected archive is required. Other archives and loose assets are optional.
template <auto mount>
inline bool mountSiblings(Resources &arc, ocha_session h, const string &selected, const string &base,
                          const char *archive, const char *script = nullptr) {
    const auto root = string(ocha_data_dir(h)) + "/";
    if (lower(selected).ends_with(archive) && !mount(arc, root + selected, base)) return false;
    forEachSibling(h, base, archive, [&](const char *path) {
        if (selected != path) mount(arc, root + path, base);
    });
    auto add = [&](const char *path) { registerLooseAsset(arc, path, root + path); };
    if (script) forEachSibling(h, base, script, add);
    for (auto suffix : {".png", ".bmp", ".jpg", ".ogg", ".wav", ".ttf"})
        forEachSibling(h, base, suffix, add);
    return true;
}

} // namespace ocha::playback
