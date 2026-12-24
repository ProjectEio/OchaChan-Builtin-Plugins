#include "game.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

using namespace ocha::mages;

static void formats(const filesystem::path &tmp) {
    // A glyph can contain a control byte or the string terminator.
    const u8 text[] = {1, 0x80, 0xff, 2, 0x81, 0, 9, 0x82, 2, 10, 0x83, 4, 11, 3, 255};
    string run;
    assert(glyphs(text, text + sizeof text, run));
    assert(run == string("\1\x80\xff\2\x81\0\x82\2", 8));
    assert(!glyphs(text, text + sizeof text - 1, run));
    const u8 truncated[] = {0x11, 1};
    assert(!glyphs(truncated, truncated + 2, run));
    run.clear();
    assert(glyphs(text, text + sizeof text, run, true));
    assert(run == string("\1\x80\xff\2\x81\0\x09\x82\2\x0a\x83\4\x0b", 13));

    // Coordinates are big-endian command arguments, including zero
    // bytes and bytes in the glyph range. They do not appear in the
    // plain text returned to the log or to the read-progress tracker.
    const u8 placed[]{17,0,114,15,0x81,0,0,17,0,38,18,2,188,
                      12,3,232,0x80,0xff,8,255};
    vector<TextDirective> layout;
    run.clear();
    assert(glyphs(placed,placed+sizeof placed,run,true,&layout));
    assert(run==string("\x81\0\0\x80\xff",5) && layout.size()==6);
    assert(layout[0].kind==TextDirective::Down && layout[0].value==114);
    assert(layout[1].kind==TextDirective::Center && layout[1].offset==0);
    assert(layout[2].offset==3 && layout[2].value==38);
    assert(layout[3].kind==TextDirective::Left && layout[3].value==700);
    assert(layout[4].kind==TextDirective::Size && layout[4].value==1000);
    assert(layout[5].kind==TextDirective::Wait && layout[5].offset==5);
    Sc3 sc;
    assert(!sc.open({'S', 'C', '3', 0}));
    Bytes scene = {'S', 'C', '3', 0, 32, 0, 0, 0,  36, 0, 0, 0, 16, 0, 0, 0, 1,   11,  1,  12,
                   0,   128, 0,   0, 0,  0, 1, 13, 0,  0, 0, 0, 36, 0, 0, 0, 128, 255, 255};
    Chapter part;
    assert(sc.open(scene) && compile(sc, part));
    assert(part.cues.size() == 1 && part.cues[0].op == Op::Say);
    scene[32] = 8;
    part = {};
    assert(sc.open(scene) && !compile(sc, part));
    scene[32] = 36;
    scene[24] = 1;
    part = {};
    assert(sc.open(scene) && !compile(sc, part));

    filesystem::create_directories(tmp);
    auto file = tmp / "test.mpk";
    Bytes mpk(321);
    memcpy(mpk.data(), "MPK\0\0\0\2\0", 8);
    mpk[8] = mpk[73] = mpk[80] = mpk[88] = 1;
    mpk[72] = 64;
    memcpy(&mpk[96], "test.scx", 8);
    auto mount = [&]() {
        ofstream(file, ios::binary).write(reinterpret_cast<const char *>(mpk.data()), mpk.size());
        Package archive;
        return archive.mount(file.string(), "script");
    };
    assert(mount());
    mpk[76] = 1;
    assert(!mount());
    mpk[76] = 0;
    mpk[72] = 65;
    assert(!mount());
    mpk[72] = 63;
    assert(!mount());
    mpk[72] = 64;
    mpk[88] = 2;
    assert(!mount());
}

static void branches() {
    Book book;
    book.initial = 1;
    auto &part = book.story[1];
    part.lines = {"common", "one", "two", "end"};
    part.cues = {{Op::Say, 0},  {Op::Phone, 4}, {Op::Say, 1},
                 {Op::Jump, 5}, {Op::Say, 2},   {Op::Say, 3}};
    book.messages = 4;
    for (int answer : {0, 1}) {
        Player p;
        assert(p.restore(book, "", Bookmark{1}) && p.text == "common");
        assert(p.step() && p.choices.size() == 2);
        assert(p.step(answer) && p.text == (answer ? "one" : "two"));
        Player loaded;
        assert(loaded.restore(book, "", p.mark) && loaded.text == p.text);
        assert(loaded.step() && loaded.text == "end");
        assert(!loaded.step() && loaded.ended);
        p.mark.answers[0] = 2;
        assert(!Player{}.restore(book, "", p.mark));
    }
}

static void inboxReplay() {
    Book book;
    book.initial = 1;
    book.messages = 3;
    auto &part = book.story[1];
    part.lines = {"a", "b", "c"};
    part.cues = {{Op::Say, 0}, {Op::MailWork, 1421, 0}, {Op::Macro, 130},
                 {Op::Say, 1}, {Op::Expire, 0},         {Op::Say, 2}};
    book.mail.resize(3);
    book.mail[0].kind = 2;
    book.mail[0].keywords = {"answer"};
    book.mail[0].links = {1};
    book.mail[1].kind = 3;
    book.mail[1].links = {2};
    book.seeds[1] = {0, 999, 999, 999, 999};
    Player p;
    assert(p.restore(book, "", Bookmark{1}));
    assert(p.step() && p.menu == Player::Menu::Letter);
    assert(p.step(1) && p.text == "b");
    assert(p.reopen(0) && p.menu == Player::Menu::Reply && p.phone.has(0, 1));
    assert(p.step(0) && p.phone.pending[0] == 2 && p.phone.has(0, 4));
    assert(!p.reopen(0) && p.text == "c");
    Player loaded;
    assert(loaded.restore(book, "", p.mark) && loaded.phone.log == p.phone.log &&
           loaded.phone.pending == p.phone.pending && loaded.text == "c");
    auto invalid = p.mark;
    invalid.count = 3;
    assert(!loaded.restore(book, "", invalid));
    Player archived;
    assert(archived.restore(book, "", Bookmark{1}));
    assert(archived.step() && archived.step(1) && archived.step());
    assert(!archived.reopen(0) && archived.readInbox(0) && !archived.readInbox(0));
    assert(loaded.restore(book, "", archived.mark) && loaded.phone.has(0, 1) &&
           !loaded.phone.has(0, 4) && loaded.text == "c");
}

static void worldlines() {
    Book book;
    book.initial = 1;
    book.messages = 2;
    book.mail.resize(646);
    book.unreadCheck = {8, 310};
    auto &rule = book.timelines[241];
    rule.clearFrom = 297;
    rule.inspectUnread = true;
    rule.actions = {{8, 8}, {1, 0}, {1, 1}};
    auto &part = book.story[1];
    part.lines = {"before", "after"};
    part.cues = {
        {Op::MailFlag, 8},      {Op::MailFlag, 310}, {Op::MailFlag, 334}, {Op::MailFlag, 334, 1},
        {Op::Illustration, 15}, {Op::Say, 0},        {Op::Macro, 241},    {Op::Say, 1}};
    Player p;
    assert(p.restore(book, "", StoryMark{1}) && p.step());
    assert(p.phone.log == vector<u32>{1} && p.phone.has(1, 1) && p.unreadLost);
    assert(p.phone.has(334, 1) && !p.phone.has(334, 0));
    Player resumed;
    assert(resumed.restore(book, "", p.mark) && resumed.phone.log == p.phone.log &&
           !resumed.legacyMail);
    auto prior = p.mark;
    prior.line &= ~StoryMark::currentMail;
    assert(resumed.restore(book, "", prior) && resumed.legacyMail);
    assert((resumed.phone.log == vector<u32>{8, 310, 334}) && !resumed.unreadLost);
    RecordsData records;
    records.visit(p);
    records.visit(p);
    records.check();
    assert(records.countCG() == 1 && records.got(27) && !records.got(25) && !records.got(19));
    assert(p.restore(book, "", StoryMark{1}) && p.readInbox(8) && p.readInbox(310) && p.step());
    assert(!p.unreadLost);
    RecordsData migrated;
    migrated.fromPrevious(u64(31) << 48);
    assert(!migrated.got(19));
    migrated.fromPrevious(u64(1) << 53);
    assert(migrated.got(19) && !migrated.got(0) && migrated.countCG() == 0);
}

static void oldSaves() {
    Book book;
    book.initial = 1;
    book.fingerprint = 571;
    book.messages = 4;
    book.threads.resize(27);
    book.movies["imv004.bk2"] = "test";
    auto &part = book.story[1];
    part.lines = {"a", "b", "c", "d"};
    part.cues = {{Op::Say, 0},       {Op::Forum, 23, 1023}, {Op::Movie, 9, 13}, {Op::Say, 1},
                 {Op::Phone, 7, 47}, {Op::Say, 2},          {Op::Jump, 8},      {Op::Say, 3}};
    Saves v2;
    v2.fingerprint = 571;
    v2.latest.page = 5;
    v2.latest.count = 1;
    v2.latest.answers[0] = 1;
    v2.quick.page = 2;
    v2.slots[2] = v2.latest;
    v2.slots[1].page = 999999;
    StorySaves v3;
    assert(upgrade(book, v2, v3));
    assert(!v3.slots[1].page && v3.slots[2].page == v3.latest.page && v3.latest.count == 2);
    Player p;
    assert(p.restore(book, "", v3.latest) && p.text == "c" && p.boards.contains(23) &&
           p.videoLayer == 9);
    assert(p.restore(book, "", v3.quick) && p.text == "b" && p.backlog.size() == 2);
    v2.fingerprint++;
    assert(!upgrade(book, v2, v3));
}

