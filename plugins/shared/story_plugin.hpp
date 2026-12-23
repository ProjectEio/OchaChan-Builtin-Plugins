#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {

bool isStoryAsset(const string &name) {
    for (const char *ext : {".txt",  ".rpy",  ".ks",   ".scr",  ".dat",    ".ini", ".cfg", ".xml",
                            ".json", ".html", ".htm",  ".nani", ".narrat", ".cst", ".ast", ".int",
                            ".pfs",  ".ttf",  ".otf",  ".png",  ".jpg",    ".jpeg", ".webp",
                            ".bmp",  ".ogg",  ".wav",  ".nsa", ".ink"})
        if (name.ends_with(ext))
            return true;
    return false;
}

bool scanLoose(Resources &arc, const char *dir, const string &root) {
    arc = {};
    namespace fs = std::filesystem;
    const fs::path base(reinterpret_cast<const char8_t *>(dir));
    const string prefix = string(dir) + "/";
    error_code ec;
    vector<string> rels;
    size_t count = 0;
    for (fs::recursive_directory_iterator
             it(base, fs::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        if (++count > 200000)
            return false;
        if (it.depth() >= 32)
            it.disable_recursion_pending();
        if (!fs::is_regular_file(it->symlink_status(ec)) || ec)
            continue;
        auto bytes = it->path().lexically_relative(base).generic_u8string();
        string rel(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        const auto name = lower(rel);
        if (!name.starts_with(root) || !isStoryAsset(name))
            continue;
        rels.push_back(std::move(rel));
    }
    if (ec || rels.empty())
        return false;
    sort(rels.begin(), rels.end());
    for (const auto &rel : rels) {
        string full = prefix + rel;
        u64 sz = fileSize(full);
        if (!sz || sz > UINT32_MAX)
            continue;
        string key = resourceName(rel);
        if (key.ends_with(".ttf") && sz <= (32u << 20) && arc.font.empty()) {
            arc.font = full;
            arc.fontSize = u32(sz);
        }
        if (key.ends_with(".txt") || key.ends_with(".rpy") || key.ends_with(".ks") ||
            key.ends_with(".scr") || key.ends_with(".nani") || key.ends_with(".narrat") ||
            key.ends_with(".cst") || key.ends_with(".ast") || key.ends_with(".ink") ||
            key.ends_with(".html") || key.ends_with(".htm") || key.ends_with(".json")) {
            arc.fingerprint =
                (arc.fingerprint ^
                 runtime::fnv1a(reinterpret_cast<const u8 *>(key.data()), key.size()) ^ u32(sz)) *
                16777619u;
        }
        arc.put(std::move(key), Entry{std::move(full), 0, u32(sz)});
    }
    return !arc.files.empty();
}

template <class VM> struct StoryGame : Reader<VM> {
    using Reader<VM>::arc;
    using Reader<VM>::path;
    using Reader<VM>::title;
    using Reader<VM>::cover;
    using Reader<VM>::theme;
    using Reader<VM>::entry;
    using Reader<VM>::player;
    using Reader<VM>::stop;

    StoryGame() : Reader<VM>(spec.id) {}

    int onParse(ocha_session h) {
        stop();
        string meta = ocha_get(h, OCHA_FIELD_METADATA);
        string selected = ocha_get(h, OCHA_FIELD_ENTRY);
        entry = resourceName(selected);
        if (meta == "source") {
            if (!scanLoose(arc, ocha_data_dir(h), rootPrefix(entry))) {
                return ocha_index_only(h, "无法读取容器文件");
            }
            if constexpr (requires { VM::mountLoose(arc, entry); })
                VM::mountLoose(arc, entry);
            if (entry.empty())
                return ocha_index_only(h, "配置中未找到可用的启动剧本");
            ocha_set(h, OCHA_FIELD_FORMAT, "明文剧本");
        } else if constexpr (requires { VM::mount(arc, h, selected, entry); }) {
            if (!VM::mount(arc, h, selected, entry)) {
                return ocha_index_only(h, "归档无效、受保护或缺少可运行的剧本");
            }
        } else {
            return ocha_index_only(h, "已匹配打包资源格式，当前模块仅支持明文剧本运行");
        }
        ocha_set(h, OCHA_FIELD_METADATA, entry.c_str());
        path = ocha_data_dir(h);
        auto script = arc.read(entry, 4u << 20);
        if (!script.empty())
            arc.fingerprint ^= runtime::fnv1a(script.data(), script.size());
        title = ocha_get(h, OCHA_FIELD_TITLE);
        cover.clear();
        theme.clear();

        player.configure(h, arc, entry, title, cover, theme);
        if (!player.start(arc, entry)) {
            return ocha_index_only(h, "剧本未能到达首段对白或选项");
        }
        if (!player.title.empty()) {
            title = player.title;
            ocha_set(h, OCHA_FIELD_TITLE, title.c_str());
        }
        return OCHA_READY;
    }
};

} // namespace
} // namespace ocha::playback
