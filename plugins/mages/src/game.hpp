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
    static constexpr u32 white = 0xffffffffu;
    Game() : Reader("mages-sg-v3") {}
    ~Game() { releaseEffects(); cinema.stop(stage); }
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
    size_t effectIndex=0;
    void playEffects(bool starting=false) {
        // Collapsing several elapsed cues on the same bus is important
        // when the player skips a transition or seeks to a bookmark.
        array<const Player::EffectCue*,4> due{};
        float tick=storyTime()-player.transition.cover;
        while (effectIndex<player.effectCues.size()) {
            auto &cue=player.effectCues[effectIndex];
            if (entering() && ((cue.tick && cue.tick>tick) ||
                (cue.sample==158 && dialTransition() && pc.cueTime<dialStart()))) break;
            due[cue.bus]=&cue;
            ++effectIndex;
        }
        for (int i=0;i<4;++i) {
            if (player.ended) {
                if (starting) sound.play(arc,2+i,{});
                running[i].clear();
            } else if (auto *cue=due[i]) {
                auto clip=cue->sample==Player::empty ? string{} : "se/"+to_string(cue->sample);
                sound.play(arc,2+i,clip,cue->repeat);
                running[i]=cue->repeat?clip:string{};
            } else if (starting && !player.changed[i] && player.loops[i]!=running[i]) {
                running[i]=player.loops[i];
                sound.play(arc,2+i,running[i],!running[i].empty());
            }
        }
    }
    Collection collection;
    Progress progress;
    Pc pc;
#include "pc_effects.inl"
#include "pc_controls.inl"
#include "pc_config.inl"
#include "pc_render.inl"
#include "pc_library.inl"
#include "pc_save.inl"
    RecordsData records{}, persistedRecords{};
    static constexpr u32 bonusMail = 645, albumMail = 512;
#include "pc_gallery.inl"
#include "pc_media.inl"
#include "pc_log.inl"
#include "pc_handset.inl"
#include "pc_phone_ui.inl"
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
        if (fileIndex>=0 && pc.ringtoneBus>=2) stopRingtone();
        fileIndex = -1;
    }