static void deepControls(Game &game) {
    auto &book = game.arc;
    auto &p = game.player;
    game.atTitle = false;
    assert(p.restore(book, "", Bookmark{1}));
    game.automatic = 2;
    game.onPage();
    assert(!game.seen && game.automatic == 0);
    game.onPage();
    assert(game.seen);
    game.show(Panel::Settings);
    game.action(Game::SkipRead);
    assert(game.progress.skipAll);
    game.action(Game::SkipRead);
    game.show(Panel::None);
    for (int i = 0; i < 5; ++i)
        game.next();
    assert(p.backlog.size() == 6);
    auto snapshot = p.mark;
    game.show(Panel::Save);
    game.action(Game::NextSlots);
    game.action(Pc::SaveCell + 3);
    assert(game.saves.slots[11].page == snapshot.page && !game.saves.slots[2].page);
    game.show(Panel::History);
    game.action(Game::LogReturn);
    assert(p.mark.page == snapshot.page - 3 && p.backlog.size() == 3);
    game.show(Panel::Load);
    game.action(Pc::SaveCell + 3);
    assert(game.pc.question == 63 && p.mark.page == snapshot.page - 3);
    game.action(OCHA_ACT_CONFIRM); // default to cancel
    assert(game.pc.question == -1 && game.panel == Panel::Load);
    game.action(Pc::SaveCell + 3);
    game.action(OCHA_ACT_LEFT);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.mark.page == snapshot.page && p.backlog.size() == 6);
    assert(p.date == 728 && Pc::calendar(p.date) == "7/28  (WED)" &&
           Pc::calendar(801) == "8/1  (SUN)");
    game.action(OCHA_ACT_SAVE);
    for (int i = 1; i < 10; ++i)
        game.action(Game::NextSlots);
    assert(game.slotPage == 5);
    game.action(Pc::SaveCell + 7);
    assert(game.markAt(47).page == snapshot.page);
    game.action(OCHA_ACT_SAVE);
    game.action(Pc::SavePage + 5);
    game.action(Pc::SaveLock + 7);
    assert(game.locked(47));
    game.action(Pc::SaveCell + 7);
    assert(game.pc.question == 78 && game.pc.overwrite == -1);
    game.action(OCHA_ACT_CONFIRM);
    game.action(Pc::LockCell);
    assert(!game.locked(47));
    // Legacy installs with data on pages 7-10 must retain access to those slots.
    game.pc.compatManual = true;
    game.action(Pc::SavePage + 9);
    game.action(Pc::SaveCell + 7);
    assert(game.markAt(79).page == snapshot.page);
    game.next();
    game.action(OCHA_ACT_SAVE);
    for (int i = 1; i < 10; ++i)
        game.action(Game::NextSlots);
    game.action(Pc::SaveCell + 7);
    assert(game.pc.overwrite == 79);
    game.action(Pc::SaveCancel);
    game.action(Close);
    assert(game.markAt(79).page == snapshot.page);
    game.action(OCHA_ACT_QSAVE);
    game.next();
    game.action(OCHA_ACT_QSAVE);
    game.action(Pc::QuickList);
    assert(game.pc.quick && game.markAt(1).page == snapshot.page + 1);
    game.action(Pc::SaveLock + 1);
    int lockedQuick = game.slotIndex(1);
    assert(game.locked(lockedQuick));
    game.action(Pc::SaveCell + 1);
    assert(game.hasPrompt());
    game.action(Pc::ConfirmYes);
    assert(game.locked(lockedQuick));
    assert(p.mark.page == snapshot.page + 1 && !game.pc.quick);
    game.action(Pc::System);
    assert(game.pc.system && game.buttons().size() == 12);
    game.action(OCHA_ACT_CONFIG);
    assert(game.panel == Panel::Settings);
    game.action(Pc::NextSetting);
    game.action(Pc::MovieVolume);
    assert(game.cinema.volume == 55);
    game.action(Pc::ResetPage);
    game.action(Pc::ConfirmYes);
    assert(game.pc.question == 55 && game.pc.settings.movie == 50);
    game.action(OCHA_ACT_CONFIRM);
    game.action(Pc::NextSetting);
    game.action(Pc::VoiceToggle);
    assert(game.pc.settings.voice[0] == 0);
    game.action(Pc::VoiceToggle);
    assert(game.pc.settings.voice[0] == 100);
    game.action(Close);
    game.action(Pc::OpenTitle);
    assert(!game.atTitle && game.pc.question == 38);
    game.action(Pc::ConfirmYes);
    assert(game.pc.splash && game.atTitle);
    game.action(OCHA_ACT_CONFIRM);
    assert(!game.pc.splash && game.buttons().size() == 5);
    game.action(Pc::Help);
    game.action(OCHA_ACT_RIGHT);
    assert(game.pc.help == 1);
    game.action(Pc::HelpBack);
    game.action(Pc::TitleExtra);
    assert(game.pc.sub == Pc::Extra);
    game.action(OCHA_ACT_BACK);
    game.action(Pc::TitleLoad);
    game.action(Pc::QuickResume);
    assert(!game.atTitle && p.mark.page == snapshot.page + 1);
    // At this point SC3 is holding the unlit phone on the right. It
    // blocks free operation until the first interactive handset window.
    auto beforePhone = p.mark;
    assert(p.handset.raised && p.handset.screen == 99 && !game.manualPhone());
    game.action(Pc::Handset);
    assert(game.pc.phone == Pc::Off);
    while (!game.manualPhone() || !p.choices.empty() || p.text.empty()) {
        assert(p.mark.page < 600);
        assert(p.step(p.choices.empty() ? -1 : 0));
    }
    game.onPage();
    game.action(Pc::Handset);
    assert(game.pc.phone == Pc::Standby);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phone == Pc::Home);
    game.action(OCHA_ACT_RIGHT);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phone == Pc::Contacts);
    game.action(OCHA_ACT_DOWN);
    assert(game.pc.address == 1);
    game.action(OCHA_ACT_BACK);
    game.action(Pc::PhoneSettings);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.tab == Game::Wallpaper && game.pc.phone == Pc::Off);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup == Pc::PickWallpaper && game.detail == -1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.detail == 1 && game.collection.wallpaper == 0);
    game.action(OCHA_ACT_BACK);
    assert(game.detail == -1 && game.pc.phonePopup == Pc::PickWallpaper);
    game.action(OCHA_ACT_BACK);
    assert(game.tab == Game::Wallpaper && game.pc.phonePopup == Pc::NoPopup && game.pc.mobileFocus == 1);
    game.action(OCHA_ACT_BACK);
    assert(game.pc.phone == Pc::SettingsPage && game.tab == Game::Closed);
    game.action(Pc::DeviceRow + 2);
    assert(game.tab == Game::Ringtone && game.pc.sms);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup == Pc::PickTone && game.pc.settings.smsTone() == 0);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.ringtoneBus >= 2 && game.pc.settings.smsTone() == 0 && game.detail==1);
    game.action(OCHA_ACT_BACK);
    assert(game.pc.ringtoneBus == -1 && game.detail==-1 && game.pc.phonePopup==Pc::NoPopup);
    game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.tab == Game::Ringtone && game.pc.ringtoneBus == -1 && game.pc.phonePopup == Pc::NoPopup);
    game.action(OCHA_ACT_BACK);
    assert(game.pc.phone == Pc::SettingsPage && game.pc.settings.smsTone() == 1 && game.collection.tone == 0);
    game.action(Pc::DeviceRow + 3);
    game.action(Pc::DeviceRow + 2);
    assert(game.pc.settings.vibration(false) == 2 && game.pc.settings.vibration(true) == 0);
    game.action(Pc::DeviceRow + 4);
    game.action(Pc::DeviceRow + 3);
    assert(game.pc.settings.vibration(true) == 3 && game.pc.settings.vibration(false) == 2 && game.pc.settings.smsTone() == 1);
    game.action(Pc::DeviceRow + 1);
    assert(game.rows.front() == Settings::silentTone && game.pc.mobileFocus==1);
    game.action(OCHA_ACT_UP);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.collection.tone == Settings::silentTone && game.pc.settings.smsTone()==1);
    game.ringPhone(false);
    assert(game.pc.ringtoneBus == -1);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.collection.tone == 0);
    game.action(Pc::Handset);
    assert(game.pc.phone == Pc::Off && game.tab == Game::Closed);
    game.open(beforePhone);
    game.action(OCHA_ACT_CONFIG);
    game.action(Pc::NextSetting);
    assert(game.touchSetting(358, 298) && game.cinema.volume == 0);
    assert(game.touchSetting(603, 298) && game.cinema.volume == 100);
    game.action(Close);
    game.pc.settings.voice[0] = 2;
    game.applyVoice(0);
    assert(game.pc.settings.character("crs") == 0 && game.pc.settings.character("mix") == 11);
    game.pc.settings.voice[0] = 100;
    vector<Book::Edge> edges;
    Image dummy;
    assert(book.bitmapText(p.text, dummy, &edges) && !edges.empty());
    assert(p.mark.page == snapshot.page + 1);
    game.list(Game::Inbox);
    game.select(442);
    game.action(Game::Explore);
    assert(game.fileIndex == 0 && !game.pages.empty());
    game.action(Game::NextFile);
    assert(game.fileIndex == 1 && !game.pages.empty());
    game.action(Game::BackToMail);
    assert(game.fileIndex == -1 && game.detail == 442 && !game.pages.empty());
    game.select(17);
    game.action(Game::Explore);
    assert(!game.canUseFile(*game.attachment()));
    game.action(Game::BackToMail);
    game.select(508);
    game.action(Game::Explore);
    game.action(Game::NextFile);
    game.action(Pc::PhoneApply);
    assert(game.fileMenu && game.collection.wallpaper!=14);
    game.action(Pc::PhoneReturn);
    assert(!game.fileMenu && game.fileIndex==1);
    game.action(Pc::PhoneApply);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.collection.wallpaper == 14);
    game.action(Game::BackToMail);
    game.select(607);
    game.action(Game::Explore);
    game.action(Game::NextFile);
    game.action(Game::UseFile);
    assert(game.collection.tone == 9 && game.collection.tones[9]);
    game.action(Game::BackToMail);
    game.list(Game::Forum);
    assert(game.rows.size() == 3 && game.rows[0] == 14 && game.rows[2] == 16);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_DOWN);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.detail==16 && game.boardId==16);
    game.action(Pc::PhoneReturn);
    assert(game.tab==Game::Forum && game.detail<0 && game.focus==2);
    for (int i = 207; i < 218; ++i)
        game.collection.gallery[i] = 1;
    game.list(Game::Album);
    assert(game.pageSize() == 12 && game.variantAt(3) == 214 && game.variantAt(4) == -1);
    game.action(Game::Item + 3);
    assert(game.detail == 214 && game.page == 0);
    game.action(Game::NextCG);
    assert(game.detail == 215 && game.page == 0 && game.focus == 3);
    game.action(OCHA_ACT_LEFT);
    assert(game.detail == 214 && game.page == 0);
    game.action(Pc::ZoomIn);
    assert(game.pc.zoom == 1);
    game.action(Pc::NormalMode);
    assert(!game.pc.cgGuide);
    game.action(OCHA_ACT_BACK);
    game.action(Pc::AlbumPage + 6);
    assert(game.page == 6 && game.detail == -1);
    game.action(Game::Item + 7);
    assert(game.detail == -1);
    game.action(Pc::PageLater);
    assert(game.page == 0);
    for (int i = 207; i < 340; ++i)
        assert(Game::albumIndex(i) >= 0);
    assert(Game::albumIndex(207) == 0 && Game::albumIndex(331) == 10 &&
           Game::albumIndex(333) == 76 && Game::albumIndex(527) == 82);
    game.list(Game::Closed);
    game.forumPages(0);
    assert(game.pages.size()==2 && game.postPages==vector<int>({0,1}));
    assert(book.threadInk[0][0].size()==2 && book.threadInk[0][0][0].index==14);
    assert(book.threadInk[0][8][0].index==12 && book.threadInk[0][12][0].index==32);
    game.forumPages(23);
    assert(game.pages.size()==47 && game.postPages==vector<int>({0,13,19,24,30,36,46}));
    game.forumPages(24);
    assert(game.postPages.size() == 9 && game.pages.size()==68);
    game.list(Game::Forum);
    game.select(24);
    auto savedPage = p.mark.page;
    game.action(OCHA_ACT_RIGHT);
    assert(game.sheet==17);
    game.action(OCHA_ACT_LEFT);
    assert(game.sheet==0);
    game.action(Game::ScrollPosts);
    for (int i = 0; i < 16; ++i)
        game.tickPost(.25f);
    assert(game.scrolling && game.sheet>0 && game.postOffset<Game::postStride);
    game.action(Game::ScrollPosts);
    auto offset = game.postOffset;
    auto row = game.sheet;
    game.tickPost(.25f);
    assert(!game.scrolling && game.postOffset == offset && game.sheet==row);
    game.action(Game::ScrollPosts);
    for (int i = 0; i < 100000 && game.scrolling; ++i)
        game.tickPost(.25f);
    assert(!game.scrolling && game.sheet + 1 == int(game.pages.size()) && p.mark.page == savedPage);
    game.list(Game::Closed);
    auto oldPlayer=p;
    auto settings=game.pc.settings;
    auto recent=game.pc.recentTips;
    game.pc.tipSeconds=0;game.pc.tipQueue.clear();
    game.pc.settings.tips=true;
    game.collection={};
    p.ask(Player::Menu::Forum,23,1023);
    game.forumPages(23);
    game.sheet=17;game.postTips();
    assert(!game.collection.tips[65] && game.pc.tipSeconds==0);
    game.sheet=18;game.postTips();
    assert(game.collection.tips[65] && game.pc.noticeTip==65 && game.pc.tipSeconds==3);
    game.sheet=19;game.postTips();
    assert(game.pc.tipQueue.empty());
    p.ask(Player::Menu::Forum,24,1024);
    game.forumPages(24);
    game.sheet=40;game.postTips();
    assert(game.pc.tipQueue==deque<u32>({121,194}) && !game.collection.tips[114]);
    game.pc.settings.tips=false;
    game.sheet=45;game.postTips();
    assert(game.collection.tips[114] && game.pc.tipQueue.size()==2);
    game.pc.tipQueue.clear();game.pc.nextNotice();
    game.pc.settings=settings;
    game.pc.recentTips=std::move(recent);
    p=std::move(oldPlayer);
    game.slotPage = 0;
    game.collection = {};
    game.progress = {};
}

