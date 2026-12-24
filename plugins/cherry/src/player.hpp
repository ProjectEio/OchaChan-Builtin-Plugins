#pragma once
#include "package.hpp"
#include "scenario.hpp"

namespace cherry {
struct Runtime : Reader<Player, Script, Runtime> {
    Runtime() : Reader("cherry") {}
    unique_ptr<Movie> playback;
    Image atlas;
    void stopSession() {
        playback.reset();
        atlas = {};
    }
    static bool recognized(const u8 *p, size_t n) {
        return (n >= 7 && !memcmp(p, "Scw5.x\0", 7)) ||
               (n >= 15 && !memcmp(p, "SCW for GsWin3\0", 15));
    }
    int onParse(ocha_session env) {
        stopSession();
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        const auto folder = entry.substr(0, entry.rfind('/') + 1);
        map<string, Entry> scripts;
        char file[1025];
        auto add = [&](string key, const Entry &item, bool scw) {
            key = resourceName(key);
            if (key.empty() || !ocha_valid_path(key.c_str()))
                return arc.fail("无效的 GsWin 文件名");
            if (scw || key.ends_with(".scw")) {
                if (!item.size || item.size > 32u << 20 ||
                    !scripts.emplace(Script::name(key), item).second)
                    return arc.fail("GsWin 脚本为空、过大或重名 " + key);
                return true;
            }
            if (!key.ends_with(".bmp") && !key.ends_with(".png") && !key.ends_with(".jpg") &&
                !key.ends_with(".jpeg") && !key.ends_with(".wav") && !key.ends_with(".ogg") &&
                !key.ends_with(".mpg") && !key.ends_with(".m1v"))
                return true;
            if (arc.files.contains(key))
                return arc.fail("GsWin 媒体重名 " + key);
            arc.put(key, item);
            return true;
        };
        size_t total = 0;
        for (auto ext :
             {".scw", ".bmp", ".png", ".jpg", ".jpeg", ".wav", ".ogg", ".mpg", ".m1v", ".pak"}) {
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                if (!ocha_valid_path(file) || !string_view(file).starts_with(folder))
                    continue;
                string key = string(file).substr(folder.size());
                string full = path + "/" + file;
                if (!lower(key).ends_with(".pak")) {
                    auto size = fileSize(full);
                    if (size > UINT32_MAX || !add(key, {full, 0, u32(size)}, false))
                        return ocha_index_only(env, arc.issue.empty() ? "GsWin 文件过大"
                                                                      : arc.issue.c_str());
                    continue;
                }
                if (key.find('/') != string::npos)
                    continue;
                array<u8, 72> header{};
                int got = ocha::runtime::readFileAt(full.c_str(), 0, header.data(), header.size());
                if (got < 16) {
                    if (entry == file)
                        return ocha_index_only(env, "GsWin 包头无效");
                    continue;
                }
                bool gs = !memcmp(header.data(), "DataPack5", 9);
                if (gs && got >= 60 && le(header.data() + 56))
                    return ocha_index_only(env, "GsWin DataPack5 目录受保护");
                if (!gs && memcmp(header.data(), "CHERRY PACK ", 12))
                    continue;
                MountedPack pack;
                if (!(gs ? mountArchive<mountDataPack5>(full.c_str(), pack)
                         : mountArchive<mountCherryPak>(full.c_str(), pack)))
                    return ocha_index_only(env, "GsWin 资源包目录或边界无效");
                if ((total += pack.entries.size()) > 262144)
                    return ocha_index_only(env, "GsWin 资源条目过多");
                for (auto &item : pack.entries) {
                    if (item.offset > UINT32_MAX || item.size > UINT32_MAX)
                        return ocha_index_only(env, "GsWin 资源范围超限");
                    size_t n = min<size_t>(15, item.size);
                    if (n && ocha::runtime::readFileAt(full.c_str(), item.offset, header.data(),
                                                       n) != int(n))
                        return ocha_index_only(env, "GsWin 包内条目不可读");
                    if (!add(utf8(item.name), {full, u32(item.offset), u32(item.size)},
                             recognized(header.data(), n)))
                        return ocha_index_only(env, arc.issue.c_str());
                }
            }
        }
        for (auto &[name, record] : scripts)
            if (!arc.add(name, record.read()))
                return ocha_index_only(env, arc.issue.c_str());
        if (!arc.link())
            return ocha_index_only(env, arc.issue.c_str());
        for (const auto &[name, _] : arc.files)
            if (name.ends_with(".ogg")) {
                arc.decoder.load(env);
                break;
            }
        if (!Player::validate(arc))
            return ocha_index_only(env, arc.issue.c_str());
        return ready(env, arc.modules.at(arc.entry).version == 3 ? "GsWin 3 SCW" : "GsWin Scw5.x");
    }
    bool extraAction(int command) const {
        return inBackground ||
               (reading() && player.timer && command != OCHA_ACT_BACK);
    }
    bool prepareBookmark() {
        playback.reset();
        atlas = {};
        if (!player.movie.empty()) {
            playback = make_unique<Movie>();
            auto src = arc.find(player.movie);
            if (!src || !playback->open(*src)) {
                message("GsWin 视频无法打开");
                playback.reset();
                titleScreen();
            }
            return false;
        }
        if (!player.regions.empty()) {
            if (!loadImage(arc, player.atlas, atlas)) {
                message("GsWin 按钮图不可读");
                titleScreen();
                return false;
            }
            for (size_t i = 0; i < player.regions.size(); ++i) {
                auto &r = player.regions[i];
                if (player.mouseX >= r.x && player.mouseX < r.x + r.width && player.mouseY >= r.y &&
                    player.mouseY < r.y + r.height)
                    focus = int(i);
            }
        }
        return !player.timer;
    }
    int onTimer(ocha_session h, ocha_event e) {
        return player.timer ? 0 : Reader::onTimer(h, e);
    }
    void extraButtons(vector<Button> &items) const {
        if (reading() && player.timer)
            items.clear();
    }
    bool customFrame(float, bool &playing) {
        if (atTitle) {
            playback.reset();
            return false;
        }
        if (panel != Panel::None || inBackground)
            return false;
        if (player.timer && elapsed >= player.timer)
            next();
        if (playback && !atTitle && !playback->advance(u64(elapsed))) {
            if (playback->failed) {
                message("GsWin 视频数据无效");
                playback.reset();
                titleScreen();
            } else
                next();
        }
        playing |= !atTitle && player.timer;
        return false;
    }
    void pixels(const Image &image, float x, float y, float w, float h) {
        if (!stage.ready || image.rgba.empty())
            return;
        auto tex = stage.uploadTexture(image.rgba.data(), image.w, image.h);
        if (!tex)
            return;
        stage.drawQuad(tex, x, y, w, h, 0xffffffff, false);
        stage.deleteTexture(tex);
    }
    bool drawHotspot(const Button &b, bool active) {
        if (b.command < Option || player.regions.empty() || !reading())
            return false;
        auto id = size_t(b.command - Option);
        if (id >= player.regions.size() || !stage.ready)
            return true;
        auto &r = player.regions[id];
        if (!r.fits(atlas.w, atlas.h))
            return true;
        int x = active ? r.focusX : r.normalX, y = active ? r.focusY : r.normalY;
        Image icon;
        icon.w = r.width;
        icon.h = r.height;
        icon.rgba.resize(size_t(r.width) * r.height);
        for (int j = 0; j < r.height; ++j)
            copy_n(atlas.rgba.begin() + (y + j) * atlas.w + x, r.width,
                   icon.rgba.begin() + j * r.width);
        pixels(icon, b.x, b.y, b.w, b.h);
        return true;
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (playback) {
            pixels(playback->image, 0, 0, 1280, 720);
            return true;
        }
        if (arc.modules.at(arc.entry).version != 3)
            return false;
        if (stage.ready) {
            stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
            stage.picture(arc, player.scene.background, 160, 0, 960, 720);
            for (auto &[slot, s] : player.scene.sprites)
                stage.picture(arc, s.file, s.x, s.y, s.width, s.height);
            if (player.scene.fadeMs && fade < 1)
                stage.drawColorRect(160, 0, 960, 720, u32((1.f - fade) * 255) << 24);
        }
        if (!hidden && !player.text.empty())
            dialogue();
        return true;
    }
};
} // namespace cherry
