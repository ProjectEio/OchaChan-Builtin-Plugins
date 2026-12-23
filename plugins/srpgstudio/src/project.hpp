#pragma once
#include "database.hpp"
#include "package.hpp"
#include "ocha.h"
#include <charconv>

namespace srpgstudio {
using namespace ocha::playback;

struct Script {
    string path, source;
};

struct Project {
    Config config{};
    Database db;
    map<string, Entry> materials;
    map<string, string> textFiles;
    string saveFolder;
    vector<Script> scripts;
    u32 version = 0, fingerprint = 2166136261u;
    void hash(string_view data) {
        for (unsigned char c : data)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint *= 16777619u;
    }
    static string read(ocha_session env, const string &path, u32 limit) {
        if (!ocha_valid_path(path.c_str()))
            return {};
        string full = string(ocha_data_dir(env)) + "/" + path;
        auto n = fileSize(full);
        if (!n || n > limit)
            return {};
        string content(size_t(n), '\0');
        if (ocha::runtime::readFileAt(full.c_str(), 0, content.data(), u32(n)) != int(n))
            return {};
        return content;
    }
    static string_view trim(string_view v) {
        auto start = v.find_first_not_of(" \r\t");
        if (start == string_view::npos)
            return {};
        return v.substr(start, v.find_last_not_of(" \r\t") - start + 1);
    }
    static bool order(string_view ini, map<int, string> &first) {
        if (ini.starts_with("\xef\xbb\xbf"))
            ini.remove_prefix(3);
        bool active = false;
        while (!ini.empty()) {
            auto end = ini.find('\n');
            auto line = trim(ini.substr(0, end));
            ini.remove_prefix(end == string_view::npos ? ini.size() : end + 1);
            if (line.empty() || line[0] == ';' || line[0] == '#')
                continue;
            if (line[0] == '[') {
                active = lower(string(line)) == "[runtimeorder]";
                continue;
            }
            if (!active)
                continue;
            auto eq = line.find('=');
            if (eq == string_view::npos)
                return false;
            int n = 0;
            auto key = trim(line.substr(0, eq));
            auto parse = from_chars(key.data(), key.data() + key.size(), n);
            if (parse.ec != errc{} || parse.ptr != key.data() + key.size() || n < 1)
                return false;
            auto path = lower(string(trim(line.substr(eq + 1))));
            replace(path.begin(), path.end(), '\\', '/');
            if (!ocha_valid_path(path.c_str()) || !first.emplace(n, "script/" + path).second)
                return false;
        }
        return true;
    }
    const char *load(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!lower(entry).ends_with(".srpgs"))
            return "需要原始 .srpgs 工程与脚本目录";
        char path[1025];
        vector<string> projects;
        auto all = ocha_list_files(env, ".srpgs");
        while (ocha_next_path(&all, path, sizeof(path)) > 0) {
            if (projects.size() >= 64)
                return "工程版本数量超限";
            projects.emplace_back(path);
        }
        // SRPG Studio keeps <name>_ver<number>.srpgs beside the live project.
        // Accept only older versions with the same 16-byte project identifier.
        if (projects.size() > 1) {
            auto primary =
                min_element(projects.begin(), projects.end(),
                            [](const auto &a, const auto &b) { return a.size() < b.size(); });
            entry = *primary;
        }
        auto bytes = read(env, entry, 32u << 20);
        version = ocha::pack::srpgVersion(bytes.data(), bytes.size());
        if (!version)
            return "SRPG Studio 工程头无效";
        constexpr string_view suffix = ".srpgs";
        auto prefix = lower(entry.substr(0, entry.size() - suffix.size())) + "_ver";
        for (const auto &name : projects) {
            if (name == entry)
                continue;
            auto key = lower(name);
            if (!key.starts_with(prefix) || key.size() <= prefix.size() + suffix.size() ||
                !ocha_valid_path(name.c_str()))
                return "存在多个 SRPG Studio 工程，请单独导入";
            auto last = key.data() + key.size() - suffix.size();
            u32 revision = 0;
            auto parsed = from_chars(key.data() + prefix.size(), last, revision);
            string file = string(ocha_data_dir(env)) + "/" + name;
            u8 header[32];
            if (parsed.ec != errc{} || parsed.ptr != last || !revision || revision >= version ||
                ocha::runtime::readFileAt(file.c_str(), 0, header, sizeof(header)) !=
                    int(sizeof(header)) ||
                ocha::pack::srpgVersion(header, sizeof(header)) != revision ||
                memcmp(header + 12, bytes.data() + 12, 16))
                return "存在无法核对的 SRPG Studio 工程副本";
        }
        ocha_set(env, OCHA_FIELD_ENTRY, entry.c_str());
        auto base = entry.substr(0, entry.rfind('/') + 1);
        hash(bytes);
        saveFolder = ocha_save_dir(env) ? ocha_save_dir(env) : "";
        auto txt = ocha_list_files(env, ".txt");
        size_t textSize = 0;
        while (ocha_next_path(&txt, path, sizeof(path)) > 0) {
            if (!ocha_valid_path(path) || !lower(path).starts_with(lower(base)))
                continue;
            string file = string(ocha_data_dir(env)) + "/" + path;
            auto n = fileSize(file);
            if (n > 262144)
                continue;
            auto data = read(env, path, 262144);
            textSize += data.size();
            if (data.size() != n || textFiles.size() >= 256 || textSize > (4u << 20) ||
                !textFiles.emplace(lower(string(path).substr(base.size())), std::move(data)).second)
                return "文本资源冲突、超限或读取失败";
        }
        for (auto &[name, data] : textFiles) {
            hash(name);
            hash(data);
        }
        config.read(bytes, version);
        db.read(bytes, config);