static void chapterSaves(Game &game) {
    auto &p=game.player;
    auto previous=std::move(game.pc.book);
    game.pc.book=make_unique<ExtraSlots>();
    auto history=game.pc.history;
    auto latest=game.saves.quick;
    auto config=game.pc.settings;
    game.pc.reset();
    game.atTitle=false;
    game.list(Game::Closed);
    game.pc.settings.autoSave=1;
    game.pc.startPending=true;
    assert(p.restore(game.arc,"",Bookmark{1}));
    game.onPage();
    while(p.script<16) {
        assert(p.step(p.choices.empty()?-1:0));
        if(!p.currentLine || !p.choices.empty() || !p.mark.line || p.mark.page<6)
            game.onPage();
        if (p.card.active()) {
            assert(p.card.image==487 && p.card.start==0 && p.card.rise==128 && p.card.end==128);
            assert(p.transition.cover==64 && p.transition.reveal==32);
            assert(p.script==13 && p.currentLine==0);
        }
    }
    assert(game.pc.book->head==1);
    auto first=game.pc.book->quick[0];
    auto chapter=game.pc.book->quick[1];
    assert(first.chapterId==12 && chapter.chapterId==13 && (chapter.line&StoryMark::chapterOpening));
    assert(game.pc.book->recent[1].bg==487);
    assert(game.chapterCaption(first)==108 && game.chapterCaption(chapter)==110);
    assert(p.restore(game.arc,"",chapter) && p.card.image==487 && p.card.rise==0);
    game.onPage();
    assert(game.pc.book->head==1);
    auto manual=p.mark;
    assert(!(manual.line&StoryMark::chapterOpening) && p.restore(game.arc,"",manual));
    assert(!p.card.active() && !p.waitTicks() && !p.transition.total());
    game.onPage();
    assert(game.pc.book->head==1);
    // A physical quick slot and a chapter slot can have the same SC3 line.
    game.saveQuick(true);
    assert(game.pc.book->head==2 && !(game.saves.quick.line&StoryMark::chapterOpening));
    game.pc.book=std::move(previous);
    game.pc.history=history;
    game.saves.quick=latest;
    game.pc.settings=config;
    game.pc.reset();
}

static void sendDraft(Game &game) {
    assert(game.composing>=0);
    auto id=game.player.replies[game.composing];
    game.action(Game::Send);
    assert(game.pc.phonePopup==Pc::ConfirmSend);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup==Pc::Sending);
    bool active=false;
    for(int i=0;i<240;i++)
        game.tickPhone(1.f/60,active);
    assert(game.pc.phonePopup==Pc::Sending && game.pc.sendTime>=1);
    game.action(OCHA_ACT_CONFIRM);
    assert(active && game.pc.phonePopup!=Pc::Sending && game.player.phone.has(id,0));
}
static void openDraft(Game &game,int cmd=Option) {
    game.action(cmd);
    assert(game.pc.phonePopup==Pc::ConfirmReply);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.composing>=0 && game.pc.phonePopup==Pc::NoPopup);
}

