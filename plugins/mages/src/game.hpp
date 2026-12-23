#pragma once
#include "cinema.hpp"
#include "records.hpp"
#include "pc.hpp"

namespace ocha::mages {
namespace {
struct Collection {
    u32 fingerprint = 0;
    u64 awards = 0;
    array<u8, 512> gallery{}, tips{};
    array<u8, 128> music{}, films{};
    array<u8, 999> read{};
    u32 wallpaper = 0, tone = 0;
    array<u8, 19> pictures{1, 1, 1};
    array<u8, 11> tones{1, 1, 1, 1, 1, 1, 1};
};

struct Game : Reader<Player, Book, Game, StorySaves> {
    Game() : Reader("mages-sg-v3") {}
    ~Game() { cinema.stop(stage); }
    int onParse(ocha_session h);
    enum Tab {
        Inbox,
        Sent,
        Tips,
        Forum,
        Album,
        Music,
        Movies,
        Records,
        Wallpaper,
        Ringtone,
        Closed
    };
    enum {
        Tabs = 200,
        Item = 220,
        Prev = 240,
        More,
        Leave,
        Replay,
        SkipFilm,
        ToggleFilm,
        PrevText,
        MoreText,
        ReturnList,
        ApplyWall,
        Send,
        Edit,
        LatestTip,
        Pad = 260,
        Explore = 280,
        BackToMail,
        PrevFile,
        NextFile,
        UseFile,
        ContinueMail,
        PrevPost,
        NextPost,
        SkipRead,
        PrevSlots,
        NextSlots,
        PrevCG,
        NextCG,
        ScrollPosts,
        LogVoice = 300,
        LogReturn = 310
    };
    static constexpr const char *names[] = {"收件箱", "已发送", "TIPS",     "@channel", "CG 回想",
                                            "音乐",   "影片",   "通关记录", "手机壁纸", "铃声"};
    static constexpr u32 cyan = 0xff8de4e9;
    Tab tab = Closed;
    int page = 0, sheet = 0, detail = -1;
    vector<u32> rows;
    vector<string> pages;
    string lastVoice, digits;
    int composing = -1;
    Cinema cinema;
    float layerTime = 0;
    bool playingLayer = false;
    array<string, 4> running{};
    Collection collection;
    Progress progress;
    Pc pc;
#include "pc_controls.inl"
#include "pc_render.inl"
#include "pc_library.inl"
#include "pc_save.inl"
    RecordsData records{}, persistedRecords{};
    static constexpr u32 bonusMail = 645, albumMail = 512;
    static constexpr const char *recordFile = "mages-records-v1";
    bool hasBonus() const { return records.got(19) && arc.mail.size() > bonusMail; }
    bool unread(u32 id) const {
        return id == bonusMail ? !collection.read[id] : !player.phone.has(id, 1);
    }
    void syncRecords() {
        records.check();
        if (records == persistedRecords)
            return;
        if (host &&
            !runtime::writeSaveFile(ocha_save_dir(host), recordFile, &records, sizeof records)) {
            message("通关记录保存失败");
            return;
        }
        persistedRecords = records;
    }
    u32 pendingRead = 0;
    int fileIndex = -1, slotPage = 0;
    // The second video mail is a scene, not a BK2. Read its original text
    // and voice cues without running any of its story or mailbox commands.
    static constexpr int firstVideoLine = 11, lastVideoLine = 112, clearSignal = 14;
    int videoLine = -1;
    void showVideoLine(int line) {
        if (line >= clearSignal && videoLine < clearSignal)
            cinema.stop(stage);
        videoLine = line;
        if (line > 0)
            sound.play(arc, 0, line < 16 ? "" : line < 102 ? "bgm/22" : "bgm/58");
        string voice;
        auto it = arc.story.find(184);
        if (line > 0 && it != arc.story.end()) {
            for (auto cue : it->second.cues)
                if (cue.op == Op::Say && cue.a == u32(line)) {
                    if (cue.b) {
                        applyVoice(cue.b);
                        voice = "voice/" + to_string(cue.b);
                    }
                    break;
                }
        }
        sound.play(arc, 1, voice);
    }
    void closeFile() {
        if (videoLine >= 0) {
            cinema.stop(stage);
            sound.play(arc, 1, {});
            if (videoLine > 0)
                sound.play(arc, 0, player.scene.music);
            videoLine = -1;
        }
        fileIndex = -1;
    }
    vector<int> postPages;
    bool scrolling = false;
    float postOffset = 0;
    void resetScroll() {
        scrolling = false;
        postOffset = 0;
    }
    bool inForum() const {
        return !hidden && panel == Panel::None && fileIndex < 0 &&
               ((tab == Forum && detail >= 0) ||
                (tab == Closed && !atTitle && player.menu == Player::Menu::Forum));
    }
    // Keep manual paging and the script's jump targets aligned with the
    // scrolling text. Stop before leaving the thread or acting on the story.
    static constexpr float postStride = 304;
    void tickPost(float dt) {
        if (!scrolling || inBackground || !inForum() || !isfinite(dt))
            return;
        if (sheet + 1 >= int(pages.size())) {
            resetScroll();
            return;
        }
        postOffset += clamp(dt, 0.f, .25f) * (12 + 3 * min(4u, u32(saves.speed)));
        if (postOffset >= postStride) {
            ++sheet;
            postOffset -= postStride;
            if (sheet + 1 >= int(pages.size()))
                resetScroll();
        }
    }
    void drawPosts(float x, float y, float w, float h) {
        if (size_t(sheet) >= pages.size() || !stage.ready)
            return;
        if (!postOffset) {
            run(pages[sheet], x, y, w, h, 25);
            return;
        }
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        glEnable(GL_SCISSOR_TEST);
        glScissor(int(x * stage.surfaceW / 1280), int((720 - y - h) * stage.surfaceH / 720),
                  int(w * stage.surfaceW / 1280), int(h * stage.surfaceH / 720));
#endif
        for (int i = 0; i < 3 && sheet + i < int(pages.size()); ++i)
            run(pages[sheet + i], x, y - postOffset + i * postStride, w, min(h, postStride - 12),
                25);
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        glDisable(GL_SCISSOR_TEST);
#endif
    }
    bool seen = false, readingMail = false;
    int returnSheet = 0;
    u32 watching = Player::empty;
    bool missingDecoder = false, inBackground = false;
    int pageSize() const { return tab == Album ? 9 : 7; }
    static constexpr const char *extras = "mages-collection-v1";
    static constexpr const char *readFile = "mages-read-v1";
    void saveProgress() {
        if (!host || !pendingRead)
            return;
        if (runtime::writeSaveFile(ocha_save_dir(host), readFile, &progress, sizeof(progress)))
            pendingRead = 0;
        else
            message("阅读记录保存失败");
    }

