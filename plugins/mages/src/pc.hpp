#pragma once
#include "progress.hpp"
#include "pc_layout.hpp"

namespace ocha::mages {
struct Settings {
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
        NormalMode
    };
    enum Sub { Main, Load, Extra };
    Sub sub = Main;
    bool splash = true, system = false, quick = false, force = false, revealed = false;
    enum PhonePage { Off, Home, Contacts, SettingsPage };
    PhonePage phone = Off;
    bool resumeSkip = false, fullscreen = true;
    int address = 0;
    int help = -1, config = 0, overwrite = -1;
    float clock = 0, slide = 0, letterTime = 0, opening = 0;
    enum Intro { Ready, Creating, Writing, Reading, Mages, Five, Nitro, Bink };
    Intro intro = Ready;
    float introTick = 0, quickTick = 0;
    bool freshSystem = false;
    string speaker, body;
    PcHistory history;
    float fractionalTime = 0;
    bool compatManual = false, compatQuick = false;
    int pendingShot = -1, pendingLoad = -1, question = -1;
    int returnFocus = 0;
    int pages(bool fast) const {
        return (fast ? compatQuick : compatManual) ? ExtraSlots::pages : ExtraSlots::nativePages;
    }
    bool achievements = false;
    int tipGroup = -1, firstTip = 0;
    bool showNewTips = false;
    vector<u32> recentTips;
    static constexpr int logos[] = {503, 499, 504, 500};
    static constexpr int dialogueWidth = Book::messageWidth, dialoguePitch = Book::messagePitch;
    u32 lastChapter = 0;
    vector<Book::Edge> edges;
    Settings settings;
    unique_ptr<ExtraSlots> book = make_unique<ExtraSlots>();
    array<u8, 12> unmute{};
    static constexpr const char *saveFile = "mages-slots-v1", *prefs = "mages-options-v1";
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
        resumeSkip = false;
        sub = Main;
        system = quick = force = false;
        help = overwrite = pendingLoad = question = -1;
        achievements = false;
        config = 0;
    }
};
} // namespace ocha::mages