static void handsetTriggers(Game &game) {
    auto &p=game.player;
    auto settings=game.pc.settings;
    game.pc.settings.autoSave=0;
    game.atTitle=false;
    game.list(Game::Closed);
    assert(p.restore(game.arc,"",StoryMark{1}));
    auto go=[&](u32 script,u32 line) {
        while (p.script!=script || p.currentLine!=line || p.text.empty()) {
            assert(p.mark.page<8000 && p.step(p.choices.empty()?-1:0));
        }
    };
    auto start=[&](const StoryMark &mark) {
        game.pc.reset();
        game.list(Game::Closed);
        assert(p.restore(game.arc,"",mark));
        game.onPage();
        game.pc.revealed=true;
    };
    auto reload=[&] {
        Player other;
        assert(other.restore(game.arc,"",p.mark));
        assert(other.script==p.script && other.currentLine==p.currentLine &&
               other.text==p.text && other.phone.log==p.phone.log &&
               other.handset.screen==p.handset.screen && other.handset.raised==p.handset.raised);
        return other;
    };
    // Incoming mail can be acted on at any of the five 2606 tests.
    // Reading from the inbox must not produce a second prompt.
    go(22,164);
    auto first=p.mark;
    for (u32 delay: {0u,1u,4u}) {
        start(first);
        for(u32 i=0;i<delay;i++) {
            assert(p.signal()==46 && p.currentLine==164+i);
            game.pc.revealed=true;
            game.action(OCHA_ACT_CONFIRM);
        }
        assert(p.signal()==46 && p.currentLine==164+delay && p.handset.incoming);
        game.action(Pc::Handset);
        assert(game.pc.phone==Pc::NewMail);
        game.action(OCHA_ACT_CONFIRM);
        assert(game.rows.front()==17);
        game.action(OCHA_ACT_CONFIRM);
        assert(game.detail==17 && game.pc.receivedTrigger);
        game.action(OCHA_ACT_DOWN);
        assert(game.pc.mailOffset==1);
        game.action(Pc::PhoneBottom);
        assert(game.pc.mailOffset==13);
        game.action(delay?int(Pc::Handset):int(OCHA_ACT_CONFIRM));
        assert(p.menu==Player::Menu::None && p.currentLine==169 && p.phone.has(17,1));
        assert(p.handset.raised && !p.handset.incoming && p.handset.screen==5);
        assert(p.handset.row==29 && p.transition.mailStride==20);
        assert(reload().handset.row==29 && p.phone.has(17,1));
    }
    go(22,174);
    game.onPage();
    game.pc.settings.phoneStop=1;
    game.automatic=2;
    game.pc.resumeSkip=false;
    game.onTimer(nullptr,nullptr);
    assert(p.currentLine==175 && p.menu==Player::Menu::None && !game.automatic);
    assert(p.signal()==46 && !p.handset.incoming);
    auto reply=p.mark;
    start(reply);
    game.pc.settings.phoneStop=0;
    game.automatic=2;
    game.onTimer(nullptr,nullptr);
    assert(p.currentLine==176 && p.menu==Player::Menu::None && !game.mobilePanel());
    game.automatic=0;
    start(reply);
    // Old saves can stop on the internal choice after the line.
    assert(p.step() && p.menu==Player::Menu::Phone);
    game.onPage();
    game.action(Pc::Handset);
    assert(p.currentLine==184 && p.handset.draft==18 && !game.pc.ringing);
    for (int delay : {0, 3, 8}) {
        start(reply);
        game.onPage();
        for(int i=0;i<delay;++i) {
            game.pc.revealed=true;
            game.action(OCHA_ACT_CONFIRM);
        }
        const u32 before=p.currentLine;
        assert(before==175u+delay && p.signal()==46);
        game.action(Pc::Handset);
        assert(game.pc.phone==Pc::Standby && p.currentLine==before);
        game.action(Pc::Handset);
        assert(!game.mobilePanel() && p.currentLine==before);
        game.action(Pc::Handset);
        for (int i=0;i<4;++i) game.action(OCHA_ACT_CONFIRM);
        assert(game.tab==Game::Inbox && game.detail==17 && game.storyReply() && !game.pc.receivedTrigger);
        game.action(OCHA_ACT_CONFIRM);
        assert(game.pc.phonePopup==Pc::ConfirmReply);
        game.action(OCHA_ACT_DOWN);
        assert(game.pc.phoneChoice==1);
        game.action(OCHA_ACT_BACK);
        assert(game.pc.phonePopup==Pc::NoPopup && p.currentLine==before && game.detail==17);
        game.action(Pc::SelectMail);
        assert(game.pc.phonePopup==Pc::ConfirmReply && game.pc.phoneChoice==0);
        game.action(delay ? int(Pc::SelectMail) : int(OCHA_ACT_CONFIRM));
        assert(p.currentLine==184 && p.handset.draft==18);
        reload();
    }
    go(33,102);
    assert(p.signal()==46 && p.phone.last==61);
    assert(p.step() && p.menu==Player::Menu::Phone && p.step(0));
    assert(p.transition.mailStride==30 && p.handset.row+9==layoutMail(game.arc.mail[61]).size());
    // Decide during a later line of the same call. A late answer
    // follows the very same SC3 target as an immediate answer.
    go(34,14);
    auto call=p.mark;
    start(call);
    assert(p.signal()==47 && game.pc.ringing);
    game.action(Pc::Handset);
    auto answered=p.script;
    assert(answered==35 && !game.pc.ringing);
    reload();
    start(call);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.script==34 && p.currentLine==15 && p.signal()==47 && game.pc.ringing);
    game.action(Pc::Handset);
    assert(p.script==answered && !game.pc.ringing);
    reload();
    // Work[6807] identifies a selection, not necessarily the most recent
    // delivery. The remaining scripted reads depend on this selection.
    go(43,44);
    assert(p.shownLetter()==70 && p.phone.has(70,2) && p.phone.has(70,3));
    go(46,278);
    assert(p.phone.last==83 && p.shownLetter()==84 && p.handset.screen==5);
    assert(any_of(p.holds.begin(),p.holds.end(),[](auto &h){return h.gate==33 && h.letter==83;}));
    go(46,284);
    assert(p.shownLetter()==83);
    auto readGroup=[&](u32 script,u32 line,vector<u32> ids) {
        go(script,line);
        auto prompt=p.mark;
        for (u32 firstId:ids) {
            start(prompt);
            assert(p.phone.has(firstId,3) && !p.phone.has(firstId,2));
            game.action(Pc::Handset);
            for (int k=0;k<3 && game.tab!=Game::Inbox;++k) game.action(OCHA_ACT_CONFIRM);
            assert(game.tab==Game::Inbox);
            auto it=find(game.rows.begin(),game.rows.end(),firstId);
            assert(it!=game.rows.end());
            game.setPhoneChoice(int(it-game.rows.begin()));
            game.action(OCHA_ACT_CONFIRM);
            assert(game.pc.receivedTrigger && game.detail==int(firstId) && p.shownLetter()==firstId);
            auto chosen=reload();
            assert(chosen.shownLetter()==firstId && chosen.step() && chosen.step(0));
            game.action(OCHA_ACT_CONFIRM);
            assert(p.menu==Player::Menu::None && !game.mobilePanel());
            vector<u32> order;
            for (auto &h:p.holds) if (h.gate==33) order.push_back(h.letter);
            if (script==46) assert(order==vector<u32>{51-firstId});
            if (script==51) assert(order.empty() && p.shownLetter()==firstId && p.handset.raised);
            if (script==55) {
                vector<u32> expected{firstId};
                for (u32 id:ids) if (id!=firstId) expected.push_back(id);
                assert(p.mailVisits==7 && order==expected);
            }
            auto other=reload();
            // A completed read resumes on the following dialogue. Restoring at
            // the choice itself must produce the exact same pauses.
            assert(other.shownLetter()==p.shownLetter() && other.mailVisits==p.mailVisits &&
                   other.phone.state==p.phone.state && other.holds.empty());
            assert(chosen.holds.size()==p.holds.size());
            for (size_t i=0;i<p.holds.size();++i)
                assert(chosen.holds[i].letter==p.holds[i].letter && chosen.holds[i].gate==p.holds[i].gate);
        }
    };
    readGroup(46,296,{25,26});
    readGroup(51,6,{116,117,118,119,120});
    readGroup(55,55,{138,137,136});
    game.pc.settings=settings;
    game.pc.reset();
}

static void seededMail(Game &game) {
    const auto &arc=game.arc;
    set<unsigned> deliveries;
    for (u32 seed: {1u,2u,3u,7u,97u,209u,302u,32767u}) {
        Player p;
        auto start=StoryMark::start(seed);
        assert((start.line>>14)==seed && !(start.line&StoryMark::lineMask));
        assert(p.restore(arc,"",start));
        auto reach=[&](unsigned id) {
            while(p.menu!=Player::Menu::Letter) {
                assert(p.mark.page<1700 && p.step(p.choices.empty()?-1:0));
            }
            assert(p.target==id && (p.mark.line&StoryMark::seedMask)==start.line);
        };
        reach(388);
        auto first=p.mark;
        assert(p.step(1));
        assert(p.script==16 && p.currentLine<=14 && p.available==388);
        deliveries.insert(p.currentLine);
        if(seed==302)assert(p.currentLine==14);
        auto reply=[&] {
            assert(p.readInbox(388) && p.browseMail(388) && p.sendMail(0));
            p.leaveMail();
            reach(391);
        };
        reply();
        auto second=p.mark;
        assert(p.step(1) && p.script==19 && p.currentLine>=15 && p.currentLine<=24);
        if(seed==302)assert(p.currentLine==19);
        auto at=p.currentLine;
        assert(p.restore(arc,"",second) && p.step(1) && p.currentLine==at);
        assert(p.restore(arc,"",first) && p.step(1));
        reply();
        assert(p.mark.page==second.page && p.step(1) && p.currentLine==at);
    }
    assert(deliveries.size()>=3);
}