    void saveCollection() {
        if (!runtime::writeSaveFile(ocha_save_dir(host), extras, &collection, sizeof(collection)))
            message("资料保存失败");
    }
    int onStart(ocha_session h, ocha_event e) {
        tab = Closed;
        slotPage = pendingRead = 0;
        closeFile();
        watching = Player::empty;
        inBackground = false;
        running = {};
        auto directory = ocha_save_dir(h);
        u32 header = 0;
        bool oldFormat = !runtime::loadSaveFile(directory, saveName, &header, sizeof header);
        if (Reader::onStart(h, e))
            return -1;
        if (oldFormat) {
            Saves old{};
            if (runtime::loadSaveFile(directory, "mages-sg-v2", &old, sizeof old) &&
                upgrade(arc, old, saves))
                persist();
        }
        if (!runtime::loadSaveFile(directory, readFile, &progress, sizeof progress) ||
            progress.fingerprint != arc.fingerprint)
            progress = {};
        progress.fingerprint = arc.fingerprint;
        collection = {};
        if (!runtime::loadSaveFile(ocha_save_dir(h), extras, &collection, sizeof(collection)) ||
            collection.fingerprint != arc.fingerprint)
            collection = {};
        collection.fingerprint = arc.fingerprint;
        if (collection.wallpaper >= min(collection.pictures.size(), arc.wallpaperNames.size()))
            collection.wallpaper = 0;
        if (collection.tone >= collection.tones.size())
            collection.tone = 0;
        records = {};
        if (!runtime::loadSaveFile(directory, recordFile, &records, sizeof records) ||
            records.fingerprint != arc.fingerprint) {
            records = {};
            records.fingerprint = arc.fingerprint;
            records.fromPrevious(collection.awards);
            if (collection.wallpaper)
                records.give(28);
            if (collection.tone)
                records.give(29);
            for (u32 id = 0; id < min(collection.read.size(), arc.mail.size()); ++id)
                if (collection.read[id] && arc.mail[id].incoming())
                    records.mail(id);
            persistedRecords = {};
        } else
            persistedRecords = records;
        syncRecords();
        loadDesktop(directory);
        beginStartup();
        missingDecoder = !arc.movies.empty() && !cinema.load(h);
        ocha_input(h, Tabs, OCHA_DEV_KEY, "KeyM", "手机");
        ocha_input(h, Tabs + int(Tips), OCHA_DEV_KEY, "KeyT", "TIPS");
        return 0;
    }
    int onStop(ocha_session, ocha_event) {
        storeHistory();
        saveProgress();
        cinema.stop(stage);
        cinema.library.close();
        stop();
        return 0;
    }
    int onPause(ocha_session h, ocha_event e) {
        storeHistory();
        saveProgress();
        pc.resumeSkip = false;
        if (pc.force) {
            pc.force = false;
            automatic = 0;
        }
        inBackground = true;
        cinema.audio.stopAudio();
        return Reader::onPause(h, e);
    }
    int onResume(ocha_session h, ocha_event e) {
        inBackground = false;
        if (!showing())
            return Reader::onResume(h, e);
        return 0;
    }
    int onSurface(ocha_session h, ocha_event e) {
        if (stage.window != e->window || !e->window)
            cinema.release(stage);
        return Reader::onSurface(h, e);
    }
    int onTimer(ocha_session h, ocha_event e) {
        if (tab != Closed || showing() || fileIndex >= 0 || pc.system || pc.help >= 0)
            return 0;
        if (automatic == 1 && isTyping()) {
            tell(OCHA_NOTICE_TIMER, "150");
            return 0;
        }
#ifdef __ANDROID__
        // Do not cut long voiced lines short in auto mode.
        if (pc.settings.sync && automatic == 1 && !player.scene.voice.empty() && elapsed < 120000) {
            lock_guard<mutex> guard(sound.lock);
            if (sound.running && sound.tracks[1]) {
                tell(OCHA_NOTICE_TIMER, "180");
                return 0;
            }
        }
#endif
        if (automatic == 2 && !pc.settings.phoneStop && panel == Panel::None &&
            player.choices.empty())
            pc.resumeSkip = true;
        return Reader::onTimer(h, e);
    }
    int onTouch(ocha_session h, ocha_event e) {
        if (showing()) {
            extraAction(SkipFilm);
            return 0;
        }
        if (pc.question >= 0 || pc.overwrite >= 0) {
            pressed = 0;
            for (const auto &b : buttons())
                if (b.hit(e->x, e->y)) {
                    action(b.command);
                    break;
                }
            return 0;
        }
        if (panel == Panel::Save || panel == Panel::Load) {
            pressed = 0;
            // The lock target is inside the slot. Test it before the full cell.
            for (auto &b : buttons())
                if (b.command >= Pc::SaveLock && b.command < Pc::SaveLock + 8 && b.hit(e->x, e->y)) {
                    action(b.command);
                    return 0;
                }
        }
        if (tab == Tips) {
            for (int id : {2, 5}) {
                auto track = layout::tips[id];
                if (!Pc::region(0, {}, track).hit(e->x, e->y))
                    continue;
                float fraction = clamp((1.5f * e->y - track.y - 50) / (track.h - 100), 0.f, 1.f);
                if (id == 2) {
                    auto entries = tipEntries();
                    int index = int(roundf(fraction * (entries.size() - 1)));
                    focusTip(index, entries);
                    if (entries[index] >= 0)
                        openTip(entries[index]);
                } else if (!pages.empty())
                    sheet = int(roundf(fraction * (pages.size() - 1)));
                pressed = 0;
                return 0;
            }
        }
        if (panel == Panel::Settings && touchSetting(e->x, e->y))
            return 0;
        if (pc.system || pc.help >= 0 || pc.phone != Pc::Off) {
            pressed = 0;
            for (auto &b : buttons())
                if (b.hit(e->x, e->y - (pc.phone != Pc::Off ? phoneOffset() : 0))) {
                    action(b.command);
                    return 0;
                }
            action(OCHA_ACT_BACK);
            return 0;
        }
        if (atTitle && panel == Panel::None && tab == Closed && pc.sub != Pc::Main) {
            pressed = 0;
            for (const auto &b : buttons())
                if (b.hit(e->x, e->y)) {
                    action(b.command);
                    return 0;
                }
            action(Pc::CloseTitle);
            return 0;
        }
        if ((tab != Closed && !atTitle) || videoLine >= 0) {
            pressed = 0;
            for (const auto &b : buttons())
                if (b.hit(e->x, e->y)) {
                    action(b.command);
                    return 0;
                }
            if (videoLine > 0)
                action(MoreText);
            return 0;
        }
        return Reader::onTouch(h, e);
    }
    static vector<string> paginate(const string &run, unsigned columns = 36, unsigned lines = 10) {
        vector<string> out(1);
        unsigned x = 0, y = 0;
        for (size_t i = 0; i < run.size();) {
            if (y == lines) {
                out.emplace_back();
                y = 0;
            }
            u8 c = run[i++];
            if (c && i < run.size()) {
                out.back() += char(c);
                out.back() += run[i++];
                if (c == 4)
                    continue;
                if (++x < columns)
                    continue;
            }
            x = 0;
            if (++y < lines)
                out.back() += char(0);
        }
        return out;
    }
    void forumPages(u32 id) {
        resetScroll();
        pages.clear();
        postPages.clear();
        if (id >= arc.threads.size())
            return;
        auto stops = arc.forumStops.find(id);
        string content;
        auto commit = [&]() {
            if (content.empty())
                return;
            postPages.push_back(int(pages.size()));
            auto block = paginate(content, 33);
            pages.insert(pages.end(), block.begin(), block.end());
            content.clear();
        };
        u32 row = 0;
        for (const auto &line : arc.threads[id]) {
            if (stops != arc.forumStops.end() &&
                binary_search(stops->second.begin(), stops->second.end(), row))
                commit();
            if (!content.empty())
                content += char(0);
            content += line;
            ++row;
        }
        commit();
    }
    void unlockMail(u32 id) {
        if (id >= arc.mail.size())
            return;
        u32 slot = arc.mail[id].attachment;
        if (slot >= arc.attachments.size())
            return;
        const auto &files = arc.attachments[slot];
        for (u32 image : files.images)
            if (image + 3 < min(arc.wallpaperNames.size(), collection.pictures.size()))
                collection.pictures[image + 3] = 1;
        for (u32 tone : files.tones)
            if (tone < collection.tones.size())
                collection.tones[tone] = 1;
        for (u32 article : files.articles)
            if (article < progress.boards.size() && !progress.boards[article]) {
                progress.boards[article] = 1;
                ++pendingRead;
            }
    }
    const Attachment *attachment() const {
        int id = tab == Closed ? (readingMail                          ? int(player.phone.last)
                                  : player.menu == Player::Menu::Reply ? int(player.target)
                                                                       : -1)
                 : (tab == Inbox || tab == Sent) ? detail
                                                 : -1;
        if (size_t(id) >= arc.mail.size())
            return nullptr;
        auto index = arc.mail[id].attachment;
        if (index >= arc.attachments.size() || !arc.attachments[index].count())
            return nullptr;
        return &arc.attachments[index];
    }
    void viewFile(int index) {
        auto item = attachment();
        if (!item || index < 0 || size_t(index) >= item->count())
            return;
        if (fileIndex < 0)
            returnSheet = sheet;
        fileIndex = index;
        if (item->video())
            showVideoLine(item->kind == 0 ? 0 : firstVideoLine);
        records.file(*item, size_t(index));
        syncRecords();
        focus = sheet = 0;
        pages.clear();
        if (!item->articles.empty())
            forumPages(item->articles[index]);
        if (!item->tones.empty() && item->tones[index] < arc.tones.size())
            sound.play(arc, 2, "se/" + to_string(arc.tones[item->tones[index]]));
    }
    void backToMail() {
        closeFile();
        focus = 0;
        bool story = tab == Closed;
        u32 id = story ? (readingMail ? player.phone.last : player.target) : u32(detail);
        if (id < arc.mail.size())
            pages = paginate(arc.mail[id].body, story ? 36 : 33, story ? 8 : 10);
        sheet = clamp(returnSheet, 0, max(0, int(pages.size()) - 1));
    }
    void documentButtons(vector<Button> &buttons) const {
        if (auto item = attachment(); item && composing < 0) {
            if (fileIndex >= 0) {
                buttons = {{BackToMail, "返回邮件", 132, 597, 192, 56}};
                if (videoLine > 0) {
                    buttons.insert(buttons.begin(),
                                   {MoreText, videoLine == lastVideoLine ? "结束" : "下一句", 922,
                                    597, 206, 56});
                    if (videoLine > firstVideoLine)
                        buttons.push_back({PrevText, "上一句", 702, 597, 183, 56});
                    buttons.push_back({Replay, "重听", 502, 597, 162, 56});
                    return;
                }
                if (fileIndex)
                    buttons.push_back({PrevFile, "上个附件", 359, 597, 160, 56});
                if (fileIndex + 1 < int(item->count()))
                    buttons.push_back({NextFile, "下个附件", 540, 597, 160, 56});
                if ((!item->images.empty() &&
                     item->images[fileIndex] + 3 < arc.wallpaperNames.size()) ||
                    !item->tones.empty())
                    buttons.push_back({UseFile, item->tones.empty() ? "设为壁纸" : "设为铃声", 924,
                                       597, 206, 56});
                if (sheet)
                    buttons.push_back({PrevText, "上一页", 1010, 270, 146, 48});
                if (sheet + 1 < int(pages.size()))
                    buttons.push_back({MoreText, "下一页", 1010, 334, 146, 48});
            } else
                buttons.push_back(
                    {Explore, item->video() ? "播放影像" : "附件 × " + to_string(item->count()),
                     1018, tab == Closed ? 89.f : 128.f, 160, 48});
        }
    }
    void onPage() {
        resetScroll();
        sheet = 0;
        closeFile();
        pageDesktop();
        readingMail = false;
        composing = -1;
        digits.clear();
        pages.clear();
        lastVoice = player.scene.voice;
        for (int i = 0; i < 4; ++i) {
            if (player.ended) {
                running[i].clear();
            } else if (player.changed[i] || player.loops[i] != running[i]) {
                const auto &name = player.changed[i] ? player.effects[i] : player.loops[i];
                sound.play(arc, 2 + i, name, !player.loops[i].empty());
                running[i] = player.loops[i];
            }
        }
        if (player.menu == Player::Menu::Forum)
            forumPages(player.target);
        if (player.menu == Player::Menu::Reply ||
            (player.menu == Player::Menu::Phone && player.flag == 46)) {
            u32 id = player.menu == Player::Menu::Reply ? player.target : player.phone.last;
            if (id < arc.mail.size())
                pages = paginate(arc.mail[id].body, 36, 8);
        }
        if (player.filmActive())
            automatic = 0;
        auto before = collection;
        seen = false;
        if (!player.text.empty() && player.chapter) {
            seen = progress.visit(player.chapter->firstLine + player.currentLine);
            if (!seen) {
                ++pendingRead;
                if (!pc.force && !progress.skipAll && automatic == 2)
                    automatic = 0;
            }
        }
        for (u32 id : player.boards)
            if (id < progress.boards.size() && !progress.boards[id]) {
                progress.boards[id] = 1;
                ++pendingRead;
            }
        records.visit(player);
        syncRecords();
        collection.awards |= player.awards;
        if (player.menu == Player::Menu::Phone && player.flag == 47 &&
            collection.tone < arc.tones.size())
            sound.play(arc, 2, "se/" + to_string(arc.tones[collection.tone]));
        for (u32 id : player.phone.log)
            if (player.phone.has(id, 1))
                unlockMail(id);
        if (pendingRead >= 32 || player.ended || !player.choices.empty())
            saveProgress();
        if (player.ended) {
            constexpr u32 ends[] = {125, 141, 155, 176, 179, 187};
            for (int i = 0; i < 6; ++i)
                if (player.script == ends[i])
                    collection.awards |= u64(1) << (48 + i);
        }
        for (u32 id : player.unlocked)
            if (id < collection.tips.size() && !collection.tips[id]) {
                pc.recentTips.push_back(id);
                collection.tips[id] = 1;
            }
        for (auto &bg : player.planes)
            if (bg.visible && bg.id < collection.gallery.size())
                collection.gallery[bg.id] = 1;
        if (player.film < collection.films.size())
            collection.films[player.film] = 1;
        if (player.videoLayer < collection.films.size())
            collection.films[player.videoLayer] = 1;
        unsigned id;
        if (sscanf(player.scene.music.c_str(), "bgm/%u", &id) == 1 && id < collection.music.size())
            collection.music[id] = 1;
        if (memcmp(&before, &collection, sizeof(before)))
            saveCollection();
    }