#include "pc_forum.inl"
    bool seen = false, readingMail = false;
    int returnSheet = 0;
    u32 watching = Player::empty;
    bool missingDecoder = false;
    int pageSize() const { return tab == Album ? 12 : tab == Music || tab == Movies ? mediaRows() : 7; }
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
        if (collection.tone > Settings::silentTone)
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
        releaseEffects();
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
        postMove.key=0;
        cinema.suspend(true);
        return Reader::onPause(h, e);
    }
    int onResume(ocha_session h, ocha_event e) {
        cinema.suspend(false);
        if (!showing()) return Reader::onResume(h, e);
        inBackground = false;
        return 0;
    }
    int onSurface(ocha_session h, ocha_event e) {
        if (stage.window != e->window || !e->window) {
            releaseEffects();
            cinema.release(stage);
        }
        return Reader::onSurface(h, e);
    }
    u32 autoDelay() const {
        // The PC menu has eleven waiting times, including immediate advance.
        return 5000 - min(10u, u32(pc.settings.autoRate)) * 490;
    }
    int onTimer(ocha_session h, ocha_event e) {
        if (tab != Closed || showing() || fileIndex >= 0 || pc.system || pc.help >= 0 || mobilePanel() || forumPanel())
            return 0;
        if (automatic == 1 && (isTyping() || entering())) {
            tell(OCHA_NOTICE_TIMER, "150");
            return 0;
        }
#ifdef __ANDROID__
        // Do not cut long voiced lines short in auto mode.
        if (pc.settings.sync && automatic == 1 && !player.scene.voice.empty() && elapsed < 120000) {
            lock_guard<mutex> guard(sound.lock);
            if (sound.device.active() && sound.tracks[1]) {
                tell(OCHA_NOTICE_TIMER, "180");
                return 0;
            }
        }
#endif
        if (automatic == 2 && !pc.settings.phoneStop && panel == Panel::None &&
            player.choices.empty())
            pc.resumeSkip = true;
        if (automatic && isReading() && retryPhoneCall()) return 0;
        int mode=automatic;
        bool held=pc.force;
        bool atSignal=mode && isReading() && player.signalRequest()==player.pc;
        int result=Reader::onTimer(h, e);
        if (atSignal && player.menu==Player::Menu::Phone && !player.choices.empty()) {
            // A timer advancing an offered line takes the same continuation
            // as Enter. Do not surface an intermediate bookmark as a delivery.
            automatic=mode;
            pc.force=held;
            next(int(player.choices.size())-1);
        }
        // A mail delivery can fall between two lines while Ctrl remains
        // down. Leave the letter unread and keep its reply window open.
        if (mode && (held || !pc.settings.phoneStop))
            deferIncoming(mode,held);
        if (mode) advanceToCall(held);
        return result;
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
        if (panel == Panel::History) {
            pressed = 0;
            if (Pc::region(0, {}, layout::backlog[2]).hit(e->x, e->y)) {
                float t = clamp((1.5f * e->y - 115) / 837, 0.f, 1.f);
                historyOffset = int(roundf((1 - t) * max(0, logCount() - 1)));
                return 0;
            }
            for (auto &b : buttons())
                if (b.hit(e->x, e->y)) {
                    action(b.command);
                    return 0;
                }
            if (e->x < 100 || e->x > 1188)
                action(OCHA_ACT_BACK);
            return 0;
        }
        if ((tab == Music || tab == Movies) && mediaScroll(e->x, e->y)) {
            pressed = 0;
            return 0;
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
        if (pc.system || pc.help >= 0 || mobilePanel() || forumPanel()) {
            pressed = 0;
            for (auto &b : buttons())
                if (b.hit(e->x, e->y)) {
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
        if ((tab != Closed && !atTitle) || fileIndex>=0) {
            pressed = 0;
            for (const auto &b : buttons())
                if (b.hit(e->x, e->y)) {
                    action(b.command);
                    return 0;
                }
            if (videoLine > 0)
                action(MoreText);
            else if(fileIndex>=0)
                action(BackToMail);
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
    void unlockMail(u32 id) {
        if (id >= arc.mail.size())
            return;
        u32 slot = arc.mail[id].attachment;
        if (slot >= arc.attachments.size())
            return;
        const auto &files = arc.attachments[slot];
        for (u32 wall : files.wallpaper)
            if (wall < min(arc.wallpaperNames.size(), collection.pictures.size()))
                collection.pictures[wall] = 1;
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
        bool first=fileIndex<0;
        if (first) {
            returnSheet = sheet;
            savedMailFocus=focus;
        }
        fileMenu=false;
        pc.toastTime=0;
        fileIndex = index;
        pc.previewSeconds=pc.videoReturn=pc.photoReturn=0;
        pc.photo=item->images.empty()?-1:int(item->images[index]);
        if (!first && pc.photo>=0) pc.previewSeconds=32.f/60;
        pc.phonePopup=Pc::NoPopup;
        if (item->video())
            showVideoLine(item->kind == 0 ? 0 : firstVideoLine);
        records.file(*item, size_t(index));
        syncRecords();
        focus = sheet = 0;
        pages.clear();
        if (!item->articles.empty())
            forumPages(item->articles[index]);
        if (!item->tones.empty() && item->tones[index] < arc.tones.size())
            ringPhone(false,true,int(item->tones[index]));
    }
    void backToMail() {
        pc.videoReturn=videoLine>=0 ? 12.f : 0.f;
        pc.photoReturn=fileIndex>=0 && pc.photo>=0 ? 32.f : 0.f;
        closeFile();
        focus = savedMailFocus;
        pc.toastTime=0;
        bool story = tab == Closed;
        u32 id = story ? (readingMail ? player.phone.last : player.target) : u32(detail);
        if (id < arc.mail.size())
            pages = paginate(arc.mail[id].body, story ? 36 : 33, story ? 8 : 10);
        sheet = clamp(returnSheet, 0, max(0, int(pages.size()) - 1));
    }
#include "pc_attachment.inl"
    void onPage() {
        postMove={};
        resetScroll();
        sheet = 0;
        closeFile();
        pageDesktop();
        phonePage();
        readingMail = false;
        composing = -1;
        digits.clear();
        pages.clear();
        lastVoice = player.scene.voice;
        effectIndex=0;
        playEffects(true);
        if (player.menu == Player::Menu::Forum) {
            forumPages(player.target);
            if (!player.restoredPage && stage.ready && !pc.force)
                postMove.opening=float(player.transition.openBoard+
                    (boardId>=23 && player.transition.openBoard?16:0));
            postTips();
        }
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
        // Keep the authored sequence when one line contains more than
        // one TIP (e.g. SG01_01 line 49 unlocks 101 immediately before 20).
        if (pc.settings.tips)
            for (u32 id:player.pageTips)
                if (id<collection.tips.size() && !collection.tips[id]) {
                    if (entering() && windowSwap()) delayedTips.push_back(id);
                    else pc.enqueueNotice(id);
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
               (reading() && player.filmActive());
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
        tickMusic(dt, playing);
        if (storyBoard() && !inBackground) {
            tickForum(dt);
            // The animated waiting gear and opening dissolve run
            // on the desktop browser as well as the phone. A returning
            // reader may have no TIPS or other source of frame requests.
            playing=true;
        }
        if (scrolling && inForum() && !inBackground) {
            tickPost(dt);
            playing |= scrolling;
        }
        if (videoLine >= 0) {
            layerTime = dt;
            playing |=
                !inBackground && videoLine < clearSignal && !missingDecoder && !arc.film(6).empty();
            return false;
        }
        bool layer = pc.intro == Pc::Ready && !showing() && !missingDecoder &&
                     (atTitle ? !arc.film(37).empty() : player.videoLayer != Player::empty);
        if (playingLayer && !layer)
            cinema.stop(stage);
        playingLayer = layer;
        layerTime = dt;
        if (layer && !inBackground && tab == Closed && panel == Panel::None &&
            (atTitle || !cinema.finished || player.videoLayer != 28))
            playing = true;
        if (showing()) {
            u32 id = watching == Player::empty ? player.film : watching;
            sound.pause(true);
            if (missingDecoder || !cinema.show(stage, arc.film(id), dt, false, false,
                                              0, [](void *ctx) { static_cast<Game *>(ctx)->beforeSwap(); },
                                              this)) {
                if (cinema.route.empty())
                    message("无法打开视频，请检查插件中的解码库");
                endMovie();
                ocha_request_frames(host, 1);
                return true;
            }
            ocha_ui(host, {ocha_button(ToggleFilm, cinema.paused ? "继续播放" : "暂停"),
                           ocha_button(SkipFilm, "跳过视频"), stage.fillModeControl()});
            ocha_request_frames(host, !inBackground && !cinema.paused);
            return true;
        }
        if (reading() && tab == Closed && !player.scene.voice.empty())
            playing |= player.animateMouth(u32(min(elapsed, 100000.0) * .006),
                                            !fastStep() && !entering() && !(pc.settings.skipVoice && automatic==2));
        return false;
    }
    void list(Tab item) {
        resetScroll();
        pc.resumeSkip = false;
        if (tab == Music && item != Music) {
            stopMusic();
            sound.play(arc, 0, atTitle ? theme : player.scene.music);
        }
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
            albumRows();
        } else if (item == Music || item == Movies) {
            mediaFirst();
        } else if (item == Wallpaper) {
            for (u32 i = 0; i < min(collection.pictures.size(), arc.wallpaperNames.size()); ++i)
                if (collection.pictures[i])
                    rows.push_back(i);
        } else if (item == Ringtone) {
            rows.push_back(Settings::silentTone);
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
        if (tab==Inbox && player.menu==Player::Menu::Letter && player.target==id) {
            list(Closed);
            next(0);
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
            if (id < arc.tones.size())
                sound.play(arc, 2, "se/" + to_string(arc.tones[id]));
            saveCollection();
            return;
        }
        detail = int(id);
        if (tab == Album) {
            showCG(int(id));
            return;
        }
        if (tab == Wallpaper)
            return;
        if (tab == Inbox || tab == Sent) {
            pages = paginate(arc.mail[id].body, 33);
            if (tab == Inbox) {
                records.mail(id);
                syncRecords();
            }
            if (tab == Inbox && player.signal() == 46 &&
                ((id == player.phone.last && player.handset.incoming) ||
                 (player.phone.has(id, 3) && !player.phone.has(id, 2))))
                pc.receivedTrigger = true;
            if (tab == Inbox && id != bonusMail && player.readInbox(id)) {
                saves.latest = player.mark;
                persist();
            }
            unlockMail(id);
            saveProgress();
            collection.read[id] = 1;
            saveCollection();
            if (tab == Inbox && player.browseMail(id)) {
                tab = Closed;
                detail = -1;
                pc.mobileRaised = true;
                pc.mailOffset = 0;
                focus = int(player.replies.size());
                pages = paginate(arc.mail[id].body, 36, 8);
                records.visit(player);
                syncRecords();
            }
        } else if (tab == Tips)
            pages = paginate(arc.tips[id].body, 33);
        else if (tab == Forum) {
            auto it = find(rows.begin(), rows.end(), id);
            if (it != rows.end()) focus = int(it - rows.begin());
            forumPages(id);
        }
    }
    void extraButtons(vector<Button> &buttons) const {
        if (desktopButtons(buttons))
            return;
        if (panel == Panel::History) {
            logButtons(buttons);
            return;
        }
        if (panel != Panel::None || hidden || showing())
            return;
        if (fileIndex >= 0) {
            fileButtons(buttons);
            return;
        }
        if (tab == Closed) {
            if (player.menu == Player::Menu::Timer) {
                buttons.clear();
                static const char *keys[] = {"1", "2", "3", "4",    "5", "6",
                                             "7", "8", "9", "*", "0", "#"};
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
        if (cmd == Pc::ScreenShot) {
            pc.screenshot = true;
            ocha_request_frames(host, 1);
            return true;
        }
        if (desktopAction(cmd))
            return true;
        if (panel == Panel::History && logAction(cmd))
            return true;
        if (panel != Panel::None && cmd == OCHA_ACT_CONFIRM) {
            auto b = buttons();
            if (size_t(focus) < b.size())
                return extraAction(b[focus].command);
        }
        if (panel == Panel::History) {
            // Preserve existing custom key bindings for jumping to and
            // replaying one of the previous four lines.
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
            auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
            open(StoryMark::start(1+u32(nonce)%32767),true);
            return true;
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
        if (fileIndex>=0) return fileAction(cmd);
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
        if (cmd == Replay) {
            applyVoice(player.voice);
            sound.play(arc, 1, lastVoice);
            elapsed = 0;
            return true;
        }
        if (cmd == LatestTip && pc.tipSeconds > 0 && pc.noticeTip < arc.tips.size()) {
            list(Tips);
            pc.tipGroup = clamp(int(arc.tips[pc.noticeTip].group), 0, 9);
            openTip(pc.noticeTip);
            pc.nextNotice();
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
            if (player.menu == Player::Menu::Timer) {
                if (cmd == OCHA_ACT_CONFIRM)
                    cmd = Pad + focus;
                if (cmd == OCHA_ACT_BACK || cmd == Pc::PhoneReturn) {
                    if (!digits.empty()) digits.pop_back();
                    return true;
                }
                if (cmd >= Pad && cmd < Pad + 12) {
                    focus=cmd-Pad;
                    digits += "123456789*0#"[focus];
                    if (digits.size() == 4) {
                        int code = Player::timerAnswer(digits);
                        player.timerInput=digits;
                        if (code && records.errors < 10) {
                            ++records.errors;
                            syncRecords();
                        }
                        next(code);
                    }
                    return true;
                }
                if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
                    if (cmd==OCHA_ACT_LEFT || cmd==OCHA_ACT_RIGHT)
                        focus = focus/3*3 + (focus%3+(cmd==OCHA_ACT_LEFT?2:1))%3;
                    else
                        focus = (focus + (cmd==OCHA_ACT_UP?9:3))%12;
                    return true;
                }
            }
            if (player.menu == Player::Menu::Reply) {
                if (composing >= 0) {
                    if (cmd == Edit || cmd == OCHA_ACT_BACK) {
                        focus=exchange(composing,-1);
                        pages = paginate(arc.mail[player.target].body, 36, 8);
                        sheet = 0;
                        scrollLetter(0,focus);
                    } else if (cmd == Send || cmd==OCHA_ACT_CONFIRM)
                        pc.phonePopup=Pc::ConfirmSend;
                    return true;
                }
                int index = cmd == OCHA_ACT_CONFIRM ? focus : cmd - Option;
                if (size_t(index) < player.replies.size()) {
                    focus=index;
                    scrollLetter(0,focus);
                    pc.phoneChoice=0;
                    pc.phonePopup=Pc::ConfirmReply;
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
        } else if (cmd == Leave) {
            if (atTitle && tab >= Tips && tab <= Records)
                closeExtra();
            else
                list(Closed);
        }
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
        if (panel == Panel::History || desktopButton(b, selected))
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
            logScreen();
            return true;
        }
        if (hidden && !atTitle && panel==Panel::None && stage.ready) {
            sceneWithMovie(true);
            scriptedPhone();
            phoneCalendar();
            if (pc.closing>0) phoneFlip(pc.closing);
            return true;
        }
        if (panel != Panel::None || hidden)
            return false;
        if (fileIndex>=0) {
            attachmentScreen();
            return true;
        }
        if (tab == Closed) {
            if (!atTitle && player.choices.empty() && arc.find("data01.dds")) {
                if (stage.ready) {
                    storyStage();
                    drawDialogue();
                }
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
            if (tab != Inbox && tab != Sent && size_t(sheet) < pages.size())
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
        if (hidden || !reading() || tab != Closed || fileIndex >= 0)
            return;
        if (pc.system || mobilePanel() || forumPanel() || pc.help >= 0)
            return;
        if (entering())
            return;
        if (pc.quickTick > 0) {
            int frame = (int((1.5f - pc.quickTick) * 9.f) % 4 + 4) % 4;
            u32 alpha = u32(clamp(pc.quickTick * 4.f, 0.f, 1.f) * 255);
            pcChip("data01", 74, 146 + 87 * frame, 182, 81, 66, 976.5f, (alpha << 24) | 0xffffff);
        }
    }
};
} // namespace
} // namespace ocha::mages