static void messageTiming(Game &game) {
    auto &p=game.player;
    auto cfg=game.pc.settings;
    game.pc.settings.autoSave=0;
    assert(p.restore(game.arc,"",Bookmark{1}));
    while(p.script!=16 || p.currentLine!=13) {
        assert(p.mark.page<1100);
        assert(p.step(p.choices.empty()?-1:0));
    }
    const auto justBefore=p.mark;
    auto reset=[&] {
        game.pc.reset();
        game.atTitle=false;
        game.list(Game::Closed);
        assert(p.restore(game.arc,"",justBefore));
        game.onPage();
        game.pc.revealed=true;
        game.pc.settings.phoneStop=1;
    };
    reset();
    game.automatic=2;
    game.onTimer(nullptr,nullptr);
    assert(p.menu==Player::Menu::Letter && p.target==388 && !game.automatic);
    auto delivery=p.mark;
    OchaEvent hold{};
    hold.action=Pc::HoldSkip;
    hold.phase=OCHA_PHASE_DOWN;
    game.onInput(nullptr,&hold);
    assert(p.menu==Player::Menu::None && p.currentLine==14 && p.available==388);
    assert(game.automatic==2 && game.pc.force && game.phoneUnseen() && game.pc.smsAlert>0);
    auto deferred=p.mark;
    hold.phase=OCHA_PHASE_UP;
    game.onInput(nullptr,&hold);
    assert(!game.automatic && !game.pc.force);
    reset();
    hold.phase=OCHA_PHASE_DOWN;
    game.onInput(nullptr,&hold);
    game.onTimer(nullptr,nullptr);
    assert(p.mark.page==deferred.page && p.mark.count==deferred.count && p.available==388);
    assert(game.automatic==2 && game.pc.force);
    hold.phase=OCHA_PHASE_UP;
    game.onInput(nullptr,&hold);
    for (int mode:{1,2}) {
        reset();
        game.pc.settings.phoneStop=0;
        game.automatic=mode;
        game.onTimer(nullptr,nullptr);
        assert(p.mark.page==deferred.page && p.available==388 && !game.pc.force);
        assert(!p.phone.has(388,1));
    }
    Player check;
    assert(check.restore(game.arc,"",delivery) && check.menu==Player::Menu::Letter);
    assert(check.step(0) && check.replies.size()==2 && check.step(0));
    const auto pending=check.phone.pending;
    assert(check.phone.has(388,4) && find(pending.begin(),pending.end(),391)!=pending.end());
    auto immediate=check.mark;
    assert(check.restore(game.arc,"",immediate) && check.phone.pending==pending);
    assert(check.restore(game.arc,"",deferred));
    while(check.available==388) {
        assert(check.script==16 && check.step());
    }
    assert(check.currentLine==28 && !check.reopen(388) && check.readInbox(388));
    auto expired=check.mark;
    assert(check.restore(game.arc,"",expired) && check.phone.has(388,1) && !check.phone.has(388,4));
    assert(!check.reopen(388) && check.phone.pending!=pending);
    for (auto mode:{0,1,2}) {
        reset();
        if (mode) {
            game.automatic=mode;
            game.onTimer(nullptr,nullptr);
        } else {
            game.action(OCHA_ACT_CONFIRM);
        }
        assert(p.menu==Player::Menu::Letter && game.pc.pendingMail);
        bool more=false;
        game.tickPhone(.016f,more);
        assert(more && p.menu==Player::Menu::None && p.available==388 && !game.automatic);
        assert(p.script==16 && p.currentLine==14 && !p.text.empty());
        assert(game.phoneUnseen() && !game.mobilePanel());
        game.action(Pc::Handset);
        assert(game.pc.phone==Pc::NewMail);
        game.action(OCHA_ACT_CONFIRM);
        game.action(OCHA_ACT_CONFIRM);
        assert(p.menu==Player::Menu::Reply && p.browsing && p.currentLine==14);
        game.action(Pc::Handset);
        assert(!game.mobilePanel() && p.currentLine==14);
    }
    reset();
    assert(p.restore(game.arc,"",deferred));
    while(p.currentLine<24) assert(p.step());
    assert(p.available==388);
    game.onPage();
    game.action(Pc::Handset);
    assert(game.pc.phone==Pc::NewMail);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.tab==Game::Inbox && game.rows.front()==388);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.menu==Player::Menu::Reply && p.target==388 && p.replies.size()==2);
    assert(p.browsing && p.currentLine==24 && !p.text.empty());
    auto reading=p.mark;
    auto backlog=p.backlog.size();
    assert(check.restore(game.arc,"",reading) && check.currentLine==24);
    assert(check.menu==Player::Menu::None && check.available==388 && check.phone.has(388,1));
    // Cancelling and reopening must leave the same reply available.
    // Browsing other mail must not insert extra pages or duplicate reads.
    for (int i=0;i<4;++i) {
        game.action(OCHA_ACT_BACK);
        assert(game.tab==Game::Inbox && game.detail<0 && !p.browsing);
        assert(p.menu==Player::Menu::None && p.mark.page==reading.page);
        game.action(OCHA_ACT_CONFIRM);
        assert(p.browsing && p.mark.count==reading.count && p.available==388);
    }
    game.action(Pc::Handset);
    assert(!game.mobilePanel() && p.menu==Player::Menu::None);
    game.action(Pc::Handset);
    if (game.pc.phone==Pc::Standby) game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phone==Pc::Home);
    game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.tab==Game::Inbox && game.rows[0]==388);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.menu==Player::Menu::Reply && p.browsing);
    assert(game.focus==2);
    game.action(OCHA_ACT_DOWN);
    assert(!game.focus);
    game.action(OCHA_ACT_DOWN);
    assert(game.focus==1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup==Pc::ConfirmReply && game.composing<0);
    game.action(OCHA_ACT_BACK);
    assert(game.pc.phonePopup==Pc::NoPopup && game.focus==1);
    openDraft(game,OCHA_ACT_CONFIRM);
    assert(game.composing==1);
    game.action(OCHA_ACT_BACK);
    assert(game.composing<0 && game.focus==1);
    game.action(OCHA_ACT_UP);
    openDraft(game,OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup==Pc::ConfirmSend && !p.phone.has(389,0));
    game.action(Pc::PhoneReturn);
    assert(game.composing==0 && game.pc.phonePopup==Pc::NoPopup);
    sendDraft(game);
    assert(p.phone.pending==pending && p.phone.has(388,4));
    assert(game.tab==Game::Inbox && game.detail==388 && !p.browsing && p.currentLine==24);
    assert(p.mark.page==reading.page && p.backlog.size()==backlog && p.mark.count==reading.count+6);
    auto sent=p.mark;
    assert(check.restore(game.arc,"",sent) && check.currentLine==24 && check.phone.has(388,4));
    assert(!check.browseMail(388) && !check.reopen(388));
    --sent.count;
    assert(!check.restore(game.arc,"",sent));
    sent=p.mark;
    sent.answers[sent.count-1]=20;
    assert(!check.restore(game.arc,"",sent));
    game.action(OCHA_ACT_BACK);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.detail==388 && p.menu==Player::Menu::None && !p.browsing);
    game.action(Pc::Handset);
    assert(game.isReading() && !game.mobilePanel());
    assert(check.restore(game.arc,"",p.mark) && check.phone.pending==pending && check.phone.log==p.phone.log);
    while(check.menu!=Player::Menu::Letter){
        assert(check.script<=19 && check.step(check.choices.empty()?-1:0));
    }
    assert(check.target==391 && game.arc.mail[391].attachment==8);
    game.pc.settings=cfg;
    game.pc.reset();
}