    bool showing() const {
        return watching != Player::empty ||
               (!atTitle && panel == Panel::None && player.filmActive());
    }
    void endMovie() {
        cinema.stop(stage);
        sound.pause(inBackground);
        if (watching != Player::empty)
            watching = Player::empty;
        else if (!atTitle && player.filmActive())
            next();
    }
    bool customFrame(float dt, bool &playing) {
        tickDesktop(dt, playing);
        if (scrolling && inForum() && !inBackground) {
            tickPost(dt);
            playing |= scrolling;
        }
        if (videoLine >= 0) {
            layerTime = inBackground ? 0 : dt;
            playing =
                !inBackground && videoLine < clearSignal && !missingDecoder && !arc.film(6).empty();
            return false;
        }
        bool layer = pc.intro == Pc::Ready && !showing() && !missingDecoder &&
                     (atTitle ? !arc.film(37).empty() : player.videoLayer != Player::empty);
        if (playingLayer && !layer)
            cinema.stop(stage);
        playingLayer = layer;
        layerTime = inBackground ? 0 : dt;
        if (layer && !inBackground && tab == Closed && panel == Panel::None &&
            (atTitle || !cinema.finished || player.videoLayer != 28))
            playing = true;
        if (showing()) {
            u32 id = watching == Player::empty ? player.film : watching;
            sound.pause(true);
            if (missingDecoder || !cinema.show(stage, arc.film(id), inBackground ? 0 : dt)) {
                if (cinema.route.empty())
                    message("无法打开视频，请检查插件中的解码库");
                endMovie();
                ocha_request_frames(host, 1);
                return true;
            }
            ocha_ui(host, {ocha_button(ToggleFilm, cinema.paused ? "继续播放" : "暂停"),
                           ocha_button(SkipFilm, "跳过视频")});
            ocha_request_frames(host, !inBackground && !cinema.paused);
            return true;
        }
        if (!atTitle && panel == Panel::None && tab == Closed && !player.scene.voice.empty())
            playing |= player.animateMouth(u32(min(elapsed, 100000.0) * .006));
        return false;
    }
    void list(Tab item) {
        resetScroll();
        pc.resumeSkip = false;
        if (tab == Music && item != Music)
            sound.play(arc, 0, atTitle ? theme : player.scene.music);
        tab = item;
        pc.achievements = false;
        pc.firstTip = 0;
        pc.tipGroup = -1;
        automatic = focus = sheet = page = 0;
        detail = -1;
        closeFile();
        postPages.clear();
        rows.clear();
        pages.clear();
        if (item == Closed)
            return;
        if (item == Inbox || item == Sent) {
            for (auto it = player.phone.log.rbegin(); it != player.phone.log.rend(); ++it)
                if (*it < arc.mail.size() && arc.mail[*it].incoming() == (item == Inbox))
                    rows.push_back(*it);
            if (item == Inbox && hasBonus() &&
                find(rows.begin(), rows.end(), bonusMail) == rows.end())
                rows.push_back(bonusMail);
            if (item == Sent && !atTitle && !rows.empty()) {
                records.give(24);
                syncRecords();
            }
        } else if (item == Tips) {
            for (u32 i = 0; i < min(arc.tips.size(), collection.tips.size()); ++i)
                if (collection.tips[i])
                    rows.push_back(i);
        } else if (item == Forum) {
            for (u32 i = 0; i < arc.threads.size(); ++i)
                if (i < progress.boards.size() && progress.boards[i])
                    rows.push_back(i);
        } else if (item == Album) {
            for (u32 i = 207; i < 340; ++i)
                if (collection.gallery[i] && arc.find("bg/" + to_string(i)))
                    rows.push_back(i);
            for (u32 id : {0u, 1u, 2u, 3u, 14u, 15u})
                if (records.pictures >> id & 1)
                    rows.push_back(albumMail + id);
        } else if (item == Music) {
            for (auto &[i, name] : arc.music)
                if (i < collection.music.size() && collection.music[i])
                    rows.push_back(i);
        } else if (item == Movies) {
            for (u32 i = 0; i < size(Book::films); ++i)
                if (i != 31 && !arc.film(i).empty() &&
                    (collection.films[i] || i == 33 || i == 37 || (collection.awards >> 53 & 1)))
                    rows.push_back(i);
        } else if (item == Wallpaper) {
            for (u32 i = 0; i < min(collection.pictures.size(), arc.wallpaperNames.size()); ++i)
                if (collection.pictures[i])
                    rows.push_back(i);
        } else if (item == Ringtone) {
            for (u32 i = 0; i < min(collection.tones.size(), arc.tones.size()); ++i)
                if (collection.tones[i])
                    rows.push_back(i);
        } else if (item == Records) {
            for (u32 i = 48; i < 54; ++i)
                rows.push_back(i);
            for (u32 i = 0; i < size(RecordsData::labels); ++i)
                rows.push_back(i);
        }
    }
    void select(u32 id) {
        focus = sheet = 0;
        closeFile();
        if (tab == Inbox && player.reopen(id)) {
            tab = Closed;
            detail = -1;
            present();
            return;
        }
        if (tab == Movies) {
            watching = id;
            return;
        }
        if (tab == Music) {
            sound.play(arc, 0, "bgm/" + to_string(id));
            return;
        }
        if (tab == Records)
            return;
        if (tab == Ringtone) {
            if (collection.tone != id) {
                records.give(29);
                syncRecords();
            }
            collection.tone = id;
            sound.play(arc, 2, "se/" + to_string(arc.tones[id]));
            saveCollection();
            return;
        }
        detail = int(id);
        if (tab == Album || tab == Wallpaper)
            return;
        if (tab == Inbox || tab == Sent) {
            pages = paginate(arc.mail[id].body, 33);
            if (tab == Inbox) {
                records.mail(id);
                syncRecords();
            }
            if (tab == Inbox && id != bonusMail && player.readInbox(id)) {
                saves.latest = player.mark;
                persist();
            }
            unlockMail(id);
            saveProgress();
            collection.read[id] = 1;
            saveCollection();
        } else if (tab == Tips)
            pages = paginate(arc.tips[id].body, 33);
        else if (tab == Forum)
            forumPages(id);
    }
    void extraButtons(vector<Button> &buttons) const {
        if (desktopButtons(buttons))
            return;
        if (panel == Panel::History) {
            int end = int(player.backlog.size()) - historyOffset, start = max(0, end - 4);
            buttons = {{Close, "返回", 517, 552, 246, 56}};
            if (start)
                buttons.push_back({OCHA_ACT_LEFT, "更早", 250, 552, 212, 56});
            if (historyOffset)
                buttons.push_back({OCHA_ACT_RIGHT, "更新", 818, 552, 212, 56});
            for (int i = start; i < end; ++i) {
                float y = 174 + 91.f * (i - start);
                if (player.backlog[i].voice != Player::empty)
                    buttons.push_back({LogVoice + i - start, "重听", 874, y, 101, 54});
                buttons.push_back({LogReturn + i - start, "回到此处", 986, y, 147, 54});
            }
            return;
        }
        if (panel != Panel::None || hidden || showing())
            return;
        if (fileIndex >= 0) {
            documentButtons(buttons);
            return;
        }
        if (tab == Closed) {
            if (player.menu == Player::Menu::Timer) {
                buttons.clear();
                static const char *keys[] = {"1", "2", "3", "4",    "5", "6",
                                             "7", "8", "9", "清除", "0", "#"};
                for (int i = 0; i < 12; ++i)
                    buttons.push_back(
                        {Pad + i, keys[i], 650.f + 135 * (i % 3), 234.f + 76 * (i / 3), 122, 64});
                return;
            }
            if (composing >= 0) {
                buttons = {{Send, "发送", 400, 583, 220, 58}, {Edit, "重选", 650, 583, 220, 58}};
                if (sheet)
                    buttons.push_back({PrevText, "上一页", 1028, 227, 150, 48});
                if (sheet + 1 < int(pages.size()))
                    buttons.push_back({MoreText, "下一页", 1028, 295, 150, 48});
                return;
            }
            if (readingMail)
                buttons = {{ContinueMail, "继续剧情", 520, 583, 240, 58}};
            documentButtons(buttons);
            if (inForum() && sheet + 1 < int(pages.size()))
                buttons.push_back(
                    {ScrollPosts, scrolling ? "暂停滚动" : "自动滚动", 1028, 159, 150, 48});
            if (player.menu == Player::Menu::Forum && postPages.size() > 1) {
                if (sheet)
                    buttons.push_back({PrevPost, "上一帖", 1028, 371, 150, 48});
                if (sheet < postPages.back())
                    buttons.push_back({NextPost, "下一帖", 1028, 432, 150, 48});
            }
            if (player.menu == Player::Menu::Reply) {
                for (u32 i = 0; i < player.replies.size(); ++i)
                    buttons[i].label.clear();
            }
            if (player.menu != Player::Menu::None && pages.size() > 1) {
                if (sheet)
                    buttons.push_back({PrevText, "上一页", 1028, 227, 150, 48});
                if (sheet + 1 < int(pages.size()))
                    buttons.push_back({MoreText, "下一页", 1028, 295, 150, 48});
            }
            return;
        }
        buttons.clear();
        if (tab == Album && detail >= 0) {
            buttons.push_back({ReturnList, "返回", 1100, 635, 152, 56});
            if (!rows.empty() && u32(detail) != rows.front())
                buttons.push_back({PrevCG, "上一张", 28, 635, 152, 56});
            if (!rows.empty() && u32(detail) != rows.back())
                buttons.push_back({NextCG, "下一张", 194, 635, 152, 56});
            return;
        }
        for (int i = 0; i < Closed; ++i) {
            if (atTitle && i < Tips)
                continue;
            buttons.push_back({Tabs + i, names[i], 58, 95.f + 50 * i, 194, 45, tab == i});
        }
        if (detail >= 0) {
            buttons.push_back({ReturnList, "返回列表", 308, 612, 192, 48});
            documentButtons(buttons);
            if (inForum() && sheet + 1 < int(pages.size()))
                buttons.push_back(
                    {ScrollPosts, scrolling ? "暂停滚动" : "自动滚动", 525, 612, 175, 48});
            if (tab == Wallpaper)
                buttons.push_back({ApplyWall, "设为壁纸", 878, 612, 210, 48});
            if (sheet)
                buttons.push_back({PrevText, "上一页", 820, 612, 148, 48});
            if (sheet + 1 < int(pages.size()))
                buttons.push_back({MoreText, "下一页", 985, 612, 148, 48});
        } else {
            for (int i = 0; i < pageSize() && pageSize() * page + i < int(rows.size()); ++i) {
                auto id = rows[page * pageSize() + i];
                string name;
                if (tab == Album) {
                    buttons.push_back(
                        {Item + i, "", 310.f + 294 * (i % 3), 116.f + 162 * (i / 3), 278, 156});
                    continue;
                }
                if (tab == Movies)
                    name = Book::films[id];
                if (tab == Music)
                    name = arc.music.at(id);
                if (tab == Records && id < size(RecordsData::labels))
                    name = string(records.got(id) ? "已达成    " : "未达成    ") +
                           RecordsData::labels[id];
                buttons.push_back({Item + i, name, 308, 116.f + 68 * i, 874, 58});
            }
            if (page)
                buttons.push_back({Prev, "上一页", 820, 612, 148, 48});
            if (int(rows.size()) > pageSize() * (page + 1))
                buttons.push_back({More, "下一页", 985, 612, 148, 48});
        }
        buttons.push_back({Leave, "关闭", 58, 612, 194, 48});
    }
    bool extraAction(int cmd) {
        if (desktopAction(cmd))
            return true;
        if (panel != Panel::None && cmd == OCHA_ACT_CONFIRM) {
            auto b = buttons();
            if (size_t(focus) < b.size())
                return extraAction(b[focus].command);
        }
        if (panel == Panel::History) {
            if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_UP ||
                cmd == OCHA_ACT_DOWN) {
                if ((cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_UP) &&
                    historyOffset + 4 < int(player.backlog.size()))
                    historyOffset += 4;
                if ((cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_DOWN) && historyOffset > 0)
                    historyOffset -= 4;
                return true;
            }
            if ((cmd >= LogVoice && cmd < LogVoice + 4) ||
                (cmd >= LogReturn && cmd < LogReturn + 4)) {
                int end = int(player.backlog.size()) - historyOffset;
                int i = max(0, end - 4) + (cmd >= LogReturn ? cmd - LogReturn : cmd - LogVoice);
                if (i < 0 || i >= end)
                    return true;
                auto &line = player.backlog[i];
                if (cmd < LogReturn) {
                    if (line.voice != Player::empty) {
                        applyVoice(line.voice);
                        sound.play(arc, 1, "voice/" + to_string(line.voice));
                    }
                } else {
                    auto bookmark = player.mark;
                    bookmark.page = line.page;
                    bookmark.count = line.count;
                    open(bookmark);
                }
                return true;
            }
        }
        if (cmd == NewGame) {
            running = {};
            saveProgress();
        }
        if (showing()) {
            if (cmd == ToggleFilm)
                cinema.pause(!cinema.paused);
            else if (cmd == SkipFilm || cmd == OCHA_ACT_CONFIRM || cmd == OCHA_ACT_BACK ||
                     cmd == OCHA_ACT_SKIP)
                endMovie();
            return true;
        }
        if (panel != Panel::None || hidden)
            return false;
        if (cmd == Explore && composing < 0 && attachment()) {
            viewFile(0);
            return true;
        }
        if (fileIndex >= 0) {
            auto item = attachment();
            if (!item || size_t(fileIndex) >= item->count()) {
                backToMail();
                return true;
            }
            if (cmd == OCHA_ACT_CONFIRM) {
                auto choices = buttons();
                if (size_t(focus) < choices.size())
                    cmd = choices[focus].command;
            }
            if (cmd == OCHA_ACT_BACK || cmd == BackToMail)
                backToMail();
            else if (videoLine > 0 && (cmd == MoreText || cmd == OCHA_ACT_RIGHT)) {
                if (videoLine == lastVideoLine)
                    backToMail();
                else
                    showVideoLine(videoLine + 1);
            } else if (videoLine > 0 && (cmd == PrevText || cmd == OCHA_ACT_LEFT))
                showVideoLine(max(firstVideoLine, videoLine - 1));
            else if (videoLine > 0 && cmd == Replay)
                showVideoLine(videoLine);
            else if (cmd == PrevFile || cmd == NextFile)
                viewFile(fileIndex + (cmd == PrevFile ? -1 : 1));
            else if (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN) {
                int n = int(buttons().size());
                if (n)
                    focus = (focus + (cmd == OCHA_ACT_UP ? n - 1 : 1)) % n;
            } else if (cmd == UseFile) {
                if (!item->images.empty() &&
                    item->images[fileIndex] + 3 <
                        min(arc.wallpaperNames.size(), collection.pictures.size())) {
                    if (collection.wallpaper != item->images[fileIndex] + 3)
                        records.give(28);
                    collection.wallpaper = item->images[fileIndex] + 3;
                    collection.pictures[collection.wallpaper] = 1;
                    message("已设置手机壁纸");
                } else if (!item->tones.empty()) {
                    if (collection.tone != item->tones[fileIndex])
                        records.give(29);
                    collection.tone = item->tones[fileIndex];
                    collection.tones[collection.tone] = 1;
                    message("已设置来电铃声");
                }
                syncRecords();
                saveCollection();
            } else if (cmd == PrevText || cmd == MoreText || cmd == OCHA_ACT_LEFT ||
                       cmd == OCHA_ACT_RIGHT) {
                int delta = (cmd == PrevText || cmd == OCHA_ACT_LEFT) ? -1 : 1;
                if (pages.empty())
                    viewFile(fileIndex + delta);
                else
                    sheet = clamp(sheet + delta, 0, int(pages.size()) - 1);
            }
            return true;
        }
        if (tab != Closed) {
            auto visible = buttons();
            if (cmd == OCHA_ACT_CONFIRM && size_t(focus) < visible.size())
                cmd = visible[focus].command;
            if (cmd == Explore) {
                viewFile(0);
                return true;
            }
            if (tab == Album && detail >= 0 &&
                (cmd == PrevCG || cmd == NextCG || cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)) {
                auto it = find(rows.begin(), rows.end(), u32(detail));
                if (it != rows.end()) {
                    int delta = cmd == PrevCG || cmd == OCHA_ACT_LEFT ? -1 : 1;
                    int index = clamp(int(it - rows.begin()) + delta, 0, int(rows.size()) - 1);
                    page = index / pageSize();
                    select(rows[index]);
                }
                return true;
            }
            if (cmd == OCHA_ACT_BACK)
                cmd = detail >= 0 ? ReturnList : Leave;
            if (cmd == OCHA_ACT_LEFT)
                cmd = detail >= 0 ? PrevText : Prev;
            if (cmd == OCHA_ACT_RIGHT)
                cmd = detail >= 0 ? MoreText : More;
            if (cmd == OCHA_ACT_DOWN || cmd == OCHA_ACT_UP) {
                int n = int(visible.size());
                focus = (focus + (cmd == OCHA_ACT_DOWN ? 1 : n - 1)) % n;
                return true;
            }
        }
        if (cmd >= Tabs && cmd < Tabs + int(Closed)) {
            if (atTitle && cmd < Tabs + int(Tips))
                return true;
            if (player.choices.empty() || atTitle)
                list(Tab(cmd - Tabs));
            return true;
        }
        if (inForum()) {
            if (cmd == ScrollPosts) {
                scrolling = !scrolling && sheet + 1 < int(pages.size());
                return true;
            }
            if (cmd == PrevText || cmd == MoreText || cmd == PrevPost || cmd == NextPost ||
                cmd == ReturnList)
                resetScroll();
        }
        if (cmd == Replay) {
            applyVoice(player.voice);
            sound.play(arc, 1, lastVoice);
            elapsed = 0;
            return true;
        }
        if (cmd == LatestTip && player.latestTip < arc.tips.size()) {
            list(Tips);
            pc.tipGroup = clamp(int(arc.tips[player.latestTip].group), 0, 9);
            openTip(player.latestTip);
            return true;
        }
        if (cmd == PrevText || cmd == MoreText) {
            sheet = clamp(sheet + (cmd == PrevText ? -1 : 1), 0, max(0, int(pages.size()) - 1));
            return true;
        }
        if (tab == Closed) {
            if (player.menu == Player::Menu::Phone && player.flag == 46 &&
                player.phone.last < arc.mail.size()) {
                if (readingMail) {
                    if (cmd == ContinueMail || cmd == OCHA_ACT_CONFIRM || cmd == OCHA_ACT_BACK)
                        next(0);
                    else if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)
                        extraAction(cmd == OCHA_ACT_LEFT ? PrevText : MoreText);
                    return true;
                }
                if (cmd == Option || (cmd == OCHA_ACT_CONFIRM && focus == 0)) {
                    readingMail = true;
                    focus = sheet = 0;
                    records.mail(player.phone.last);
                    syncRecords();
                    unlockMail(player.phone.last);
                    return true;
                }
            }
            if (player.menu == Player::Menu::Forum && (cmd == PrevPost || cmd == NextPost)) {
                if (cmd == PrevPost) {
                    auto it = lower_bound(postPages.begin(), postPages.end(), sheet);
                    if (it != postPages.begin())
                        sheet = *prev(it);
                } else {
                    auto it = upper_bound(postPages.begin(), postPages.end(), sheet);
                    if (it != postPages.end())
                        sheet = *it;
                }
                return true;
            }
            if (player.menu == Player::Menu::Forum &&
                (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)) {
                return extraAction(cmd == OCHA_ACT_LEFT ? PrevText : MoreText);
            }
            if (player.menu == Player::Menu::Timer) {
                if (cmd == OCHA_ACT_CONFIRM)
                    cmd = Pad + focus;
                if (cmd == OCHA_ACT_BACK) {
                    digits.clear();
                    return true;
                }
                if (cmd >= Pad && cmd < Pad + 12) {
                    if (cmd == Pad + 9)
                        digits.clear();
                    else
                        digits += "123456789 0#"[cmd - Pad];
                    if (digits.size() >= 4 || (digits.size() > 1 && digits.back() == '#')) {
                        int code = digits == "120#" ? 0 : digits == "#120" ? 1 : 2;
                        if (code && records.errors < 10) {
                            ++records.errors;
                            syncRecords();
                        }
                        next(code);
                    }
                    return true;
                }
                if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
                    int delta = cmd == OCHA_ACT_UP     ? -3
                                : cmd == OCHA_ACT_DOWN ? 3
                                : cmd == OCHA_ACT_LEFT ? -1
                                                       : 1;
                    focus = (focus + delta + 12) % 12;
                    return true;
                }
            }
            if (player.menu == Player::Menu::Reply) {
                if (composing >= 0) {
                    if (cmd == OCHA_ACT_CONFIRM)
                        cmd = focus ? Edit : Send;
                    if (cmd == Edit || cmd == OCHA_ACT_BACK) {
                        composing = -1;
                        pages = paginate(arc.mail[player.target].body, 36, 8);
                        focus = sheet = 0;
                    } else if (cmd == Send)
                        next(composing);
                    else if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT)
                        focus ^= 1;
                    return true;
                }
                int index = cmd == OCHA_ACT_CONFIRM ? focus : cmd - Option;
                if (size_t(index) < player.replies.size()) {
                    composing = index;
                    pages = paginate(arc.mail[player.replies[index]].body, 36, 8);
                    focus = sheet = 0;
                    return true;
                }
            }
            return false;
        }
        if (cmd == ApplyWall && tab == Wallpaper && detail >= 0) {
            if (collection.wallpaper != u32(detail)) {
                records.give(28);
                syncRecords();
            }
            collection.wallpaper = u32(detail);
            saveCollection();
            message("已设置手机壁纸");
        } else if (cmd >= Item && cmd < Item + pageSize()) {
            size_t index = page * pageSize() + cmd - Item;
            if (index < rows.size())
                select(rows[index]);
        } else if (cmd == Prev || cmd == More) {
            page = clamp(page + (cmd == Prev ? -1 : 1), 0,
                         max(0, (int(rows.size()) - 1) / pageSize()));
            focus = 0;
        } else if (cmd == ReturnList) {
            detail = -1;
            focus = 0;
            pages.clear();
        } else if (cmd == Leave)
            list(Closed);
        return true;
    }
    void run(const string &s, float x, float y, float w, float h, float size = 24) {
        if (s.empty() || !stage.ready)
            return;
        auto tex = stage.texture(arc, "text/" + s);
        if (!tex.id)
            return;
        float scale = min({w / tex.w, h / tex.h, size / 48});
        stage.drawQuad(tex.id, x, y, tex.w * scale, tex.h * scale, white, false);
    }
    void drawButton(const Button &b, bool selected) {
        if (desktopButton(b, selected))
            return;
        if (b.label.empty()) {
            if (selected) {
                stage.drawColorRect(b.x, b.y, b.w, b.h, 0x338cebea);
                stage.drawColorRect(b.x, b.y, 4, b.h, cyan);
            }
            return;
        }
        bool titleMenu = atTitle && tab == Closed && panel == Panel::None;
        float size = b.y >= 660 ? 21.f : b.label.size() > 66 || b.w < 135 ? 22.f : 25.f;
        u32 bar = titleMenu ? 0xff76baff : cyan;
        stage.drawColorRect(b.x, b.y, b.w, b.h, selected ? 0xf6445267 : 0xe1192737);
        stage.drawColorRect(b.x, b.y, selected ? 5.f : 2.f, b.h, selected ? bar : 0x80698495);
        label(b.label, b.x + (titleMenu ? 27 : 6), b.y + (b.h - size * 1.16f) / 2, size,
              b.w - (titleMenu ? 36 : 12), selected ? bar : white, !titleMenu);
    }
    static string date(const Letter &mail) {
        char value[32];
        snprintf(value, sizeof value, "%02u/%02u   %02u:%02u", mail.date / 100, mail.date % 100,
                 mail.time / 100, mail.time % 100);
        return value;
    }
    void mailPage(u32 id, float x, float y, bool body) {
        if (id >= arc.mail.size())
            return;
        auto &item = arc.mail[id];
        run(item.contact, x, y, 394, 35, 28);
        label(date(item), x + 445, y, 23, 252, cyan);
        if (id == bonusMail)
            label("六结局纪念邮件", x, y + 46, 27, 712, cyan);
        else
            run(item.subject, x, y + 46, 712, 35, 27);
        if (item.attachment < arc.attachments.size() && !arc.attachments[item.attachment].count())
            label("剧情附件", x + 694, y, 20, 110);
        if (body && size_t(sheet) < pages.size())
            run(pages[sheet], x, y + 103, 808, 258, 24);
    }
    bool customScreen() {
        if (desktopScreen())
            return true;
        if (panel == Panel::History) {
            stage.drawColorRect(0, 0, 1280, 720, 0xff070912);
            backdrop("backlog");
            label("回看", 146, 108, 32, 476, cyan);
            label("回到此处会更新自动存档", 615, 113, 22, 525, cyan, true);
            int end = int(player.backlog.size()) - historyOffset, start = max(0, end - 4);
            for (int i = start; i < end; ++i) {
                auto &line = player.backlog[i];
                float y = 164 + 91.f * (i - start);
                stage.drawColorRect(136, y + 83, 1003, 1, 0x404b8495);
                arc.drawLine(stage, arc.story.at(line.script).lines[line.line], 143, y, 715, 80);
            }
            return true;
        }
        if (hidden && playingLayer && stage.ready) {
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
            cinema.show(stage, arc.film(player.videoLayer), layerTime, true,
                        player.videoLayer != 28);
            return true;
        }
        if (panel != Panel::None || hidden)
            return false;
        if (fileIndex >= 0) {
            auto item = attachment();
            if (!item || size_t(fileIndex) >= item->count())
                return false;
            tell(OCHA_NOTICE_MODAL, "1");
            stage.drawColorRect(0, 0, 1280, 720, 0xff09131b);
            if (videoLine >= 0) {
                if (videoLine < clearSignal) {
                    if (missingDecoder || !cinema.show(stage, arc.film(6), layerTime, true, true))
                        label("无法播放影像，请检查影片与解码库", 205, 270, 27, 870, cyan, true);
                } else if (stage.ready)
                    stage.picture(arc, "bg/482");
                stage.drawColorRect(0, 565, 1280, 155, 0xc009131b);
                if (videoLine > 0) {
                    auto it = arc.story.find(184);
                    if (it != arc.story.end() && size_t(videoLine) < it->second.lines.size()) {
                        stage.drawColorRect(0, 385, 1280, 180, 0xd909131b);
                        if (stage.ready)
                            arc.drawLine(stage, it->second.lines[videoLine], 60, 396, 1160, 158);
                    }
                    label(to_string(videoLine - firstVideoLine + 1) + " / " +
                              to_string(lastVideoLine - firstVideoLine + 1),
                          328, 610, 22, 164, cyan, true);
                }
                return true;
            }
            stage.drawColorRect(84, 40, 1112, 521, 0xff152534);
            label("附件    " + to_string(fileIndex + 1) + " / " + to_string(item->count()), 126, 72,
                  26, 325, cyan);
            if (!item->images.empty()) {
                if (stage.ready)
                    stage.picture(arc, "attachment/" + to_string(item->images[fileIndex]), 431, 62,
                                  418, 472);
            } else if (!item->tones.empty()) {
                label("来电铃声", 373, 175, 30, 524, cyan, true);
                if (item->tones[fileIndex] < arc.soundNames.size())
                    run(arc.soundNames[item->tones[fileIndex]], 386, 280, 544, 64, 40);
                label("试听中", 373, 393, 25, 524, cyan, true);
            } else if (size_t(sheet) < pages.size()) {
                label("雷NET翔", 440, 72, 28, 400, cyan, true);
                label(to_string(sheet + 1) + " / " + to_string(pages.size()), 968, 72, 24, 176,
                      cyan, true);
                run(pages[sheet], 135, 140, 820, 372, 25);
            }
            return true;
        }
        if (tab == Closed) {
            if (!atTitle && player.choices.empty() && arc.find("data01.dds")) {
                if (stage.ready) {
                    stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
                    if (playingLayer)
                        cinema.show(stage, arc.film(player.videoLayer), layerTime, true,
                                    player.videoLayer != 28);
                    drawDialogue();
                }
                if (player.date)
                    ink(Pc::calendar(player.date), 48, 28, 28, 320);
                if (seen)
                    ink("已读", 1102, 656, 18, 76, cyan, true);
                return true;
            }
            if (!atTitle || !arc.find("title_chip.dds"))
                return false;
            stage.drawColorRect(0, 0, 1280, 720, 0xff090e18);
            if (stage.ready) {
                stage.picture(arc, "title");
                if (playingLayer)
                    cinema.show(stage, arc.film(37), layerTime, true, true);
                titleMenu();
            }
            return true;
        }
        tell(OCHA_NOTICE_MODAL, "1");
        if (tab == Album && detail >= 0) {
            if (stage.ready) {
                if (u32(detail) >= albumMail) {
                    stage.drawColorRect(0, 0, 1280, 720, 0xff09131b);
                    stage.picture(arc, "attachment/" + to_string(detail - albumMail), 321, 0, 638,
                                  720);
                } else
                    stage.picture(arc, "bg/" + to_string(detail));
            }
            return true;
        }
        stage.drawColorRect(0, 0, 1280, 720, 0xff0c151e);
        const char *sheetName = tab == Album     ? "album"
                                : tab == Records ? "clearlist"
                                : tab == Music   ? "music"
                                : tab == Movies  ? "movmenu"
                                : tab == Tips    ? "tipschips"
                                                 : nullptr;
        if (sheetName)
            backdrop(sheetName);
        stage.drawColorRect(280, 42, 934, 638, sheetName ? 0x6b0a1019 : 0xff152534);
        stage.drawColorRect(280, 42, 934, 3, cyan);
        if (!sheetName)
            label("LAB  /  001", 55, 49, 26, 200, cyan, true);
        label(names[tab], 324, 62, 28, 615);
        if (tab == Records) {
            label("成就 " + to_string(records.countAwards()) + "/42     CG " +
                      to_string(records.countCG()) + "/109",
                  562, 66, 22, 405, cyan, true);
            label("已读 " + to_string(progress.countRead()) + " / " + to_string(arc.messages), 318,
                  624, 20, 460, cyan);
        }
        if (detail >= 0) {
            if (tab == Wallpaper) {
                if (stage.ready)
                    stage.picture(arc, "wall/" + to_string(detail), 545, 117, 398, 457);
                return true;
            }
            if (tab == Inbox || tab == Sent)
                mailPage(u32(detail), 336, 130, true);
            if (tab == Tips) {
                auto &tip = arc.tips[detail];
                run(tip.title, 334, 128, 744, 40, 33);
                run(tip.reading, 334, 179, 744, 31, 22);
            }
            if (tab == Forum)
                drawPosts(335, 130, 810, 352);
            else if (tab != Inbox && tab != Sent && size_t(sheet) < pages.size())
                run(pages[sheet], 335, tab == Tips ? 238 : 130, 810, 352, 25);
            label(to_string(sheet + 1) + " / " + to_string(pages.size()), 1004, 65, 22, 146, cyan,
                  true);
        } else {
            label(to_string(rows.size()) + " 项", 1004, 65, 22, 146, cyan, true);
            if (rows.empty())
                label("暂无记录", 356, 295, 28, 784, cyan, true);
            if (tab == Album) {
                for (int i = 0; i < pageSize() && page * pageSize() + i < int(rows.size()); ++i) {
                    auto id = rows[page * pageSize() + i];
                    float x = 310.f + 294 * (i % 3), y = 116.f + 162 * (i / 3);
                    if (stage.ready) {
                        if (id >= albumMail)
                            stage.picture(arc, "attachment/" + to_string(id - albumMail), x + 70, y,
                                          138, 156);
                        else
                            stage.picture(arc, "thumb/" + to_string(id), x, y, 278, 156);
                    }
                    stage.drawColorRect(x, y + 126, 78, 30, 0xd5101e2c);
                    label(id >= albumMail ? "邮件" : "CG " + to_string(id - 206), x, y + 130, 17,
                          78, white, true);
                }
                return true;
            }
            for (int i = 0; i < 7 && page * 7 + i < int(rows.size()); ++i) {
                auto id = rows[page * 7 + i];
                float y = 116.f + i * 68;
                stage.drawColorRect(308, y, 874, 58, sheetName ? 0xa91a222f : 0xff203549);
                if (tab == Inbox || tab == Sent) {
                    auto &item = arc.mail[id];
                    if (tab == Inbox && unread(id))
                        stage.drawColorRect(308, y, 6, 58, cyan);
                    if (item.attachment < arc.attachments.size())
                        stage.drawColorRect(1159, y + 21, 12, 12, 0xff81dbff);
                    run(item.contact, 330, y + 17, 196, 27);
                    if (id == bonusMail)
                        label("六结局纪念邮件", 544, y + 14, 23, 423, cyan);
                    else
                        run(item.subject, 544, y + 17, 423, 27);
                    label(date(item), 976, y + 17, 20, 191, cyan, true);
                } else if (tab == Tips) {
                    run(arc.tips[id].category, 330, y + 17, 235, 27);
                    run(arc.tips[id].title, 593, y + 17, 550, 27);
                } else if (tab == Ringtone || tab == Wallpaper) {
                    auto &titles = tab == Ringtone ? arc.soundNames : arc.wallpaperNames;
                    if (id < titles.size())
                        run(titles[id], 372, y + 17, 516, 27);
                    else
                        label("壁纸 " + to_string(id + 1), 372, y + 13, 24, 540);
                    if (id == (tab == Wallpaper ? collection.wallpaper : collection.tone))
                        label("使用中", 945, y + 14, 23, 195, cyan);
                } else if (tab == Forum && !arc.threads[id].empty()) {
                    run(arc.threads[id].front(), 330, y + 17, 818, 27);
                } else if (tab == Records && id >= 48 && id < 54) {
                    static const char *ends[] = {"铃羽",   "菲莉丝", "琉华",
                                                 "真由理", "红莉栖", "真结局"};
                    bool known = collection.awards >> id & 1;
                    label(known ? ends[id - 48] : "未达成", 358, y + 13, 24, 280,
                          known ? cyan : white);
                    if (stage.ready && known)
                        stage.picture(arc, "ending/" + to_string(id - 48), 838, y + 1, 264, 56);
                }
            }
        }
        return true;
    }
    void extraDisplay() {
        if (hasPrompt()) {
            drawQuestion();
            return;
        }
        if (hidden || atTitle || panel != Panel::None || tab != Closed || fileIndex >= 0)
            return;
        if (pc.system || pc.phone != Pc::Off || pc.help >= 0)
            return;
        if (pc.quickTick > 0) {
            int frame = (int((1.5f - pc.quickTick) * 9.f) % 4 + 4) % 4;
            u32 alpha = u32(clamp(pc.quickTick * 4.f, 0.f, 1.f) * 255);
            pcChip("data01", 74, 146 + 87 * frame, 180, 81, 70, 146, (alpha << 24) | 0xffffff);
        }
        if (player.menu == Player::Menu::None)
            return;
        stage.drawColorRect(76, 61, 1128, 493, 0xfa101e2c);
        stage.drawColorRect(76, 61, 1128, 4, cyan);
        if (player.menu == Player::Menu::Forum) {
            label("@channel", 152, 105, 30, 451, cyan);
            label(to_string(sheet + 1) + " / " + to_string(pages.size()), 985, 112, 22, 155);
            drawPosts(152, 169, 824, 338);
            return;
        }
        if (readingMail) {
            label("MAIL  /  收件箱", 174, 91, 25, 512, cyan);
            mailPage(player.phone.last, 175, 146, true);
            return;
        }
        if (player.menu == Player::Menu::Timer) {
            label("电话微波炉（暂定）", 148, 126, 34, 498, cyan);
            label("输入加热指令", 148, 216, 26, 465);
            label(digits.empty() ? "_ _ _ _" : digits, 148, 274, 55, 456);
            label("输入 120# 进行解冻", 148, 409, 25, 460, cyan);
            return;
        }
        if (player.menu == Player::Menu::Phone) {
            if (stage.ready && arc.find("phone.dds")) {
                stage.picture(arc, "phone", 122, 104, 238, 385);
                stage.picture(arc, "wall/" + to_string(collection.wallpaper), 155, 175, 178, 225);
            }
            auto type = player.flag;
            string caption = type == 47   ? "来电"
                             : type == 54 ? "拨打电话"
                             : type == 55 ? "D-Mail"
                                          : "新邮件";
            label(caption, 408, 117, 36, 665, cyan);
            if (type == 46 && player.phone.last < arc.mail.size()) {
                auto &item = arc.mail[player.phone.last];
                run(item.contact, 406, 200, 485, 38, 31);
                run(item.subject, 406, 264, 677, 38, 30);
                label(date(item), 408, 340, 24, 400);
            } else if (type == 55) {
                label("发送到过去", 408, 219, 32, 560);
            } else {
                if (type == 47) {
                    if (player.phone.caller < arc.contacts.size()) {
                        auto &[name, number] = arc.contacts[player.phone.caller];
                        run(name, 408, 232, 575, 48, 35);
                        run(number, 408, 312, 575, 38, 25);
                    } else
                        label("未知号码", 408, 240, 32, 620);
                }
            }
            if (type == 54 || type == 55) {
                for (size_t i = 0; i + 1 < player.choices.size(); ++i) {
                    auto &c = player.choices[i];
                    if (size_t(c.result) >= arc.contacts.size())
                        continue;
                    auto &[name, number] = arc.contacts[c.result];
                    float y = (type == 55 ? 301 : 195) + i * 52.f;
                    label(to_string(i + 1), 410, y, 25, 56, cyan);
                    run(name, 461, y, 300, 37, 28);
                    run(number, 780, y, 365, 34, 22);
                }
            }
            return;
        }
        if (composing >= 0) {
            label("MAIL  /  确认回复", 174, 91, 25, 512, cyan);
            mailPage(player.replies[composing], 175, 146, true);
            return;
        }
        bool body = player.menu == Player::Menu::Reply;
        label(body ? "MAIL  /  收件箱" : "MAIL  /  新邮件", 174, 91, 25, 512, cyan);
        mailPage(player.target, 175, 146, body);
        if (!body)
            return;
        const auto &item = arc.mail[player.target];
        for (size_t i = 0; i < player.replies.size(); ++i) {
            auto &c = player.choices[i];
            stage.drawColorRect(c.x, c.y, c.w, c.h, 0xff26445a);
            run(item.keywords[i], c.x + 11, c.y + 14, c.w - 22, 32, 27);
        }
        if (!player.replies.empty())
            label("选择关键词回复", 175, 502, 22, 484, cyan);
    }
};
} // namespace
} // namespace ocha::mages
