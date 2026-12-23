#pragma once
#include "json_mini.hpp"

namespace vnmaker {
using namespace ocha::playback;
using Json = json_mini::Value;

inline const Json &get(const Json &obj, string_view key) {
    static const Json none;
    const auto *v = obj.get(key);
    return v ? *v : none;
}
inline string uid(const Json &value) {
    if (value.type == Json::String)
        return value.s;
    const auto &item = get(value, "uid");
    return item.type == Json::Object ? get(item, "uid").s : item.s;
}
inline bool validId(const string &id) {
    return !id.empty() && id.size() <= 128 &&
           id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") ==
               string::npos;
}

// Editor projects contain JSON. Browser distributions wrap the same document
// in a single cache assignment. The wrapper is verified and never evaluated.
inline bool document(const Resources &arc, const string &id, Json &out) {
    if (!validId(id))
        return false;
    auto name = "data/" + id + ".json";
    const bool wrapped = !arc.find(name);
    auto bytes = arc.read(name + (wrapped ? ".js" : ""), 12u << 20);
    if (bytes.empty())
        return false;
    string_view src(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    if (src.starts_with("\xef\xbb\xbf"))
        src.remove_prefix(3);
    auto first = src.find_first_not_of(" \t\n\r");
    if (first == src.npos)
        return false;
    src.remove_prefix(first);
    if (wrapped) {
        const auto equal = src.find('=');
        if (equal == src.npos || equal > 192)
            return false;
        string lhs(src.substr(0, equal));
        while (!lhs.empty() && isspace(static_cast<unsigned char>(lhs.back())))
            lhs.pop_back();
        if (lhs != "GS.dataCache['" + id + "']" && lhs != "GS.dataCache[\"" + id + "\"]")
            return false;
        src.remove_prefix(equal + 1);
        src = src.substr(0, src.find_last_not_of(" \r\n\t") + 1);
        if (src.ends_with(';'))
            src.remove_suffix(1);
    }
    Json data;
    if (!json_mini::parse(src, data) || uid(data) != id)
        return false;
    for (auto &[name, value] : data.obj) {
        if (name == "items" && value.type == Json::Object) {
            out = std::move(value);
            return true;
        }
    }
    return false;
}

inline string localized(const Json &doc, const Json &value) {
    if (value.type == Json::String)
        return value.s;
    string key = get(value, "lcId").s;
    if (!key.empty()) {
        auto &item = get(get(doc, "localizableStrings"), key);
        if (get(item, "t").type == Json::String)
            return get(item, "t").s;
    }
    return get(value, "defaultText").s;
}

inline string resource(const Resources &arc, const Json &item, string folder) {
    string name = item.type == Json::String ? item.s : get(item, "name").s;
    if (name.empty() || !ocha_valid_path(name.c_str()))
        return {};
    if (!get(item, "folderPath").s.empty())
        folder = get(item, "folderPath").s;
    const auto stem = resourceName(folder + "/" + name);
    for (const char *prefix : {"resources/", ""}) {
        auto path = prefix + stem;
        if (arc.find(path))
            return path;
        for (auto ext : {".png", ".webp", ".jpg", ".jpeg", ".bmp", ".ogg", ".wav"})
            if (arc.find(path + ext))
                return path + ext;
    }
    return {};
}

inline string startScene(const Resources &arc, string &title) {
    Json summaries;
    if (!document(arc, "SUMMARIES", summaries))
        return {};
    string start;
    for (auto &[key, record] : summaries.obj) {
        const auto &summary = get(record, "items");
        if (get(summary, "type").s != "data_record" || get(summary, "name").s != "System")
            continue;
        Json system;
        if (!document(arc, key, system) || get(system, "category").s != "system")
            continue;
        const auto &data = get(system, "data");
        auto scene = uid(get(get(data, "startInfo"), "scene"));
        if (scene.empty())
            scene = uid(get(data, "startScene"));
        if (get(get(get(summaries, scene), "items"), "type").s != "vn.scene")
            continue;
        if (!start.empty() && start != scene)
            return {};
        start = scene;
        if (!get(data, "gameTitle").s.empty())
            title = get(data, "gameTitle").s;
    }
    return start;
}
} // namespace vnmaker