static void interfaceTest(Game &game) {
    auto &p = game.player;
    assert(p.restore(game.arc, "", Bookmark{1}));
    game.atTitle = false;
    assert(p.restore(game.arc, "", Bookmark{1}));
    while (p.script==12 || p.script==13 || p.script==14 || (p.script==15 && p.currentLine<81)) {
        if(p.script==13 && p.currentLine==49) {
            assert(p.pageTips==vector<u32>({101,20}));
            game.pc.tipSeconds=0;game.pc.tipQueue.clear();
            game.collection.tips[101]=game.collection.tips[20]=0;
            game.pc.settings.tips=1;game.onPage();
            assert(game.pc.noticeTip==101 && game.pc.tipQueue.front()==20);
            game.pc.nextNotice();game.pc.nextNotice();
        }
        assert(p.step(p.choices.empty()?-1:0));
    }
    // Ctrl advances to the line at the mandatory retry label. It must
    // leave us with an operable phone, even on unread text.
    auto callWindow=p.mark;
    OchaEvent ctrl{};
    ctrl.action=Pc::HoldSkip;
    ctrl.phase=OCHA_PHASE_DOWN;
    game.onPage();
    game.onInput(nullptr,&ctrl);
    for(int i=0;i<5 && game.automatic;++i)game.onTimer(nullptr,nullptr);
    assert(!game.automatic && !game.pc.force && p.menu==Player::Menu::None);
    assert(p.currentLine==84 && p.offers().size()==1 && !p.dialRetries);
    ctrl.phase=OCHA_PHASE_CANCEL;
    game.onInput(nullptr,&ctrl);
    assert(!game.automatic && !game.pc.force);
    assert(p.restore(game.arc,"",callWindow) && p.currentLine==81);
    auto offered=p.offers();
    assert(!p.text.empty() && offered.size()==1 && offered[0].flag==54 && offered[0].contact==3);
    assert(p.step() && p.menu==Player::Menu::Phone);
    auto firstChoice=p.mark;
    assert(p.step(1) && !p.text.empty() && p.currentLine==82);
    assert(p.step() && p.currentLine==83 && p.offers().size()==1);
    game.onPage();
    game.action(Pc::Handset);
    if (game.pc.phone==Pc::Standby) game.action(OCHA_ACT_CONFIRM);
    game.action(Pc::BookList);
    auto contacts=game.visibleContacts();
    auto row=find(contacts.begin(),contacts.end(),3u);
    assert(row!=contacts.end());
    game.action(Pc::DeviceRow+int(row-contacts.begin()));
    assert(game.pc.phonePopup==Pc::DialContact);
    game.action(Pc::PhoneReturn);
    assert(game.pc.phone==Pc::Contacts && game.pc.phonePopup==Pc::NoPopup);
    game.action(OCHA_ACT_CONFIRM);
    game.action(Pc::PhoneCall);
    assert(p.currentLine==86 && p.phone.selected==3 && p.phone.caller==3 && p.handset.raised);
    Player replay;
    assert(replay.restore(game.arc,"",p.mark) && replay.currentLine==86 &&
           replay.phone.caller==3 && replay.pc==p.pc && replay.phone.selected==3);
    assert(replay.restore(game.arc,"",firstChoice) && replay.step(0));
    assert(replay.currentLine==86 && replay.phone.selected==3 && replay.pc==p.pc);
    // On the microwave tutorial the missed call deliberately loops.
    assert(p.restore(game.arc,"",firstChoice) && p.step(1));
    game.onPage();
    for(int retryCount=1;retryCount<=3;retryCount++) {
        for(int guard=0;p.currentLine!=85 && guard<8;++guard)game.action(OCHA_ACT_CONFIRM);
        assert(p.currentLine==85);
        game.action(OCHA_ACT_CONFIRM);
        assert(p.currentLine==84 && int(p.dialRetries)==retryCount);
    }
    assert(game.pc.dialHelp && !game.arc.dialInstructions[0].empty());
    game.action(OCHA_ACT_CONFIRM);
    assert(!game.pc.dialHelp && p.currentLine==84);
    assert(replay.restore(game.arc,"",p.mark) && replay.currentLine==84 && replay.dialRetries==3);
    assert(p.dialLate(54,3) && p.step() && p.currentLine==86);
    auto effectAt = [&](u32 n,u32 t,bool looping) {
        return any_of(p.effectCues.begin(),p.effectCues.end(),[&](auto &cue) {
            return cue.sample==n && cue.tick==t && cue.bus==2 && cue.repeat==looping;
        });
    };
    assert(effectAt(158,0,true) && effectAt(157,60,false));
    assert(replay.restore(game.arc,"",p.mark) && replay.currentLine==86 && replay.phone.caller==3);
    assert(replay.effectCues.empty() && replay.loops[2].empty());
    auto line=PcText::split(game.arc.story.at(15).lines.at(78)).second;
    Image sample;
    vector<Book::Edge> edges;
    assert(game.arc.bitmapText(line,sample,&edges,Book::messageWidth,Book::messagePitch));
    auto second=find_if(edges.begin(),edges.end(),[](auto edge){return edge.bottom>48;});
    assert(second!=edges.end() && second!=edges.begin() && prev(second)->x==1358);
    line=PcText::split(game.arc.story.at(15).lines.at(81)).second;
    edges.clear();
    assert(game.arc.bitmapText(line,sample,&edges,Book::messageWidth,Book::messagePitch));
    // PhoneWave (temporary name) has two 13/32-wide brackets. Keep their
    // fractional advances until the next Chinese character is positioned.
    assert(edges.size()>9 && edges[8].x==7*48+39);
    line=PcText::split(game.arc.story.at(23).lines.at(7)).second;
    edges.clear();
    assert(game.arc.bitmapText(line,sample,&edges,Book::messageWidth,Book::messagePitch));
    size_t email=line.find(PcText::latin("Email",true))/2;
    assert(email && email+4<edges.size() && edges[email-1].bottom==48);
    assert(edges[email].bottom==48+Book::messagePitch && edges[email].x==30 &&
           edges[email+4].x==126);
    auto ruby=PcText::split(game.arc.story.at(22).lines.at(172)).second;
    assert(PcText::hasRuby(ruby) && !PcText::hasRuby(string("\x80\x09\x04\x09",4)));
    assert(game.arc.bitmapText(ruby,sample,&edges,Book::messageWidth,Book::messagePitch));
    assert(edges.front().bottom==72 && edges.back().bottom==72);
    assert(game.arc.bitmapText(ruby,sample,nullptr,Book::messageWidth,Book::messagePitch,1280));
    assert(sample.h==50);
    bool whiteReading=false;
    for (int i=0;i<int(sample.w)*16;++i) {
        u32 px=sample.rgba[i];
        if ((px>>24)>128) {
            assert((px&255)==(px>>24) && (px>>16&255)==(px>>24));
            whiteReading=true;
        }
    }
    assert(whiteReading);
    assert(p.restore(game.arc,"", Bookmark{1}));
    bool sawDraft=false;
    while (p.menu != Player::Menu::Timer) {
        if (p.script==12 && p.currentLine==512 && !p.text.empty()) {
            assert(p.handset.screen==22 && p.handset.draft==8 && p.phone.draft==8);
            assert(p.holds.size()==6 && p.waitTicks()==720);
            for (unsigned i=0; i<6; ++i) {
                auto stroke=find_if(p.effectCues.begin(),p.effectCues.end(),[&](auto &e){
                    return e.bus==2 && e.tick==120*i && e.sample>=172 && e.sample<=174;
                });
                assert(stroke!=p.effectCues.end() && stroke+1!=p.effectCues.end());
                assert((stroke+1)->sample==Player::empty && (stroke+1)->tick==120*(i+1));
                assert(p.holds[i].typing && p.holds[i].pose.draft==2+i && p.holds[i].until==120*(i+1));
                assert(!p.phone.has(2+i,0));
            }
            sawDraft=true;
        }
        assert(p.script <= 15);
        assert(p.step(p.choices.empty() ? -1 : 0));
    }
    assert(sawDraft && game.buttons().size() == 12);
    const auto timerStart=p.mark;
    game.focus=0;
    game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_RIGHT);game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_UP);game.action(OCHA_ACT_CONFIRM);
    game.action(OCHA_ACT_RIGHT);
    assert(game.digits=="120" && game.focus==11 && game.buttons().size()==13);
    game.action(OCHA_ACT_RIGHT);
    assert(game.focus==9);
    game.action(OCHA_ACT_LEFT);game.action(OCHA_ACT_BACK);
    assert(game.focus==11 && game.digits=="12");
    game.action(OCHA_ACT_RIGHT);game.action(OCHA_ACT_CONFIRM);
    assert(game.digits=="12*");
    game.action(Pc::Digit+10);
    assert(p.currentLine==105 && p.timerInput=="12**");
    assert(replay.restore(game.arc,"",p.mark) && replay.timerInput==p.timerInput);
    auto brokenTimer=p.mark;
    brokenTimer.count--;
    assert(!replay.restore(game.arc,"",brokenTimer));
    assert(p.restore(game.arc,"",timerStart));
    game.onPage();
    for (int trial = 0; trial < 10; ++trial) {
        for (int k : {11, 0, 1, 10})
            game.action(Game::Pad + k);
        assert(p.currentLine == 99 && p.mistakes == u32(trial + 1));
        while (p.menu != Player::Menu::Timer)
            assert(p.step());
    }
    Player retry;
    assert(retry.restore(game.arc, "", p.mark) && retry.mistakes == 10);
    for (int k : {0, 1, 10, 11})
        game.action(Game::Pad + k);
    assert(p.currentLine == 108 && (p.awards >> 47 & 1));
    while (p.menu != Player::Menu::Reply || p.replies.empty()) {
        assert(p.mark.page < 10000);
        assert(p.step(p.choices.empty() ? -1 : 0));
    }
    auto before = p.mark.page;
    auto reply = p.replies[0];
    openDraft(game);
    assert(game.composing == 0 && !p.phone.has(reply, 0));
    game.action(Game::Edit);
    assert(game.composing == -1 && before == p.mark.page);
    openDraft(game);
    sendDraft(game);
    assert(p.phone.has(reply, 0) && p.phone.has(reply, 1));
    game.list(Game::Sent);
    assert(find(game.rows.begin(), game.rows.end(), reply) != game.rows.end());
    game.list(Game::Inbox);
    assert(!game.rows.empty());
    game.select(game.rows.front());
    assert(!game.pages.empty());
    game.list(Game::Closed);

    // The second keyword in message 391 spans two lines. Each hit
    // rectangle needs a distinct ID and must select the same response.
    assert(p.restore(game.arc, "", Bookmark{1}));
    while (p.menu!=Player::Menu::Reply || p.target!=391) {
        assert(p.script<=20 && p.mark.page<2000);
        assert(p.step(p.choices.empty()?-1:0));
    }
    game.onPage();
    assert(p.replies.size()==2);
    set<int> controls;
    int fragment=-1;
    for (const auto &button:game.buttons()) {
        assert(controls.insert(button.command).second);
        if (button.command>=Pc::MailFragment && button.command<Pc::MailFragment+3*Game::mailLines)
            fragment=button.command;
    }
    assert(controls.contains(Option+1) && fragment>=0);
    auto original=p.mark;
    for (int command:{Option+1,fragment}) {
        openDraft(game,command);
        assert(game.composing==1 && !p.phone.has(p.replies[1],0));
        game.action(Game::Edit);
        assert(game.composing<0 && p.mark.page==original.page && p.mark.count==original.count);
    }
    while(p.menu!=Player::Menu::Reply || p.target!=473) {
        assert(p.script<=20 && p.mark.page<2000 && p.step(p.choices.empty()?-1:0));
    }
    assert(p.replies.size()==3);
    game.onPage();
    controls.clear();
    for (const auto &button:game.buttons()) assert(controls.insert(button.command).second);
    for (int i=0;i<3;++i)assert(controls.contains(Option+i));
}

