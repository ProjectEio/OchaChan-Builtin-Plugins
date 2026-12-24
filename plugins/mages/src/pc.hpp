#pragma once
#include "progress.hpp"
#include "pc_layout.hpp"

namespace ocha::mages {
struct LegacySettings {
    u32 fingerprint = 0, textSpeed = 2, movie = 5;
    u8 tips = 1, phoneStop = 1, autoSave = 0, sync = 1, skipVoice = 1;
    array<u8, 12> voice{5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5};
    static constexpr const char *speakers[] = {"crs", "may", "suz", "ruk", "fei", "moe",
                                               "oka", "dar", "ten", "mar", "nak"};
    size_t character(const string &code) const {
        return size_t(find(begin(speakers), end(speakers), code) - begin(speakers));
    }
    bool valid(u32 expected) const {
        return fingerprint == expected && textSpeed <= 4 && movie <= 5 && autoSave <= 2 &&
               tips <= 1 && phoneStop <= 1 && sync <= 1 && skipVoice <= 1 &&
               all_of(voice.begin(), voice.end(), [](u8 v) { return v <= 5; });
    }
};
// Keep the old 0..5 controls readable, but do not quantize the PC sliders
// through the shared reader's six-step volume buttons.
struct Settings {
    u32 fingerprint = 0, textSpeed = 2, movie = 50;
    u8 tips = 1, phoneStop = 1, autoSave = 1, sync = 1, skipVoice = 0;
    array<u8, 12> voice{};
    array<u8, 3> mix{50, 50, 50};
    u8 autoRate = 3, resolution = 1, fullscreen = 0, reserved = 0;
    Settings() { voice.fill(100); }
    // Byte retained from v2. Incoming mail and calls use separate sounds
    // and each has its own four-position vibration control.
    // Tone 0 is Beginning of fight. OFF is its own row and must not
    // shift any of the eleven saved tone IDs in older collections.
    static constexpr unsigned silentTone = 11;
    unsigned smsTone() const { return min(unsigned(reserved & 15), silentTone); }
    void smsTone(unsigned n) { reserved = u8((reserved & 0xf0) | min(n, silentTone)); }
    unsigned vibration(bool sms) const { return (reserved >> (sms ? 6 : 4)) & 3; }
    void vibration(bool sms, unsigned n) {
        int shift = sms ? 6 : 4;
        reserved = u8((reserved & ~(3u << shift)) | ((n & 3u) << shift));
    }
    size_t character(const string &code) const {
        return LegacySettings{}.character(code);
    }
    bool valid(u32 expected) const {
        auto level = [](u8 v) { return v <= 100; };
        return fingerprint == expected && textSpeed <= 10 && autoRate <= 10 && movie <= 100 &&
               autoSave <= 2 && tips <= 1 && phoneStop <= 1 && sync <= 1 && skipVoice <= 1 &&
               resolution <= 2 && fullscreen <= 1 &&
               all_of(voice.begin(), voice.end(), level) && all_of(mix.begin(), mix.end(), level);
    }
    void upgrade(const LegacySettings &s, const auto &save) {
        textSpeed = s.textSpeed * 10 / 4;
        movie = s.movie * 20;
        tips = s.tips;
        phoneStop = s.phoneStop;
        autoSave = s.autoSave;
        sync = s.sync;
        skipVoice = s.skipVoice;
        autoRate = clamp(u32(save.speed), 0u, 4u) * 10 / 4;
        for (int i = 0; i < 3; ++i)
            mix[i] = u8(min(5u, u32(save.volume[i])) * 20);
        for (size_t i = 0; i < voice.size(); ++i)
            voice[i] = u8(s.voice[i] * 20);
    }
};
// Keep the 12 established slot indices in the existing save. Additional
// slots live in their own file so the v3 auto-save stays small.
struct ExtraSlots {
    static constexpr int perPage = 8, nativePages = 6, pages = 10, total = perPage * pages;
    struct Preview {
        u32 bg = UINT32_MAX, date = 0;
    };
    u32 fingerprint = 0;
    StoryMark spare[total - 12]{};
    Preview manual[total]{};
    StoryMark quick[total]{};
    Preview recent[total]{};
    u32 head = 0;
};
struct Pc {
    enum {
        Press = 400,
        TitleLoad,
        TitleExtra,
        Help,
        QuickList,
        QuickResume,
        System,
        HideSystem,
        HelpPrev,
        HelpNext,
        HelpBack,
        FlipSound,
        FlipCharacter,
        FlipBasic,
        ResetPage,
        ToggleTips,
        ToggleAutoSave,
        ToggleSync,
        ToggleVoice,
        TogglePhone,
        Rate,
        MovieVolume,
        PrevSetting,
        NextSetting,
        HoldSkip,
        SaveConfirm,
        SaveCancel,
        CloseTitle,
        OpenTitle,
        Handset,
        BookList,
        PhoneSettings,
        PhoneReturn,
        ToggleScreen,
        ExitGame,
        SkipStartup,
        LockCell,
        Achievements,
        ConfirmYes,
        ConfirmNo,
        SaveCell = 440,
        VoiceCell = 460,
        VoiceToggle = 480,
        SavePage = 500,
        AlbumPage = 520,
        FlipConfig = 530,
        SaveLock = 540,
        TipRow = 560,
        TipScroll = 590,
        TipTextScroll,
        PageEarlier,
        PageLater,
        NormalMode,
        ZoomIn,
        ZoomOut,
        WindowMode,
        FullMode,
        Resolution,
        StepResolution = 605,
        ScreenShot,
        MediaScroll,
        PhoneMenu, PhoneBookDetail, PhoneAlert, PhoneVibration, PhonePreview, PhoneTop, PhoneBottom,
        PhoneApply, PhoneCall, PhoneSms, PhoneMail, PhoneFiles, PhonePrevious, PhoneNext,
        LogRow = 640,
        DeviceRow = 850,
        SelectMail = 870,
        Digit = 888,
        MailFragment = 1000
    };
    enum Sub { Main, Load, Extra };
    Sub sub = Main;
    bool splash = true, system = false, quick = false, force = false, revealed = false;
    enum PhonePage { Off, Standby, Home, Contacts, SettingsPage, Vibrate, ContactDetails, MailPage, NewMail, PreparedMail };
    enum PhonePopup { NoPopup, PickWallpaper, PickTone, OpenAttachment, DialContact, ConfirmReply, ConfirmSend, Sending };
    PhonePopup phonePopup = NoPopup;
    PhonePage phone = Off;
    bool dialHelp=false;
    bool resumeSkip = false;
    int resolutionApplied = -1;
    float pageTurn = 0;
    // Keep the alert alive across SC3 text pages, including held skip.
    float smsAlert = 0, unreadTime = 0;
    int address = 0, mobileFirst = 0, mobileFocus = 0, phoneChoice = 0, mailOffset = 0;
    bool sms = false, mobileRaised = false, pendingMail = false;
    bool receivedTrigger = false, ringing = false;
    float sendTime=0;
    float toastTime = 0, vibrationTime = 0, previewSeconds = 0, videoReturn = 0;
    // A photo dissolves over the live handset in 16 ticks. The lower
    // window changes opacity at half that speed.
    int photo=-1;
    float photoReturn=0;
    int mobileToast = -1, ringtoneBus = -1;
    int help = -1, config = 0, overwrite = -1;
    float clock = 0, slide = 0, opening = 0, closing = 0, skipTicks=0;
    // The PC ADV writer advances at 60 Hz. Each cell and both copies
    // of its shadow go from 0 to 255 in steps of 32. Confirm brings up
    // all outstanding cells together without fading the earlier ones.
    static constexpr float inkTicks=8.f;
    float letterTime=0, lettersPerTick=1, fillTime=inkTicks;
    unsigned letterAlpha(size_t i) const {
        float age=(letterTime-float(i))/lettersPerTick;
        if (revealed) age=max(age,fillTime);
        return min(255u,unsigned(clamp(age+.001f,0.f,inkTicks))*32u);
    }
    enum Intro { Ready, Creating, Writing, Reading, Mages, Five, Nitro, Bink };
    Intro intro = Ready;
    float introTick = 0, quickTick = 0;
    bool freshSystem = false;
    float lensLeft = 0, cueTime = 0, cueTicks = 0;
    int readRow=-1;
    float readAuto=0;
    bool startPending = false;
    string speaker, body;
    PcHistory history;
    float fractionalTime = 0;
    bool compatManual = false, compatQuick = false;
    int pendingShot = -1, pendingLoad = -1, question = -1;
    int returnFocus = 0, resumeMenu = -1;
    float saveTick = 0;
    int pages(bool fast) const {
        return (fast ? compatQuick : compatManual) ? ExtraSlots::pages : ExtraSlots::nativePages;
    }
    int playMode = 2, nowPlaying = -1, mediaStart = 0;
    float trackTime = 0;
    u32 shuffle = 19701031;
    bool cgGuide = true, screenshot = false;
    int zoom = 0;
    float panX = 0, panY = 0, panRangeX = 0, panRangeY = 0;
    bool achievements = false;
    int tipGroup = -1, firstTip = 0;
    vector<u32> recentTips;
    deque<u32> tipQueue;
    void nextNotice() {
        if (tipQueue.empty()) {
            tipSeconds=0;
            noticeTip=UINT32_MAX;
            return;
        }
        noticeTip=tipQueue.front();
        tipQueue.pop_front();
        tipSeconds=3;
    }
    void enqueueNotice(u32 id) {
        tipQueue.push_back(id);
        if (tipSeconds<=0) nextNotice();
    }
    // The notification outlives its line, including while Ctrl advances the script.
    u32 noticeTip = UINT32_MAX;
    float tipSeconds = 0;
    // A new notification slides down from the top, holds, then
    // travels back up. The hit rectangle moves with the text.
    int tipOffsetTicks() const {
        int remaining=int(ceilf(tipSeconds*60.f-.001f));
        return clamp(16-min(remaining,180-remaining),0,16);
    }
    int tipTop() const {return 40-6*tipOffsetTicks();}
    int writingSlot = -1;
    bool wasEmpty = false;
    static constexpr int logos[] = {503, 499, 504, 500};
    static constexpr int dialogueWidth = Book::messageWidth, dialoguePitch = Book::messagePitch;
    u32 lastChapter = 0;
    vector<Book::Edge> edges;
    Settings settings;
    unique_ptr<ExtraSlots> book = make_unique<ExtraSlots>();
    array<u8, 12> unmute{};
    static constexpr const char *saveFile = "mages-slots-v1", *prefs = "mages-options-v2";
    static constexpr u32 gold = 0xffffab32;
    static constexpr const char *titleNames[] = {"开始游戏", "读取存档", "鉴赏与资料", "设置",
                                                 "帮助"};
    static constexpr int mainActions[] = {NewGame, TitleLoad, TitleExtra, OCHA_ACT_CONFIG, Help};
    static constexpr int menuActions[] = {
        OCHA_ACT_LOG, OCHA_ACT_QSAVE, QuickList, OCHA_ACT_SAVE, OCHA_ACT_LOAD, 0,
        OCHA_ACT_CONFIG, ToggleScreen, Help, OpenTitle, HideSystem, ExitGame};
    static constexpr const char *menuNames[] = {"回看", "快速保存", "快速读取", "保存进度",
        "读取进度", "TIPS", "设置", "全屏", "帮助", "返回标题", "关闭菜单", "退出游戏"};
    static constexpr int titleRow(Sub sub, int i) {
        return sub == Main ? i : sub == Load ? 5 + i : 9 + i;
    }
    static Button region(int id, string label, layout::Box box, bool active = false) {
        return {id, std::move(label), layout::px(box.x), layout::px(box.y), layout::px(box.w),
                layout::px(box.h), active};
    }
    static string calendar(u32 d) {
        static constexpr const char *day[] = {"WED", "THU", "FRI", "SAT", "SUN", "MON", "TUE"};
        if (d < 728 || d > 926)
            return {};
        u32 m = d / 100, n = d % 100;
        u32 delta = (m - 7) * 31 + n - 28;
        return to_string(m) + "/" + to_string(n) + "  (" + day[delta % 7] + ")";
    }
    void reset() {
        phone = Off;
        receivedTrigger = ringing = pendingMail = mobileRaised = sms = false;
        mobileToast = -1;
        sendTime=toastTime = vibrationTime = 0;
        smsAlert = unreadTime = 0;
        photo=-1;
        photoReturn=0;
        videoReturn = 0;
        phonePopup = NoPopup;
        phoneChoice = mobileFocus = mobileFirst = mailOffset = 0;
        resumeMenu = -1;
        saveTick = tipSeconds = 0;
        tipQueue.clear();
        writingSlot = -1;
        noticeTip = UINT32_MAX;
        dialHelp=false;
        resumeSkip = startPending = false;
        lastChapter=0;
        letterTime=0;
        fillTime=inkTicks;
        opening=closing=0;
        lettersPerTick=1;
        readRow=-1;readAuto=0;
        skipTicks=lensLeft = cueTicks = cueTime = 0;
        sub = Main;
        system = quick = force = false;
        help = overwrite = pendingLoad = question = -1;
        achievements = false;
        config = 0;
    }
};
} // namespace ocha::mages
