#pragma once
#include "story.hpp"
namespace gem {
struct Location {
    string back, front;
    int x = 0, y = 0;
};
struct LayerDef {
    string image;
    int mode = 0, alpha = 100, x = 0, y = 0, z = 0, anchor = 0;
};
struct Sample {
    string intro, loop;
    int mode = 0;
    bool repeat = false;
};
struct CharacterBase {
    string name;
    int x = 0, y = 0;
};
struct Settings {
    string gameTitle;
    int version = 0;
    map<string, u32> colors;
    map<string, int> depths;
    map<string, Location> locations;
    map<string,string> events;
    map<string, LayerDef> layers;
    map<int, LayerDef> modes;
    map<string, string> times;
    map<string, pair<int, int>> positions;
    map<string, Sample> sounds;
    map<int, string> channels;
    map<string, pair<int, bool>> prefixes;
    map<string, string> characters;
    map<pair<string, int>, CharacterBase> bases;
    map<pair<string, string>, pair<int, int>> poses;
    map<tuple<string, int, string>, int> faces;
    bool loadSettings(Database &db) {
        auto optional = [&](const char *key, unsigned width, auto handler) {
            return db.read(
                key, width,
                [&](int64_t, const Row &row) {
                    string name;
                    return asString(row[0], name) && handler(name, row);
                },
                false);
        };
        if (!db.read("VariableTable", 2, [&](int64_t, const Row &r) {
                if (!r[0].text())
                    return false;
                if (r[0].bytes == "title")
                    return asString(r[1], gameTitle);
                if (r[0].bytes == "version") {
                    if (!identifier(r[1]))
                        return false;
                    version = r[1].value();
                }
                return true;
            }))
            return false;
        if (!optional("Image", 5, [&](auto &name, const Row &r) {
                if (!r[3].integer())
                    return false;
                return colors.emplace(name, (u32(r[3].value()) & 0xffffff) | 0xff000000u).second;
            }))
            return false;
        if (!optional("envVariable", 2, [&](auto &name, const Row &r) {
                if (r[1].integer()) {
                    if(abs(int64_t(r[1].value()))>1000000 ||
                       !depths.emplace(name, r[1].value()).second)return false;
                }
                return true;
            }))
            return false;
        auto setLayer = [&](LayerDef &l, const Row &row, size_t pos, bool withAnchor) {
            if (!numberOrNull(row[pos]) || !numberOrNull(row[pos + 1]) ||
                !numberOrNull(row[pos + 2]))
                return false;
            l.alpha = row[pos].value(l.alpha);
            l.x = row[pos + 1].value(l.x);
            l.y = row[pos + 2].value(l.y);
            if (withAnchor)
                l.anchor = row[pos + 3].value(l.anchor);
            auto &level = row[pos + 4];
            if (level.text()) {
                auto it = depths.find(decode(level));
                if (it == depths.end())
                    return false;
                l.z = it->second;
            } else if (level.integer())
                l.z = level.value();
            int offset = row.size()>pos+5 ? row[pos+5].value(0) : 0;
            if (abs(int64_t(l.z)) > 1000000 || abs(int64_t(offset)) > 1000000 ||
                abs(int64_t(l.x)) > 1000000 || abs(int64_t(l.y)) > 1000000)
                return false;
            l.z += offset;
            return true;
        };
        if (!db.read(
                "envLayerMode", 10,
                [&](int64_t, const Row &r) {
                    if (!identifier(r[0]))
                        return false;
                    LayerDef l;
                    l.mode = r[0].value();
                    l.x = r[4].value();
                    l.y = r[5].value();
                    l.anchor = r[6].value();
                    if (r[7].text()) {
                        auto it = depths.find(decode(r[7]));
                        if (it == depths.end())
                            return false;
                        l.z = it->second;
                    } else
                        l.z = r[7].value();
                    if (abs(int64_t(l.z)) > 1000000 || abs(int64_t(r[8].value())) > 1000000)
                        return false;
                    l.z += r[8].value();
                    return modes.emplace(l.mode, l).second;
                },
                false))
            return false;
        if (!optional("envLayer", 15, [&](auto &name, const Row &r) {
                if (!identifier(r[1]))
                    return false;
                LayerDef def;
                if (modes.contains(r[1].value()))
                    def = modes.at(r[1].value());
                def.mode = r[1].value();
                if (!asString(r[3], def.image) || !setLayer(def, r, 5, true))
                    return false;
                return layers.emplace(name, std::move(def)).second;
            }))
            return false;
        // Version 1.00 embeds the source image, dimensions and mode in
        // LayerInit. Later scene data separates these into Image/envLayer.
        if(version==100 && !optional("LayerInit",12,[&](auto &name,const Row &r) {
            if(!numberOrNull(r[2]) || !numberOrNull(r[3]) || !numberOrNull(r[4]) ||
               !numberOrNull(r[5]) || !identifier(r[6]) || !numberOrNull(r[10]) ||
               (!numberOrNull(r[11]) && !r[11].text()))return false;
            if(u32(r[2].value())>16384 || u32(r[3].value())>16384 ||
               u32(r[5].value())>255 || u32(r[10].value())>8)return false;
            LayerDef def;
            def.mode=r[6].value();
            if(!asString(r[1],def.image,true) || !setLayer(def,r,7,true))return false;
            if(def.image.empty()){
                if(!r[4].integer())return false;
                def.image=name;
                if(!colors.emplace(name,(u32(r[4].value())&0xffffff)|0xff000000u).second)
                    return false;
            }
            return layers.emplace(name,std::move(def)).second;
        }))return false;
        if(!optional("envEvent",5,[&](auto &name,const Row &r){
            string file;
            return asString(r[1],file) && !file.empty() &&
                   events.emplace(name,std::move(file)).second;
        }))return false;
        if (!optional("envStage", version==100 ? 7 : 8, [&](auto &name, const Row &r) {
                Location loc;
                loc.x = r[3].value();
                loc.y = r[4].value();
                if (!asString(r[1], loc.back) || !asString(r[2], loc.front, true))
                    return false;
                return locations.emplace(name, std::move(loc)).second;
            }))
            return false;
        if (!db.read(
                "envTime", 3,
                [&](int64_t, const Row &r) {
                    string key, suffix;
                    return asString(r[1], key) && asString(r[2], suffix, true) &&
                           times.emplace(key, suffix).second;
                },
                false))
            return false;
        if (!optional("envPosition", 3, [&](auto &name, const Row &r) {
                return identifier(r[1]) && r[2].integer() &&
                       positions.emplace(name, pair{r[1].value(), r[2].value()}).second;
            }))
            return false;
        if (!db.read(
                "soundMode", 6,
                [&](int64_t key, const Row &r) {
                    string folder;
                    int mode = primary(key, r[0]);
                    return mode >= 0 && asString(r[1], folder) &&
                           channels.emplace(mode, folder).second;
                },
                false))
            return false;
        if (!optional("envSoundBase", 3, [&](auto &name, const Row &r) {
                return !name.empty() && identifier(r[1]) && numberOrNull(r[2]) &&
                       prefixes.emplace(lower(name), pair{r[1].value(), r[2].value() != 0}).second;
            }))
            return false;
        if (!optional("envSound", 8, [&](auto &name, const Row &r) {
                Sample item;
                if (!asString(r[1], item.intro) || !asString(r[2], item.loop, true) ||
                    !identifier(r[3]) || !numberOrNull(r[4]))
                    return false;
                item.mode = r[3].value();
                item.repeat = r[4].value() != 0;
                return sounds.emplace(name, std::move(item)).second;
            }))
            return false;
        if (!optional("envCharacter", 2, [&](auto &name, const Row &r) {
                string prefix;
                return asString(r[1], prefix, true) && characters.emplace(name, prefix).second;
            }))
            return false;
        if (!optional("envCharacterBase", 7, [&](auto &name, const Row &r) {
                CharacterBase base;
                base.x = r[4].value();
                base.y = r[5].value();
                return identifier(r[1]) && asString(r[3], base.name, true) &&
                       bases.emplace(pair{name, r[1].value()}, std::move(base)).second;
            }))
            return false;
        if (!optional("envCharacterPose", 4, [&](auto &name, const Row &r) {
                string id;
                return asString(r[1], id) && identifier(r[2]) && identifier(r[3]) &&
                       poses.emplace(pair{name, id}, pair{r[2].value(), r[3].value()}).second;
            }))
            return false;
        return optional("envCharacterFace", 4, [&](auto &name, const Row &r) {
            string id;
            return identifier(r[1]) && asString(r[2], id) && identifier(r[3]) &&
                   faces.emplace(tuple{name, r[1].value(), id}, r[3].value()).second;
        });
    }
};
} // namespace gem