        auto materialRoot = lower(base);
        for (auto ext : {".png", ".jpg", ".jpeg", ".bmp"}) {
            auto assets = ocha_list_files(env, ext);
            while (ocha_next_path(&assets, path, sizeof(path)) > 0) {
                auto key = lower(path);
                if (!key.starts_with(materialRoot))
                    continue;
                key.erase(0, materialRoot.size());
                if (!key.starts_with("material/") && !key.starts_with("graphics/") &&
                    !key.starts_with("ui/"))
                    continue;
                if (!ocha_valid_path(path) || materials.size() >= 4096 || materials.contains(key))
                    return "图像资源路径冲突或超限";
                string file = string(ocha_data_dir(env)) + "/" + path;
                auto n = fileSize(file);
                if (n && n <= 16u << 20)
                    materials.emplace(key, Entry{file, 0, u32(n)});
            }
        }
        for (auto &[name, file] : materials) {
            hash(name);
            hash(to_string(file.size));
        }
        map<int, string> first;
        auto ini = ocha_list_files(env, "info.ini");
        bool seen = false;
        while (ocha_next_path(&ini, path, sizeof(path)) > 0) {
            if (lower(path) != lower(base) + "script/info.ini")
                continue;
            auto data = read(env, path, 65536);
            if (seen || data.empty() || !order(data, first))
                return "Script/info.ini 加载顺序无效";
            seen = true;
        }
        map<string, string> files;
        auto js = ocha_list_files(env, ".js");
        while (ocha_next_path(&js, path, sizeof(path)) > 0) {
            string key = lower(path);
            if (!key.starts_with(lower(base)))
                continue;
            key.erase(0, base.size());
            if (!key.starts_with("script/") && !key.starts_with("plugin/"))
                continue;
            if (files.size() >= 2048 || !files.emplace(key, path).second)
                return "脚本路径重复或数量超限";
        }
        if (!files.contains("script/executive/executive-scriptcall.js"))
            return "需要 Script/executive/executive-scriptcall.js 场景入口";
        u32 remaining = 12u << 20;
        auto append = [&](const string &name) {
            auto src = read(env, name, min(remaining, 2u << 20));
            if (src.empty() || src.find('\0') != string::npos)
                return false;
            remaining -= u32(src.size());
            if (src.starts_with("\xef\xbb\xbf"))
                src.erase(0, 3);
            hash(name.substr(base.size()));
            hash(src);
            scripts.push_back({name.substr(base.size()), std::move(src)});
            return true;
        };
        for (const auto &[n, key] : first) {
            auto it = files.find(key);
            if (it == files.end() || !append(it->second))
                return "RuntimeOrder 指定的脚本缺失或无效";
            files.erase(it);
        }
        for (const char *prefix : {"script/", "plugin/"})
            for (const auto &[key, name] : files)
                if (key.starts_with(prefix) && !append(name))
                    return "脚本为空、损坏或超限";
        return nullptr;
    }
};
} // namespace srpgstudio
