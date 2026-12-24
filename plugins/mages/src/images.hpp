#pragma once
#include "phone.hpp"
#include "pc_text.hpp"
#include "pc_storage.hpp"
#include "runtime/stage.hpp"

namespace ocha::mages {
struct Book : Package, Directory {
    static constexpr const char *films[] = {
        "ar",         "ending_c",   "ending_f", "ending_m", "ending_r", "ending_s", "imv001",
        "imv002",     "imv003",     "imv004",   "imv005",   "imv006",   "imv007",   "imv008",
        "imv009",     "imv010",     "imv018",   "imv023",   "imv027",   "imv034",   "imv034b",
        "imv036",     "imv037",     "imv038",   "imv039",   "imv041",   "imv042",   "imv043",
        "imv047",     "imv050",     "imv051",   nullptr,    "op",       "op2",      "prologue01",
        "prologue02", "timeleapbg", "title"};
    string film(u32 id) const {
        if (id >= size(films) || !films[id])
            return {};
        auto it = movies.find(string(films[id]) + ".bk2");
        return it == movies.end() ? "" : it->second;
    }
    map<u32, Chapter> story;
    Bytes alpha, lip;
    PcText words;
    VisualMacros visuals;
    string previewDir;
    // All three mouth states reference the same PNG. Decode it only once
    // while a character is talking, independent of the stage texture cache.
    struct ActorBox {int x=0,y=0,w=0,h=0;};
    mutable map<u32, ActorBox> actorBoxes;
    ActorBox actorBox(u32 id) const;
    mutable Image atlas;
    mutable u32 atlasId = UINT32_MAX;
    u32 initial = 0, messages = 0;
    bool loadStory() {
        // Movie cues occupy their own bookmark pages. A save from a data
        // set without reels cannot be replayed at the same page number.
        for (auto &[name, path] : movies)
            fingerprint = (fingerprint ^ runtime::keyHash(name.c_str())) * 16777619u;
        u32 main = 0;
        for (auto &[id, name] : scripts) {
            if (name == "sg00_01.scx")
                initial = id;
            if (name == "main00.scx")
                main = id;
        }
        if (!initial)
            return false;
        auto source = [&](u32 id, Sc3 &code) {
            auto data = read("script/" + to_string(id), 256 << 10);
            fingerprint = (fingerprint ^ runtime::fnv1a(data.data(), data.size())) * 16777619u;
            return code.open(std::move(data));
        };
        Sc3 index;
        if (!source(main, index) || !routes(index, scripts, story) || !story.contains(initial)) {
            error = "MAIN00.SCX 章节索引无效";
            return false;
        }
        words.read(*this);
        for (auto &[id, name] : scripts) {
            if (name != "macrosys.scx") continue;
            // This additional visual table does not affect replay positions.
            Sc3 sourceFx;
            if (sourceFx.open(read("script/" + to_string(id), 256 << 10)))
                visuals.load(sourceFx);
        }
        loadSeeds(index);
        for (auto &[id, name] : scripts) {
            Sc3 data;
            if (name != "_mail.scx" && name != "_tips.scx" && name != "_atch.scx" &&
                name != "macrosys2.scx")
                continue;
            if (!source(id, data) || (name == "_mail.scx" && !loadMail(data)) ||
                (name == "_tips.scx" && !loadTips(data)) ||
                (name == "_atch.scx" && !loadThreads(data)) ||
                (name == "macrosys2.scx" && !loadDeliveries(data))) {
                error = "无法读取手机或资料表 " + name;
                return false;
            }
        }
        lip = read("wavtable.dat", 4 << 20);
        size_t cueCount = 0;
        for (auto &[id, chapter] : story) {
            chapter.firstLine = messages;
            Sc3 script;
            if (!source(id, script) || !compile(script, chapter)) {
                error = "无法读取 SC3 剧本 " + scripts.at(id);
                return false;
            }
            if (id == initial && index.at(index.label(20), "\0\x0b")) {
                u32 end = index.label(21);
                for (u32 pos = index.label(20); pos < end; ++pos)
                    if (index.at(pos, "\x01\x22\x01\0\xa0\x20\0\0"))
                        chapter.cues.push_back({Op::Movie, 32});
            }
            for (u32 target : {chapter.next, chapter.alternate})
                if (target && (target <= id || !story.contains(target))) {
                    error = "无效的章节跳转 " + scripts.at(id);
                    return false;
                }
            messages += u32(chapter.lines.size());
            cueCount += chapter.cues.size();
            if (messages > 100000 || cueCount > 500000) {
                error = "剧本过大";
                return false;
            }
        }
        decodeImage = decode;
        return true;
    }

    bool loadFont();
    static constexpr int messageWidth = 1440, messagePitch = 75;
    // Remote speech uses 36 px cells. Wrap and pitch are expressed
    // in the 48 px units of the original glyph atlas.
    static constexpr int callWidth = 20 * 48, callPitch = 72;
    struct Edge {
        int x, top, bottom;
    };
    bool bitmapText(string_view run, Image &out, vector<Edge> *edges = nullptr,
                    int wrapPixels = 0, int pitch = 54, int surface = 0, bool handset = false, bool centered = false) const;
    bool character(u32 id, u32 face, Image &out, u32 mouth = 0) const;
    u32 mouth(u32 voice, u32 tick) const {
        if (lip.size() < 4)
            return 0;
        u32 count = le(&lip[0]);
        if (count > (lip.size() - 4) / 4 || voice >= count)
            return 0;
        auto meta = &lip[4 + 4 * voice];
        if (tick >= le16(meta + 2))
            return 0;
        size_t index = 4 + count * 4 + le16(meta) * 4 + tick / 4;
        if (index >= lip.size())
            return 0;
        return min(2u, (lip[index] >> (2 * (tick % 4))) & 3u);
    }
    static bool decode(const Resources &, const string &, Image &);
    void drawLine(Stage &stage, const string &run, float x, float y, float w, float h) const {
        if (!stage.ready || run.empty())
            return;
        auto tex = stage.texture(*this, "text/" + run);
        if (!tex.id)
            return;
        float scale = min({w / tex.w, h / tex.h, w / (40 * 48)});
        stage.drawQuad(tex.id, x, y, tex.w * scale, tex.h * scale, 0xffffffff, false);
    }
};
} // namespace ocha::mages