// Run every collectible chain from fresh data through the same menus used
// by touch and keyboard. Normal lines can advance without rendering audio.
static void completion(Game &game) {
    auto &arc = game.arc;
    auto &p = game.player;
    game.records = {};
    game.progress = {};
    game.collection = {};
    set<u32> files, ends;
    auto openFile = [&](u32 id) {
        if (files.contains(id))
            return;
        auto item = game.attachment();
        if (!item)
            return;
        files.insert(id);
        auto mark = p.mark;
        game.action(Game::Explore);
        assert(game.fileIndex == 0);
        if (item->video()) {
            assert((id == 0 && game.videoLine == 0) || (id == 296 && game.videoLine == 11));
            if (id == 296) {
                game.action(OCHA_ACT_RIGHT);
                game.action(OCHA_ACT_LEFT);
                assert(game.videoLine == 11);
                for (int line = 11; line <= 112; line++) {
                    assert(game.videoLine == line);
                    game.action(OCHA_ACT_CONFIRM);
                }
            } else
                game.action(Game::BackToMail);
            assert(p.mark.page == mark.page && p.mark.count == mark.count && game.videoLine < 0);
        } else {
            for (size_t index = 0; index < item->count(); ++index) {
                if (index)
                    game.action(Game::NextFile);
                assert(game.fileIndex == int(index));
                if ((!item->images.empty() &&
                     item->images[index] + 3 < arc.wallpaperNames.size()) ||
                    !item->tones.empty())
                    game.action(Game::UseFile);
            }
            game.action(Game::BackToMail);
        }
        assert(game.fileIndex == -1);
    };
    static const map<u32, int> truePath = {{297, 1}, {301, 1}, {304, 0}, {308, 0}, {316, 0},
                                           {324, 0}, {335, 0}, {341, 0}, {344, 0}, {354, 2},
                                           {377, 0}, {381, 1}, {386, 0}};
    static const map<u32, int> bonus = {{297, 0}, {307, 1}, {418, 2}, {483, 1}, {488, 0},
                                        {550, 2}, {614, 0}, {617, 1}, {443, 1}};
    static const map<u32, int> plus = {{388, 0}, {391, 0}, {425, 0}, {429, 0}, {437, 0},
                                       {443, 0}, {504, 0}, {576, 1}, {583, 2}, {592, 1},
                                       {597, 0}, {614, 0}, {617, 2}, {625, 0}, {628, 2}};
    static const map<u32, int> last = {{592, 0}, {596, 0}, {341, 1}, {345, 2}, {359, 0}};
    static const map<u32, int> second = {{344, 2}};

    for (int route = 0; route < 9; ++route) {
        game.list(Game::Closed);
        game.open(StoryMark{1}, true);
        assert(!p.legacyMail && !game.atTitle);
        for (int steps = 0; !p.ended; ++steps) {
            assert(steps < 35000);
            if (p.filmActive()) {
                game.action(Game::SkipFilm);
                continue;
            }
            if (p.choices.empty()) {
                if (!game.records.got(24) && game.records.got(26)) {
                    game.action(Game::Tabs + int(Game::Sent));
                    assert(!game.rows.empty());
                    game.action(Game::Leave);
                }
                for (auto id : p.phone.log) {
                    if (files.contains(id) || id == p.available ||
                        arc.mail[id].attachment >= arc.attachments.size())
                        continue;
                    game.action(Game::Tabs +
                                int(arc.mail[id].incoming() ? Game::Inbox : Game::Sent));
                    auto it = find(game.rows.begin(), game.rows.end(), id);
                    assert(it != game.rows.end());
                    int pos = int(it - game.rows.begin());
                    for (int i = 0; i < pos / game.pageSize(); ++i)
                        game.action(Game::More);
                    game.action(Game::Item + pos % game.pageSize());
                    assert(game.detail == int(id));
                    openFile(id);
                    game.action(Game::Leave);
                }
                bool advanced = p.step();
                assert(advanced != p.ended);
                game.onPage();
                continue;
            }
            game.onPage();
            if (p.menu == Player::Menu::Timer) {
                if (route == 0 && p.mistakes < 10) {
                    for (int key : {11, 0, 1, 10})
                        game.action(Game::Pad + key);
                } else
                    for (int key : {0, 1, 10, 11})
                        game.action(Game::Pad + key);
                continue;
            }
            if (p.menu == Player::Menu::Reply)
                openFile(p.target);
            int pick = p.choices.empty() ? -1 : 0;
            if (p.menu == Player::Menu::Phone) {
                pick = route % 2;
                if (p.script == 123 || p.script == 138 || p.script == 153)
                    pick = (p.script == 123 && route == 0) || (p.script == 138 && route == 1) ||
                           (p.script == 153 && route == 2);
            } else if (p.menu == Player::Menu::Reply) {
                pick = int(p.replies.size());
                auto use = [&](const auto &m) {
                    if (auto it = m.find(p.target); it != m.end())
                        pick = it->second;
                };
                if (route < 3 || route > 4)
                    use(truePath);
                if (route == 3)
                    use(bonus);
                if (route == 4)
                    use(plus);
                if (route == 6)
                    use(last);
                if (route == 7)
                    use(second);
                if (route == 8 && p.target == 386)
                    pick = int(p.replies.size());
            }

            assert(pick >= 0 && size_t(pick) < p.choices.size());
            game.action(Option + pick);
            if (game.pc.phonePopup==Pc::ConfirmReply) {
                game.action(Pc::SelectMail);
                sendDraft(game);
            }
            if (game.readingMail) {
                openFile(p.phone.last);
                game.action(Game::ContinueMail);
            }
        }
        assert(p.ended);
        ends.insert(p.script);
        cout << "Collection pass " << route << " ending " << p.script << " CG "
             << game.records.countCG() << " achievements " << game.records.countAwards() << endl;
    }
    assert(ends.size() == 6 && game.hasBonus());
    assert(files.contains(0) && files.contains(296));
    assert(game.records.countCG() == 108 && !game.records.got(23));
    game.open(StoryMark{1}, true);
    while (p.filmActive())
        game.action(Game::SkipFilm);
    game.action(Game::Tabs);
    assert(game.rows.back() == 645 && game.unread(645));
    int pos = int(game.rows.size()) - 1;
    for (int i = 0; i < pos / game.pageSize(); ++i)
        game.action(Game::More);
    game.action(Game::Item + pos % game.pageSize());
    assert(!game.unread(645));
    openFile(645);
    game.action(Game::Tabs + int(Game::Album));
    assert(game.rows.back() == Game::albumMail + 15);
    game.action(Game::Tabs + int(Game::Records));
    assert(game.rows.size() == 48);
    cout << "Opened " << files.size() << " mail attachments. CG " << game.records.countCG()
         << " / 109, achievements " << game.records.countAwards() << " / 42" << endl;
    for (u32 i = 0; i < 42; ++i)
        if (!game.records.got(i))
            cerr << "Missing " << i << endl;
    assert(files.size() == arc.attachments.size() && files.contains(50));
    assert(game.records.pictures == 65535);
    assert(game.records.countCG() == 109 && game.records.earned == RecordsData::all);
    assert(count(game.collection.tips.begin(), game.collection.tips.end(), u8(1)) == 224);
    assert(count(game.progress.boards.begin(), game.progress.boards.end(), u8(1)) == 27);
}

