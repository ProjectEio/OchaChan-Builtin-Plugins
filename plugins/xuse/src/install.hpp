#pragma once
#include "game.hpp"
namespace xuse {
struct Installation {
    Library &game;
    const string &path;
    ocha_session env;
    static string dir(const string &name) { return name.substr(0, name.rfind('/') + 1); }
    static string leaf(const string &name) { return name.substr(name.rfind('/') + 1); }
    static bool decimal(string_view s) {
        return !s.empty() && s.size() <= 6 &&
               all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
    }
    template <typename F> bool each(const string &suffix, const string &prefix, F f) {
        auto list = ocha_list_files(env, suffix.c_str());
        char file[1025];
        if (!list)
            return false;
        int status = 0;
        while ((status = ocha_next_path(&list, file, sizeof file)) > 0) {
            if (!ocha_valid_path(file))
                return false;
            string key = file;
            if (!key.starts_with(prefix))
                continue;
            if (!f(key))
                return false;
        }
        return !status;
    }
    bool numbered(const string &prefix, map<string, string> &entries) {
        return each("", prefix, [&](const string &name) {
            auto key = leaf(name);
            if (dir(name) != prefix || key.size() != 4 || !decimal(key))
                return true;
            return entries.size() < 4096 && entries.emplace(key, name).second;
        });
    }
    bool bank(const string &rel) {
        string name = lower(leaf(rel));
        auto stem = name.substr(0, name.rfind('.'));
        auto group = stem.size() > 4 ? stem.substr(0, stem.size() - 4) : string{};
        if (stem != "silent" && ((group != "bv" && group != "bm" && group != "k" && group != "se" &&
                                  group != "v" && group != "bgm") ||
                                 !decimal(string_view(stem).substr(group.size()))))
            return true;
        auto file = path + "/" + rel;
        u8 head[8]{};
        if (ocha::runtime::readFileAt(file.c_str(), 0, head, 8) != 8)
            return false;
        if (!memcmp(head, "KOTOR", 5)) {
            auto key = group == "v" ? "bv" : group == "se" ? "k" : group == "bgm" ? "bm" : group;
            Kotori index;
            if (!index.read(file))
                return false;
            game.audio.indexed.emplace(key, std::move(index));
            return true;
        }
        return game.audio.mount(game, name, file);
    }
    bool picture(const string &rel) {
        auto name = lower(leaf(rel));
        bool mask = name.starts_with("mask") && name.ends_with(".bmp");
        if (!mask && !name.starts_with("bg") && !name.starts_with("bu"))
            return true;
        unsigned prefix = mask ? 4 : 2;
        auto digits = string_view(name).substr(prefix, name.size() - 4 - prefix);
        if (!decimal(digits))
            return true;
        auto length = fileSize(path + "/" + rel);
        if (!length || length > 32u << 20)
            return false;
        u32 id = 0;
        if (from_chars(digits.data(), digits.data() + digits.size(), id).ec != errc{})
            return false;
        auto key = resourceName(rel);
        if (mask)
            return game.pictures.bind("mask", id,
                                      {{path + "/" + rel, 0, u32(length)}, 0, 0, Plane::Palette});
        if (!game.pictures.names[name.substr(0, prefix)].emplace(id, key).second)
            return false;
        game.put(key, Entry{path + "/" + rel, 0, u32(length)});
        return true;
    }
    bool media(string prefix) {
        auto sub = lower(prefix);
        if (sub.ends_with("cdfiles/") || sub.ends_with("scenario/"))
            prefix = dir(prefix.substr(0, prefix.size() - 1));
        if (lower(prefix).ends_with("hd/"))
            prefix = dir(prefix.substr(0, prefix.size() - 1));
        game.decodeImage = Library::image;
        for (auto extension : {".xs2", ".bin", ".bmp", ".png"}) {
            if (!each(extension, prefix, [&](const string &name) {
                    auto ext = string_view(extension);
                    return ext == ".bmp" || ext == ".png" ? picture(name) : bank(name);
                }))
                return game.fail("Xuse 媒体目录、编号或格式无效");
        }
        if (!each(".gaf", prefix, [&](const string &name) {
                auto file = lower(leaf(name));
                if (file.size() <= 8 || !decimal(string_view(file).substr(file.size() - 8, 4)))
                    return true;
                u8 magic[4];
                if (ocha::runtime::readFileAt((path + "/" + name).c_str(), 0, magic, 4) != 4)
                    return false;
                if (!memcmp(magic, "GAF4", 4))
                    game.pictures.unavailable.insert(file.substr(0, file.size() - 8));
                return true;
            }))
            return game.fail("Xuse 图像库文件头无效");
        if (!each(".003", prefix, [&](const string &name) {
                auto file = leaf(name);
                if (file.size() <= 8 || !decimal(string_view(file).substr(file.size() - 8, 4)))
                    return true;
                return game.pictures.mount(file, path + "/" + name);
            }))
            return game.fail("Xuse 位图表或图像尺寸无效");
        if (!each("", prefix, [&](const string &name) {
                auto file = lower(leaf(name));
                if (file.size() < 5 || !decimal(string_view(file).substr(file.size() - 4)))
                    return true;
                auto type = file.substr(0, file.size() - 4);
                if (type == "mask" || type == "m1-" || type.ends_with("_a") || type.ends_with("_m"))
                    return game.pictures.mount(file, path + "/" + name);
                return (type != "bv" && type != "v" && type != "k") || bank(name);
            }))
            return game.fail("Xuse 音频或遮罩库无效");
        return game.pictures.match() || game.fail("Xuse 图层和遮罩尺寸不一致");
    }
    bool archive(const string &full) {
        ocha::pack::MountedPack pack;
        if (!ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(full.c_str(), pack))
            return game.fail("XARC 或 MIKO 目录、边界或校验无效");
        for (auto &item : pack.entries) {
            if (item.size < 4)
                continue;
            u8 magic[4];
            if (ocha::runtime::readFileAt(full.c_str(), item.offset, magic, 4) != 4)
                return game.fail("归档成员读取失败");
            if (memcmp(magic, "SMK ", 4) && memcmp(magic, "NORI", 4))
                continue;
            if (item.offset > UINT32_MAX || item.size > 32u << 20)
                return game.fail("CD3 模块过大");
            Entry member{full, u32(item.offset), u32(item.size)};
            if (!game.add(leaf(item.name), member.read()))
                return false;
        }
        return game.link();
    }
    bool scenarios(const string &source, const Bytes &first) {
        map<u32, string> files;
        auto prefix = dir(source);
        if (!each(".cd", prefix, [&](const string &key) {
                if (dir(key) != prefix)
                    return true;
                auto base = leaf(key);
                base.resize(base.size() - 3);
                u32 id = UINT32_MAX;
                if (decimal(base)) {
                    auto q = from_chars(base.data(), base.data() + base.size(), id);
                    if (q.ec != errc{} || q.ptr != base.data() + base.size() || id > 65535)
                        return false;
                }
                return files.size() < 4096 && files.emplace(id, key).second;
            }))
            return false;
        if (files.size() > 1 && (!files.contains(0) || files.contains(UINT32_MAX)))
            return false;
        size_t total = 0;
        bool firstFile = true;
        for (auto &[id, key] : files) {
            auto full = path + "/" + key;
            auto size = fileSize(full);
            if (!size || size > 32u << 20 || (total += size) > 96u << 20)
                return false;
            Bytes loaded;
            if (key != source)
                loaded = Entry{full, 0, u32(size)}.read();
            auto &b = key == source ? first : loaded;
            if (!game.cd(b, id))
                return false;
            auto sum = ocha::runtime::fnv1a(b.data(), u32(b.size()));
            game.fingerprint =
                firstFile ? sum : (game.fingerprint * 16777619u ^ id) * 16777619u ^ sum;
            firstFile = false;
        }
        return game.resolve();
    }
    bool loose(string source, bool bare) {
        auto prefix = dir(source);
        map<string, string> files;
        if (bare) {
            if (!numbered(prefix, files))
                return game.fail("CD 编号目录无效");
        } else {
            auto ext = lower(source.substr(source.rfind('.')));
            if (!each(ext, prefix, [&](const string &key) {
                    if (dir(key) != prefix)
                        return true;
                    auto base = lower(leaf(key));
                    return files.emplace(base.substr(0, base.size() - ext.size()), key).second;
                }))
                return game.fail("Xuse 场景重名");
        }
        bool episode = bare || lower(source).ends_with(".cd");
        for (auto &[name, key] : files) {
            auto full = path + "/" + key;
            auto size = fileSize(full);
            if (!size || size > 32u << 20)
                return game.fail("Xuse 场景长度无效");
            auto b = Entry{full, 0, u32(size)}.read();
            if (episode) {
                if (!game.addEpisode(name, b, !bare))
                    return false;
            } else if (!game.add(name, b))
                return false;
        }
        return episode ? game.sequence() : game.link();
    }
    // A start menu can be decoded even when every branch immediately
    // references an unavailable pack. Check the dispatch through any timers
    // and nested menus before offering the scenario to the player.
    bool startMenu(const Player &menu, size_t &remaining) {
        for (size_t i = 0; i < menu.choices.size(); ++i) {
            Player branch = menu;
            int answer = int(i);
            while (true) {
                auto before = branch.steps;
                bool advanced = branch.step(answer);
                auto cost = branch.steps - before + 1;
                if (cost > remaining)
                    return game.fail("CD 启动菜单没有到达正文");
                remaining -= cost;
                if (!advanced) {
                    if (!branch.issue.empty())
                        return game.fail(branch.issue);
                    if (!branch.ended)
                        return game.fail("CD 启动菜单没有有效目标");
                    break;
                }
                if (!branch.choices.empty()) {
                    if (branch.mark.count >= branch.mark.answers.size())
                        return game.fail("CD 菜单嵌套层数超限");
                    if (!startMenu(branch, remaining))
                        return false;
                    break;
                }
                if (!branch.timer && (!branch.text.empty() || !branch.scene.background.empty() ||
                                      !branch.scene.sprites.empty()))
                    break;
                answer = -1;
            }
        }
        return true;
    }
    bool validate() {
        Player vm;
        if (!vm.restore(game, {}, Bookmark{1}))
            return game.fail(vm.issue.empty() ? "Xuse 未到达第一条显示指令" : vm.issue);
        bool shown = false;
        do {
            shown |= !vm.text.empty() || !vm.scene.background.empty() || !vm.scene.sprites.empty();
            if (!vm.choices.empty()) {
                size_t remaining = 5000000;
                return startMenu(vm, remaining);
            }
        } while (vm.step());
        if (!vm.issue.empty())
            return game.fail(vm.issue);
        return (vm.ended && shown) || game.fail("Xuse 未到达有效显示或结束位置");
    }
    int load(string source) {
        if (lower(source).ends_with(".cd")) {
            // The first matching filename in a ZIP need not be the script
            // entry. Identify the numbered root before checking its dialect.
            string first;
            const auto prefix = dir(source);
            if (!each(".cd", prefix, [&](const string &file) {
                    if (dir(file) != prefix)
                        return true;
                    auto stem = leaf(file);
                    stem.resize(stem.size() - 3);
                    if (!decimal(stem) || stem.find_first_not_of('0') != stem.npos)
                        return true;
                    if (!first.empty())
                        return false;
                    first = file;
                    return true;
                }))
                return ocha_index_only(env, "CD 启动场景编号重复");
            if (!first.empty())
                source = first;
        }
        auto full = path + "/" + source;
        auto name = lower(source);
        bool bare = leaf(name) == "0000";
        if (bare || name.ends_with(".cd")) {
            auto n = fileSize(full);
            if (!n || n > 32u << 20)
                return OCHA_DECLINED;
            auto data = Entry{full, 0, u32(n)}.read();
            if (!bare && Script::layout(data)) {
                if (!scenarios(source, data))
                    return ocha_index_only(env, "CD 校验、跳转表或场景集合无效");
                return OCHA_READY;
            }
            if (!Episode::layout(data))
                return OCHA_DECLINED;
        }
        bool packed = name.ends_with(".arc") || name.ends_with(".xarc");
        if (!(packed ? archive(full) : loose(source, bare)) || !media(dir(source)) || !validate())
            return ocha_index_only(env, game.problem.c_str());
        return OCHA_READY;
    }
};
} // namespace xuse