static void regression(const string &folder, int schedules=1) {
    Game game;
    auto &book = game.arc;
    for (string name : {"script", "bg", "chara", "system", "bgm", "voice", "se"})
        assert(book.mount(folder + "/" + name + ".mpk", name));
    if (!book.loadStory()) {
        cerr << book.error << endl;
        abort();
    }
    assert(book.loadFont());
    auto manual = filesystem::path(folder) / "manual.mpk";
    if (filesystem::exists(manual)) {
        auto fingerprint = book.fingerprint;
        assert(book.mount(manual.string(), "manual") && book.fingerprint == fingerprint);
        Image page;
        for (u32 i : {0, 1})
            assert(loadImage(book, "manual/" + to_string(i), page) && page.w == 1920 &&
                   page.h == 1080);
    }
    assert(book.messages == 32317 && book.story.size() == 176);
    assert(book.visuals.lighting.size()==145);
    assert(book.visuals.actorTint(78)==0xfffbdb);
    assert(book.visuals.actorTint(29)==0xc7cfcf);
    assert(book.visuals.actorTint(23)==0xffffff);
    assert(book.visuals.actorTint(418)==0);
    assert(book.visuals.actorTint(99999)==0xffffff);
    size_t pixels=0;
    for(auto &[i,name]:book.cast) {
        auto box=book.actorBox(i);
        assert(box.w>0 && box.h>0 && !(box.w%3 || box.h%3 || box.x%3 || box.y%3));
        pixels+=size_t(box.w)*box.h;
    }
    auto hat=book.actorBox(40);
    // The crown, uncovered when Daru moves down, lies above y=-540.
    assert(hat.y<=-669 && hat.y+hat.h>=741 && pixels<book.cast.size()*1920*1080);
    assert(book.actorBox(UINT32_MAX).w==0);
    for(auto lips:{0u,1u,2u}) {
        Image frame;
        assert(book.character(40,3,frame,lips));
        assert(frame.w==u32(hat.w) && frame.h==u32(hat.h));
        assert(any_of(frame.rgba.begin(),frame.rgba.begin()+(-540-hat.y)*hat.w,
                      [](u32 p){return (p>>24)>200;}));
    }
    // Check source text through the actual bitmap font. Parsed data alone
    // cannot tell whether a ruby pair or a wrapping boundary draws correctly.
    Image rendered;
    auto draw = [&](const string &s) { assert(s.empty() || book.bitmapText(s, rendered)); };
    for (const auto &entry : book.story)
        for (const auto &s : entry.second.lines)
            draw(s);
    for (const auto &mail : book.mail) {
        draw(mail.subject);
        draw(mail.contact);
        for (const auto &s : Game::paginate(mail.body, 33))
            draw(s);
        for (const auto &s : mail.keywords)
            draw(s);
    }
    for (u32 i = 0; i < book.threads.size(); ++i) {
        game.forumPages(i);
        for (const auto &s : game.pages)
            draw(s);
    }
    for (const auto &tip : book.tips) {
        draw(tip.title);
        for (const auto &s : Game::paginate(tip.body, 33))
            draw(s);
    }
    Player start;
    Image image;
    assert(start.restore(book, "", Bookmark{1}));
    assert(book.mail.size() == 646 && book.tips.size() == 224 && book.threads.size() == 27);
    assert(book.mail[297].keywords.size() == 3 && book.mail[297].links[1] == 299);
    assert(start.scene.voice == "voice/4937" && start.scene.background == "bg/59");
    assert(start.handset.raised && start.handset.screen == 99 && start.lensTicks == 128);
    assert(!book.mobileText[0].empty() && !book.mobileText[81].empty() && book.contacts.size() == 13);
    assert(!Game::letterLayout(book.mail[297]).empty());
    for (const auto &letter : book.mail) {
        assert(letter.keywordOffsets.size() == letter.keywords.size());
        auto lines = Game::letterLayout(letter);
        vector<string> keys(letter.keywords.size());
        for (auto &row : lines)
            for (auto &chunk : row)
                if (chunk.key >= 0)
                    keys.at(chunk.key) += chunk.text;
        assert(keys == letter.keywords);
        for (bool preview:{true,false}) {
            int n=int(lines.size());
            Game::MailViewport bottom(preview,n,n);
            assert(bottom.end==n && bottom.start>=0);
            for (int offset=0;offset<=bottom.offset;++offset) {
                Game::MailViewport view(preview,offset,n);
                assert(view.start>=0 && view.end<=n && view.end-view.start<=12);
                for(int i=view.start;i<view.end;++i)
                    assert(view.top(i)>=261 && view.top(i)+36<=693);
            }
        }
    }
    assert(book.bitmapText(start.text, image) && image.h > 48);
    assert(loadImage(book, start.scene.background, image) && image.w == 1920);
    for (int i = 0; i < 4; ++i)
        assert(start.step());
    assert(start.scene.sprites.at(0).file == "actor/132/4" && start.handset.raised && !start.lensTicks);
    assert(loadImage(book, start.scene.sprites.at(0).file, image));
    assert(any_of(image.rgba.begin(), image.rgba.end(), [](u32 c) { return c >> 24; }));
    assert(loadImage(book, "title", image) && image.w == 1920);
    for (int id = 0; id < 19; ++id)
        assert(loadImage(book, "wall/" + to_string(id), image) && image.w == 414 && image.h == 476);
    assert(!loadImage(book, "wall/19", image));
    assert(book.contacts.size() == 13 && book.tones.size() == 11);
    assert(book.attachments.size() == 22);
    set<u32> pictures, tones, articles;
    for (auto &a : book.attachments) {
        pictures.insert(a.images.begin(), a.images.end());
        tones.insert(a.tones.begin(), a.tones.end());
        articles.insert(a.articles.begin(), a.articles.end());
    }
    assert(pictures.size() == 16 && tones.size() == 4 && articles.size() == 13);
    for (auto id : pictures)
        assert(loadImage(book, "attachment/" + to_string(id), image) && image.w == 680 &&
               image.h == 768);
    for (u32 id = 0; id < 6; ++id)
        assert(loadImage(book, "ending/" + to_string(id), image) && image.h == 168);
    assert(loadImage(book, "dialogue", image) && image.w == 1920);
    assert(loadImage(book, "thumb/207", image) && image.w == 320 && image.h == 180);
    assert(!loadImage(book, "attachment/16", image));
    assert(book.bitmapText(string("\x09\x81\0\x0a\x81\x01\x0b", 7), image) && image.h == 72);
    deepControls(game);
    interfaceTest(game);
    messageTiming(game);
    seededMail(game);
    handsetTriggers(game);
    chapterSaves(game);
    auto movies = filesystem::path(folder) / "movie/1280x720";
    if (!filesystem::is_directory(movies))
        movies = filesystem::path(folder) / "movie/1920x1080";
    if (filesystem::is_directory(movies)) {
        for (auto &file : filesystem::directory_iterator(movies))
            if (lower(file.path().extension().string()) == ".bk2")
                book.movies[lower(file.path().filename().string())] = file.path().string();
        assert(book.movies.size() == 37);
        Player intro;
        assert(intro.restore(book, "", Bookmark{1}) && intro.film == 34);
        assert(intro.step() && intro.film == 35);
        assert(Player{}.restore(book, "", intro.mark));
        assert(intro.step() && !intro.filmActive() && !intro.text.empty());
    }
    set<u32> endings, visited, clips, unlocked, boards, layers;
    for (int pass = 0; pass < 7+6*schedules; ++pass) {
        int route = pass>=7 ? (pass-7)%6 : min(pass, 5);
        Player p;
        Bookmark old{};
        // Repeat the six paths using new-game delivery schedules. The
        // first seven also cover pre-schedule files and v2 migration.
        if(pass>=7) {
            u32 trial=1+(pass-7)/6;
            u32 key=trial==1 ? 931*pass : (trial*773+route*821)%32767+1;
            assert(p.restore(book,"",StoryMark::start(key)));
        } else assert(p.restore(book, "", Bookmark{1}));
        if (pass == 6)
            p.legacyMail = true;
        do {
            assert(p.mark.page < 35000);
            if (p.videoLayer != Player::empty)
                layers.insert(p.videoLayer);
            if (p.filmActive()) {
                clips.insert(p.film);
                assert(!book.film(p.film).empty());
                if (!p.step())
                    break;
                continue;
            }
            if (!p.text.empty())
                visited.insert(p.script);
            if (pass<6 && !p.text.empty()) {
                // Some deliberately black lines use an explicit solid
                // backdrop. Others have a negative plate or an IMV layer.
                bool painted=p.videoLayer!=Player::empty ||
                    !p.scene.background.empty() || p.scene.clearColor!=0xff000000;
                for(auto &plane:p.planes)
                    if(plane.visible && plane.id!=Player::empty && plane.id>>24==255) painted=true;
                for(auto &[index,s]:p.scene.sprites)
                    if(!s.file.starts_with("actor/")) painted=true;
                if (!book.movies.empty()) assert(painted);
            }
            if (p.choices.empty()) {
                assert(!p.text.empty());
                for (auto &audio : {p.scene.music, p.scene.voice, p.scene.effect})
                    if (!audio.empty())
                        assert(book.find(audio + ".ogg"));
                for (auto &audio : p.effects)
                    if (!audio.empty())
                        assert(book.find(audio + ".ogg"));
                if (!p.step())
                    break;
                continue;
            }
            assert(p.choices.size() >= 1);
            int choice = 0;
            if (p.menu == Player::Menu::Phone) {
                choice = route % 2;
                if (p.script == 123 || p.script == 138 || p.script == 153)
                    choice = (p.script == 123 && route == 0) || (p.script == 138 && route == 1) ||
                             (p.script == 153 && route == 2);
            } else if (p.menu == Player::Menu::Letter) {
                choice = route == 3;
            } else if (p.menu == Player::Menu::Reply) {
                static const map<u32, int> words = {
                    {297, 1}, {301, 1}, {304, 0}, {308, 0}, {316, 0}, {324, 0}, {335, 0},
                    {341, 0}, {344, 0}, {354, 2}, {377, 0}, {381, 1}, {386, 0}};
                auto word = words.find(p.target);
                choice = word == words.end() || (route == 4 && p.target == 386)
                             ? int(p.replies.size())
                             : word->second;
                if (route == 5 && p.target == 354) {
                    Player resumed;
                    assert(resumed.restore(book, "", p.mark) && resumed.phone.log == p.phone.log &&
                           resumed.phone.pending == p.phone.pending &&
                           resumed.replies == p.replies);
                }
            }
            if (!(p.menu == Player::Menu::Forum && p.flag >= 1023 && p.flag <= 1026)) {
                assert(old.count < old.answers.size());
                old.answers[old.count++] = u8(choice);
            }
            if (!p.step(choice))
                break;
        } while (true);
        assert(p.ended);
        boards.insert(p.boards.begin(), p.boards.end());
        unlocked.insert(p.unlocked.begin(), p.unlocked.end());
        if (route >= 4) {
            assert(p.phone.has(386, 1) && p.phone.has(386, 4) == (route == 5));
            assert(p.script == (route == 5 ? 187u : 179u));
        }
        if (pass>=7) {
            constexpr u32 expected[]={125,141,155,176,179,187};
            assert(p.script==expected[route]);
            Player again;
            assert(again.restore(book,"",p.mark) && again.script==p.script &&
                   again.phone.state==p.phone.state && again.phone.log==p.phone.log);
        }
        endings.insert(p.script);
        if (pass<13)
            cout << "Last script " << book.scripts.at(p.script) << " at page " << p.mark.page << endl;
        if (route == 5) {
            Player loaded;
            assert(loaded.restore(book, "", p.mark) && loaded.script == p.script);
            assert(loaded.backlog.size() == 200);
            assert(loaded.legacyMail == (pass == 6));
            if (pass != 6)
                continue;
            old.page = p.mark.page - 4 + p.legacyMovies;
            assert(loaded.restore(book, "", old) && loaded.script == p.script &&
                   loaded.phone.state == p.phone.state && loaded.mark.page == p.mark.page &&
                   loaded.mark.count == p.mark.count);
        }
    }
    cout << "Verified " << schedules*6 << " seeded routes and save replays" << endl;
    assert((endings == set<u32>{125, 141, 155, 176, 179, 187}));
    assert(visited.size() == 175);
    assert(unlocked.size() == book.tips.size());
    assert(boards.size() == 14 && boards.contains(23) && boards.contains(26));
    cout << unlocked.size() << " script-driven TIPS" << endl;
    if (!book.movies.empty()) {
        for (auto id : layers)
            cout << "Layer " << id << endl;
        for (u32 id : {6, 9, 23, 28})
            assert(layers.contains(id));
        cout << "Movie IDs ";
        for (u32 id : clips)
            cout << id << " ";
        cout << endl;
        for (u32 id : {1, 2, 3, 4, 5, 25, 26, 32, 34, 35, 36})
            assert(clips.contains(id));
    }
    cout << visited.size() << " scripts with visible pages" << endl;
    completion(game);
}

int main(int argc, char **argv) {
    assert(argc >= 2);
    formats(argv[1]);
    branches();
    inboxReplay();
    worldlines();
    oldSaves();
    assert(argc<=3 || (argc==4 && string_view(argv[3])=="--mail-schedules"));
    if (argc >= 3)
        regression(argv[2],argc==4?32:1);
    cout << "MAGES MPK, SC3, route and bookmark checks passed" << endl;
}
