// Shared handset controller for the free phone and SC3 scripted calls.
// The mailbox, address book and all route choices still belong to Player.
bool phoneTab() const { return tab == Inbox || tab == Sent || tab == Wallpaper || tab == Ringtone; }
bool outgoingEvent() const {
    return player.menu==Player::Menu::Phone && (player.flag==54 || player.flag==55);
}
vector<Player::Outgoing> contactActions(u32 id) const {
    auto out=player.offers();
    erase_if(out,[&](auto a){return a.contact!=id;});
    return out;
}
vector<Player::Outgoing> addressActions() const {
    auto entries=visibleContacts();
    if (size_t(pc.address)>=entries.size()) return {};
    return contactActions(entries[pc.address]);
}
bool acceptContact(Player::Outgoing offer) {
    closePhone();
    if (offer.request<player.pc && player.menu==Player::Menu::None) {
        if (player.dialLate(offer.flag,offer.contact)) next();
        return true;
    }
    // Resolve the existing bookmark choice, even if the trigger was
    // opened on the line immediately before that choice.
    if (offer.request==player.pc && player.menu==Player::Menu::None) next();
    while (player.menu==Player::Menu::Phone && player.pc<=offer.request &&
           !player.choices.empty()) next(int(player.choices.size())-1);
    if (player.menu==Player::Menu::Phone && player.flag==offer.flag &&
        size_t(offer.option)<player.choices.size() &&
        u32(player.choices[offer.option].result)==offer.contact) next(offer.option);
    return true;
}
bool dialContactInput(int cmd) {
    auto options=addressActions();
    if (cmd==Pc::PhoneReturn || cmd==OCHA_ACT_BACK || options.empty()) {
        pc.phonePopup=Pc::NoPopup;
        return true;
    }
    int n=int(options.size());
    if (cmd>=OCHA_ACT_UP && cmd<=OCHA_ACT_RIGHT)
        pc.phoneChoice=(pc.phoneChoice+1)%n;
    else if (cmd==OCHA_ACT_CONFIRM)
        return acceptContact(options[clamp(pc.phoneChoice,0,n-1)]);
    else if (cmd==Pc::PhoneCall || cmd==Pc::PhoneSms)
        for (auto a:options)
            if (a.flag==(cmd==Pc::PhoneCall?54u:55u)) return acceptContact(a);
    return true;
}
bool phoneEvent() const {
    return tab == Closed && (player.menu == Player::Menu::Letter ||
                             player.menu == Player::Menu::Reply ||
                             player.menu == Player::Menu::Timer ||
                             player.menu == Player::Menu::Phone);
}
bool mobilePanel() const {
    return !atTitle && !showing() && panel == Panel::None && fileIndex < 0 && !pc.system &&
           pc.help < 0 && (pc.phone != Pc::Off || phoneTab() || phoneEvent());
}
bool manualPhone() const {
    return player.signal() || !player.handset.scripted || (player.handset.enabled && !player.handset.blocked && !player.handset.raised) ||
           (!player.text.empty() && !player.offers().empty());
}
void stopRingtone() {
    pc.ringing = false;
    if (pc.ringtoneBus >= 2 && pc.ringtoneBus < 6) {
        int bus = exchange(pc.ringtoneBus, -1);
        const auto &name = player.loops[bus - 2];
        sound.play(arc, bus, name, !name.empty());
    }
    pc.vibrationTime = 0;
}
void ringPhone(bool sms, bool preview = false, int index = -1) {
    stopRingtone();
    u32 tone = index < 0 ? (sms ? pc.settings.smsTone() : collection.tone) : u32(index);
    if (tone < arc.tones.size()) {
        // Avoid cutting a looping environmental sound while a phone rings.
        int bus = 5;
        while (bus > 2 && !player.loops[bus-2].empty()) --bus;
        pc.ringtoneBus = bus;
        sound.play(arc, bus, "se/" + to_string(arc.tones[tone]), !sms && !preview);
    }
    if (!preview) {
        pc.ringing = !sms;
        vibratePhone(sms);
    }
}
void vibratePhone(bool sms) {
    unsigned pattern = pc.settings.vibration(sms);
    if (pattern) {
        pc.vibrationTime = .18f + pattern * .12f;
        auto intensity = to_string(pattern);
        tell(OCHA_NOTICE_HAPTIC, intensity.c_str());
    }
}
void phoneToast(int line) {
    pc.mobileToast = line;
    pc.toastTime = 1.4f;
}
// The two mandatory calls have ordinary dialogue up to a backwards
// branch. Ctrl follows the no-call path to that line and stops there,
// leaving Z and the address book available. Don't spin through the loop
// or let a timer consume the "decline" option on its last line.
bool retryPhoneCall() {
    if (!player.repeatDial()) return false;
    automatic=0;
    pc.force=pc.resumeSkip=false;
    next();
    pc.dialHelp=player.script==15 && player.dialRetries>=3;
    return true;
}
void advanceToCall(bool held) {
    if (!held || !player.chapter || player.chapter->phoneRetry.empty()) return;
    if (outgoingEvent() && player.pc && player.chapter->phoneRetry.contains(player.pc-1) &&
        !player.choices.empty()) {
        pc.force=true;
        automatic=2;
        next(int(player.choices.size())-1);
    }
    if (player.menu!=Player::Menu::None || player.text.empty()) return;
    for (auto &option:player.offers()) {
        auto it=player.chapter->phoneRetry.find(option.request);
        if (it!=player.chapter->phoneRetry.end() && player.pc>it->second) {
            automatic=0;
            pc.force=pc.resumeSkip=false;
            break;
        }
    }
}
void deferIncoming(int mode, bool held) {
    if (player.menu!=Player::Menu::Letter || pc.mobileRaised || tab!=Closed ||
        pc.phone!=Pc::Off || player.choices.size()!=2) return;
    pc.resumeSkip=false;
    automatic=mode;
    pc.force=held;
    next(1);
}
// On a free-phone line the delivery interrupts fast-forward but does
// not itself replace the dialogue. Some later scenes immediately lock
// the handset or close the reply window. Keep those as explicit events
// so the player can still reply before the following command runs.
bool settleIncoming() {
    if (!pc.pendingMail || atTitle || inBackground || hasPrompt() || pc.system ||
        panel != Panel::None || tab != Closed || pc.phone != Pc::Off || pc.mobileRaised)
        return false;
    pc.pendingMail = false;
    if (player.menu != Player::Menu::Letter || player.choices.size() != 2)
        return false;
    Player preview = player;
    if (!preview.step(1) || preview.available != player.target ||
        preview.menu != Player::Menu::None || preview.text.empty() ||
        !preview.handset.enabled || preview.handset.blocked || preview.handset.raised)
        return false;
    deferIncoming(0, false);
    return true;
}
void phonePage() {
    // A scripted fold may span several messages during Ctrl skip.
    if (player.transition.foldPhone && !player.handset.raised && !player.restoredPage)
        pc.closing=foldAfterSend() && entering()?0:1;
    else if (!pc.force || player.handset.raised || player.restoredPage || player.menu!=Player::Menu::None)
        pc.closing=0;
    pc.pendingMail = player.menu == Player::Menu::Letter;
    pc.receivedTrigger = false;
    bool calling = player.signal() == 47 ||
                   (player.menu == Player::Menu::Phone && player.flag == 47);
    if (!calling && (!pc.smsAlert || player.menu!=Player::Menu::None || !phoneUnseen()))
        stopRingtone();
    pc.mobileRaised = false;
    pc.mobileToast = -1;
    pc.phonePopup = Pc::NoPopup;
    pc.photo=-1;
    pc.photoReturn=0;
    pc.videoReturn=0;
    pc.sendTime=0;
    // Incoming mail first shows every keyword as an unselected link.
    // Down selects the first link and Up selects the last.
    if (player.menu==Player::Menu::Reply) focus=int(player.replies.size());
    pc.mobileFirst = pc.mobileFocus = pc.phoneChoice = pc.mailOffset = 0;
    pc.toastTime = 0;
    if (calling) {
        if (!pc.ringing) ringPhone(false);
        if (pc.settings.phoneStop) automatic = 0;
    } else if (player.menu==Player::Menu::None && player.signal()==46 &&
               player.signalRequest()==player.pc && !player.handset.incoming) {
        // 2606 is also tested when the player is asked to compose a reply.
        // Pause on the line offering the phone, before the branch opcode.
        if (pc.settings.phoneStop) automatic=0;
    } else if (player.menu == Player::Menu::Phone && player.flag == 46 && !player.signal())
        ringPhone(true);
    else if (player.menu == Player::Menu::Letter || player.mailArrived) {
        if (player.menu==Player::Menu::Letter) {
            pc.smsAlert=2;
            pc.unreadTime=1.5f;
        }
        ringPhone(true);
        if (pc.settings.phoneStop) automatic = 0;
    } else if (player.handset.raised && player.handset.screen==25)
        ringPhone(true);
    else if (player.menu == Player::Menu::Reply || player.menu == Player::Menu::Timer) {
        pc.mobileRaised = true;
        pc.opening = 1;
    }
}
void openPhone(Pc::PhonePage page, int position = 0) {
    pc.closing=0;
    pc.phone = page;
    pc.phonePopup = Pc::NoPopup;
    automatic = 0;
    pc.mobileFocus = pc.mobileFirst = pc.mailOffset = 0;
    focus = position;
}
void phoneTabOpen(Tab target) {
    pc.phone = Pc::Off;
    pc.phonePopup = Pc::NoPopup;
    list(target);
    // An unread icon remains in the calendar until the mail is opened.
    // Entering the inbox already ends the temporary delivery banner.
    if (target==Inbox) pc.smsAlert=pc.unreadTime=0;
    pc.mobileFirst = pc.mobileFocus = pc.mailOffset = 0;
    if (target == Ringtone || target == Wallpaper) {
        u32 current = target == Wallpaper ? collection.wallpaper :
                      pc.sms ? pc.settings.smsTone() : collection.tone;
        auto p = find(rows.begin(), rows.end(), current);
        if (p != rows.end())
            pc.mobileFocus = int(p - rows.begin());
    }
}
// Use the same route (including the legacy choice on its first line)
// whether the phone is used immediately or after more dialogue.
bool followSignal() {
    u32 which = player.signal();
    if (!which) return false;
    automatic = 0;
    pc.resumeSkip = pc.force = false;
    if (player.menu == Player::Menu::None) {
        if (player.signalRequest() < player.pc) {
            if (!player.answerLate(which)) return false;
            next();
            return true;
        }
        next();
    }
    if (player.menu != Player::Menu::Phone || player.flag != which ||
        player.choices.empty()) return false;
    next(0);
    return true;
}
void closePhone() {
    bool received = exchange(pc.receivedTrigger, false);
    int viewedRow=received && tab==Inbox && detail==int(player.phone.last)?pc.mailOffset:0;
    stopRingtone();
    if (phoneTab()) list(Closed);
    pc.phone = Pc::Off;
    pc.phonePopup = Pc::NoPopup;
    pc.mobileRaised = false;
    pc.mobileToast = -1;
    pc.toastTime = 0;
    pc.closing=pc.opening;
    pc.opening = 0;
    focus = 0;
    if (received && player.signal()==46 && followSignal() && player.transition.mailStride && entering()) {
        // An already scrolled message continues at the current position.
        pc.cueTime=min(pc.cueTicks,float(min(u32(viewedRow),player.handset.row)*player.transition.mailStride));
    }
}
void setPhoneChoice(int value) {
    int count = int(rows.size());
    pc.mobileFocus = clamp(value, 0, max(0, count - 1));
    int lines = tab == Wallpaper ? 6 : 12;
    pc.mobileFirst = pc.mobileFocus / lines * lines;
}
bool mobileMenuAction(int cmd) {
    bool back = cmd == OCHA_ACT_BACK || cmd == Pc::PhoneReturn || cmd == Close;
    bool direction = cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT;
    if (pc.phone==Pc::NewMail) {
        if (back || cmd==Pc::Handset) closePhone();
        else if (cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhoneMenu || cmd==Tabs)
            phoneTabOpen(Inbox);
        return true;
    }
    if (pc.phone==Pc::PreparedMail) {
        auto options=contactActions(Phone::none);
        if (back || cmd==Pc::Handset || options.empty()) closePhone();
        else if (cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhoneSms) acceptContact(options.front());
        return true;
    }
    if (pc.phonePopup==Pc::DialContact) return dialContactInput(cmd);
    bool ok = cmd == OCHA_ACT_CONFIRM;
    int delta = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_LEFT || cmd == Prev ? -1 : 1;
    if (cmd == Pc::Handset) {
        closePhone();
        return true;
    }
    if (cmd == Pc::PhoneMenu && pc.phone == Pc::Home) {
        openPhone(Pc::MailPage);
        return true;
    }
    if (cmd == Tabs || cmd == Tabs + int(Sent)) {
        phoneTabOpen(cmd == Tabs ? Inbox : Sent);
        return true;
    }
    if (cmd == Pc::BookList) {
        pc.address = 0;
        openPhone(Pc::Contacts);
        return true;
    }
    if (cmd == Pc::PhoneSettings) {
        openPhone(Pc::SettingsPage);
        return true;
    }
    if (cmd == Tabs + int(Forum)) {
        pc.phone = Pc::Off;
        list(Forum);
        return true;
    }
    if (back) {
        if (pc.phone == Pc::ContactDetails)
            openPhone(Pc::Contacts, pc.address);
        else if (pc.phone == Pc::Vibrate)
            openPhone(Pc::SettingsPage, pc.sms ? 2 : 1);
        else if (pc.phone == Pc::MailPage)
            openPhone(Pc::Home);
        else if (pc.phone == Pc::Contacts || pc.phone == Pc::SettingsPage)
            openPhone(Pc::Home, pc.phone == Pc::Contacts ? 1 : 3);
        else if (pc.phone == Pc::Home && player.handset.scripted)
            openPhone(Pc::Standby);
        else
            closePhone();
        return true;
    }
    if (pc.phone == Pc::Standby) {
        if (ok || cmd == Pc::PhoneMenu)
            openPhone(Pc::Home);
    } else if (pc.phone == Pc::Home) {
        if (direction) {
            int option = focus ^ ((cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN) ? 2 : 1);
            if (option == 2 && !hasForum())
                option = focus == 0 ? 3 : 0;
            focus = option;
        } else if (ok) {
            const int ids[] = {Pc::PhoneMenu, Pc::BookList, Tabs + int(Forum), Pc::PhoneSettings};
            return mobileMenuAction(ids[clamp(focus,0,3)]);
        }
    } else if (pc.phone == Pc::MailPage) {
        if (direction) focus ^= 1;
        if (ok) phoneTabOpen(focus==0 ? Inbox : Sent);
    } else if (pc.phone == Pc::Contacts || pc.phone == Pc::ContactDetails) {
        int n = int(visibleContacts().size());
        if (!n) return true;
        if (cmd >= Pc::DeviceRow && cmd < Pc::DeviceRow + n) {
            focus = pc.address = cmd - Pc::DeviceRow;
            ok = true;
        }
        if (direction || cmd == Prev || cmd == More) {
            pc.address = (pc.address + delta + n) % n;
            focus = pc.address;
        } else if (cmd==Pc::PhoneBookDetail || (ok && pc.phone==Pc::ContactDetails)) {
            openPhone(pc.phone == Pc::Contacts ? Pc::ContactDetails : Pc::Contacts, pc.address);
        } else if (ok && !addressActions().empty()) {
            pc.phonePopup=Pc::DialContact;
            pc.phoneChoice=0;
        }
    } else if (pc.phone == Pc::SettingsPage) {
        if (cmd==Pc::PhoneVibration && focus>0) cmd=Pc::DeviceRow+2+focus;
        if (direction) focus = (focus+3+delta)%3;
        if (cmd >= Pc::DeviceRow && cmd < Pc::DeviceRow + 5) {
            focus = cmd - Pc::DeviceRow;
            ok = true;
        }
        if (ok || cmd == Tabs + int(Wallpaper) || cmd == Tabs + int(Ringtone)) {
            int entry = cmd == Tabs + int(Wallpaper) ? 0 : cmd == Tabs + int(Ringtone) ? 1 : focus;
            pc.sms = entry == 2 || entry == 4;
            if (entry < 3) {
                phoneTabOpen(entry ? Ringtone : Wallpaper);
                setPhoneChoice(pc.mobileFocus);
            } else
                openPhone(Pc::Vibrate, int(pc.settings.vibration(pc.sms)));
        }
    } else if (pc.phone == Pc::Vibrate) {
        if (direction)
            focus = (focus + 4 + delta) % 4;
        if (cmd >= Pc::DeviceRow && cmd < Pc::DeviceRow + 4) {
            focus = cmd - Pc::DeviceRow;
            ok = true;
        }
        if (ok) {
            pc.settings.vibration(pc.sms, focus);
            storeSettings();
            vibratePhone(pc.sms);
            openPhone(Pc::SettingsPage, pc.sms ? 2 : 1);
            phoneToast(pc.sms ? 53 : 52);
        }
    }
    return true;
}
bool hasForum() const {
    for (size_t i = 0; i < min(progress.boards.size(), arc.threads.size()); ++i)
        if (progress.boards[i])
            return true;
    return false;
}
static MailLines letterLayout(const Letter &mail) { return layoutMail(mail); }
const Letter *mobileLetter() const {
    u32 id = UINT32_MAX;
    if (tab == Inbox || tab == Sent)
        id = u32(detail);
    else if (readingMail)
        id = player.phone.last;
    else if (player.menu == Player::Menu::Reply)
        id = size_t(composing) < player.replies.size() ? player.replies[composing] : player.target;
    if (id >= arc.mail.size()) return nullptr;
    return &arc.mail[id];
}
static constexpr int mailLines = 12;
int visibleMailLines() const {return mailLines-(composing>=0?2:3);}
struct MailViewport {
    int offset,headers,start,end;
    MailViewport(bool preview,int row,int length) {
        headers=preview?2:3;
        offset=clamp(row,0,max(0,length+headers-mailLines));
        start=max(0,offset-headers);
        end=min(length,offset-headers+mailLines);
    }
    int top(int i) const {return 261+36*(headers+i-offset);}
};
void scrollLetter(int change, int selected = -1) {
    auto *item = mobileLetter();
    if (!item) return;
    auto layout = letterLayout(*item);
    int target = pc.mailOffset + change;
    int lines=visibleMailLines();
    for (int i = 0; selected >= 0 && i < int(layout.size()); ++i)
        for (auto &p : layout[i])
            if (p.key == selected)
                target = clamp(target,i-lines+1,i+mailLines-lines);
    pc.mailOffset = clamp(target, 0, max(0, int(layout.size()) - lines));
}
bool phoneListInput(int cmd) {
    bool inbox = tab == Inbox || tab == Sent;
    if (cmd >= Tabs && cmd < Tabs + int(Closed)) {
        if (cmd == Tabs || cmd == Tabs + int(Sent)) {
            phoneTabOpen(cmd == Tabs ? Inbox : Sent);
            return true;
        }
        return false;
    }
    if (cmd == Explore || cmd == Leave || cmd == ApplyWall || (cmd >= Item && cmd < Item + 7))
        return false;
    if (cmd == Pc::Handset) {
        closePhone();
        return true;
    }
    bool back=cmd==OCHA_ACT_BACK || cmd==Pc::PhoneReturn || cmd==ReturnList;
    if (tab==Ringtone && detail>=0) {
        if(back || cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhonePreview) {
            stopRingtone();
            detail=-1;
            pc.phonePopup=Pc::NoPopup;
        }
        return true;
    }
    if (tab==Wallpaper && detail>=0) {
        if (back || cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhonePreview) {
            detail=-1;
            pc.phonePopup=Pc::PickWallpaper;
            return true;
        }
        if (cmd!=Pc::PhoneApply) return true;
    }
    if (pc.phonePopup==Pc::PickWallpaper || pc.phonePopup==Pc::PickTone) {
        if (back) {
            stopRingtone();
            pc.phonePopup=Pc::NoPopup;
            return true;
        }
        if (cmd==OCHA_ACT_UP || cmd==OCHA_ACT_DOWN) {
            pc.phoneChoice^=1;
            return true;
        }
        if (cmd==OCHA_ACT_CONFIRM) cmd=pc.phoneChoice?Pc::PhoneApply:Pc::PhonePreview;
        if (cmd!=Pc::PhonePreview && cmd!=Pc::PhoneApply) return true;
    }
    if (back) {
        stopRingtone();
        if (detail >= 0) {
            detail = -1;
            pc.mailOffset = 0;
            sheet = focus = 0;
            pages.clear();
        } else {
            int position = inbox ? int(tab==Sent) : tab == Wallpaper ? 0 : pc.sms ? 2 : 1;
            list(Closed);
            openPhone(inbox ? Pc::MailPage : Pc::SettingsPage, position);
        }
        return true;
    }
    if (cmd == Pc::PhoneTop || cmd == Pc::PhoneBottom || cmd == MoreText || cmd == PrevText) {
        scrollLetter(cmd == Pc::PhoneTop || cmd == PrevText ? -mailLines : mailLines);
        return true;
    }
    if (inbox && detail >= 0) {
        if (cmd == OCHA_ACT_DOWN || cmd == OCHA_ACT_UP)
            scrollLetter(cmd == OCHA_ACT_DOWN ? 1 : -1);
        else if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT ||
                 cmd == Pc::PageEarlier || cmd == Pc::PageLater) {
            setPhoneChoice(pc.mobileFocus + ((cmd == OCHA_ACT_LEFT || cmd == Pc::PageEarlier) ? -1 : 1));
            if (size_t(pc.mobileFocus) < rows.size()) {
                pc.mailOffset = 0;
                select(rows[pc.mobileFocus]);
            }
        } else if (cmd == OCHA_ACT_CONFIRM) {
            if (attachment()) viewFile(0);
            else phoneListInput(ReturnList);
        }
        return true;
    }
    if (inbox && (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)) {
        phoneTabOpen(tab == Sent ? Inbox : Sent);
        return true;
    }
    if (rows.empty()) return true;
    if (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN || cmd == Pc::PageEarlier ||
        cmd == Pc::PageLater || cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT) {
        bool up = cmd == OCHA_ACT_UP || cmd == Pc::PageEarlier || cmd == OCHA_ACT_LEFT;
        int delta = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN ? 1 : tab==Wallpaper ? 6 : 12;
        setPhoneChoice(pc.mobileFocus + (up ? -delta : delta));
        if (tab == Wallpaper && detail >= 0)
            detail = int(rows[pc.mobileFocus]);
        return true;
    }
    if (cmd >= Pc::DeviceRow && cmd < Pc::DeviceRow + (tab==Wallpaper ? 6 : 12)) {
        setPhoneChoice(pc.mobileFirst + cmd - Pc::DeviceRow);
        cmd = OCHA_ACT_CONFIRM;
    }
    if (size_t(pc.mobileFocus) >= rows.size())
        return true;
    u32 id = rows[pc.mobileFocus];
    if (!inbox && cmd==Pc::PhonePreview) {
        pc.phoneChoice=0;
        if (tab==Wallpaper) select(id);
        else if(id<arc.tones.size()) {
            pc.phonePopup=Pc::NoPopup;
            pc.previewSeconds=0;
            detail=int(id);
            ringPhone(pc.sms,true,int(id));
        }
        return true;
    }
    if(tab==Ringtone && id==Settings::silentTone && cmd==OCHA_ACT_CONFIRM) cmd=Pc::PhoneApply;
    if (!inbox && cmd==OCHA_ACT_CONFIRM) {
        pc.phoneChoice=0;
        pc.phonePopup=tab==Wallpaper?Pc::PickWallpaper:Pc::PickTone;
        return true;
    }
    if (cmd == OCHA_ACT_CONFIRM || cmd == Pc::PhoneApply) {
        if (inbox) {
            pc.mailOffset = 0;
            select(id);
        } else {
            int message = tab == Wallpaper ? 75 : pc.sms ? 51 : 34;
            pc.phonePopup=Pc::NoPopup;
            detail=-1;
            stopRingtone();
            if (tab == Wallpaper) {
                if (collection.wallpaper != id) records.give(28);
                collection.wallpaper = id;
            } else if (pc.sms) {
                if (pc.settings.smsTone() != id) records.give(29);
                pc.settings.smsTone(id);
                storeSettings();
            } else {
                if (collection.tone != id) records.give(29);
                collection.tone = id;
            }
            syncRecords();
            saveCollection();
            phoneToast(message);
        }
        return true;
    }
    return false;
}
// In a scripted reply window (2606/2620), the highlighted message
// has both its reply and story bits set. Reopening the handset alone
// must never commit a branch. These messages have no keyword links.
bool storyReply() const {
    return tab==Inbox && detail>=0 && !player.handset.incoming && player.signal()==46 &&
           player.phone.has(detail,2) && player.phone.has(detail,3);
}
bool replyPopup() const {
    return pc.phonePopup==Pc::ConfirmReply || pc.phonePopup==Pc::ConfirmSend ||
           pc.phonePopup==Pc::Sending;
}
void composeReply() {
    if (size_t(focus)>=player.replies.size()) return;
    composing=focus;
    pc.mailOffset=0;
    pages=paginate(arc.mail[player.replies[composing]].body,36,8);
    focus=sheet=0;
}
void returnToInbox(bool showBody = false) {
    u32 id = player.target;
    player.leaveMail();
    composing = -1;
    pc.mobileRaised = false;
    phoneTabOpen(Inbox);
    auto pos = find(rows.begin(), rows.end(), id);
    if (pos == rows.end()) return;
    setPhoneChoice(int(pos - rows.begin()));
    if (showBody) select(id);
}
bool replyPopupInput(int cmd) {
    if (pc.phonePopup == Pc::Sending) {
        if (pc.sendTime >= 1 && (cmd == OCHA_ACT_CONFIRM || cmd == OCHA_ACT_BACK ||
                                 cmd == Pc::PhoneReturn || cmd == Pc::Handset)) {
            pc.phonePopup = Pc::NoPopup;
            if (player.browsing)
                returnToInbox(true);
            else if (player.menu == Player::Menu::Reply && size_t(composing) < player.replies.size())
                next(composing);
        }
        return true;
    }
    bool draft=pc.phonePopup==Pc::ConfirmReply;
    // If a link is highlighted the PC prompt still offers the file
    // on the next row. Remember the link while looking at the file.
    if (draft && attachment()) {
        if (cmd==OCHA_ACT_UP || cmd==OCHA_ACT_DOWN) {
            pc.phoneChoice^=1;
            return true;
        }
        if (cmd==Pc::PhoneFiles || cmd==Explore || (cmd==OCHA_ACT_CONFIRM && pc.phoneChoice)) {
            pc.phoneChoice=0;
            pc.phonePopup=Pc::NoPopup;
            viewFile(0);
            return true;
        }
    }
    if(cmd==Pc::PhoneReturn || cmd==OCHA_ACT_BACK || cmd==Edit || cmd==Pc::Handset) {
        pc.phonePopup=Pc::NoPopup;
    } else if(cmd==OCHA_ACT_CONFIRM || cmd==(draft?int(Pc::SelectMail):int(Send))) {
        pc.phonePopup=Pc::NoPopup;
        if (draft && storyReply()) {
            pc.receivedTrigger=true;
            closePhone();
        } else if (draft) composeReply();
        else if (size_t(composing)<player.replies.size()) {
            pc.phonePopup=Pc::Sending;
            pc.sendTime=0;
        }
    }
    return true;
}
bool mobileAction(int cmd) {
    if (replyPopup()) return replyPopupInput(cmd);
    if (player.menu==Player::Menu::Reply && pc.phonePopup==Pc::NoPopup && composing<0 &&
        cmd>=Pc::MailFragment && cmd<Pc::MailFragment+mailLines*int(player.replies.size())) {
        action(Option+(cmd-Pc::MailFragment)/mailLines);
        return true;
    }
    if (pc.phonePopup==Pc::OpenAttachment) {
        if (cmd==OCHA_ACT_BACK || cmd==Pc::PhoneReturn) pc.phonePopup=Pc::NoPopup;
        else if (cmd==OCHA_ACT_CONFIRM || cmd==Explore || cmd==Pc::PhoneFiles) {
            pc.phonePopup=Pc::NoPopup;
            viewFile(0);
        }
        return true;
    }
    if ((cmd==OCHA_ACT_CONFIRM || cmd==Pc::SelectMail) && storyReply()) {
        pc.phoneChoice=0;
        pc.phonePopup=Pc::ConfirmReply;
        return true;
    }
    // Reading an SC3-triggered message resumes the authored scene.
    // A later visit, and the paperclip itself, use the normal file viewer.
    if (cmd==OCHA_ACT_CONFIRM && pc.receivedTrigger && player.signal()==46 &&
        tab==Inbox && detail>=0 &&
        (detail==int(player.phone.last) || player.phone.has(detail,3))) {
        closePhone();
        return true;
    }
    if (cmd==Pc::PhoneFiles || (cmd==OCHA_ACT_CONFIRM &&
        ((phoneTab() && detail>=0 && (tab==Inbox||tab==Sent)) || readingMail))) {
        if (composing<0 && attachment()) {
            pc.phonePopup=Pc::OpenAttachment;
            return true;
        }
    }
    if (pc.phone != Pc::Off)
        return mobileMenuAction(cmd);
    if (phoneTab())
        return phoneListInput(cmd);
    if (!phoneEvent())
        return false;
    if (player.menu == Player::Menu::Timer) {
        if (cmd == Pc::System || (cmd >= Pc::Digit && cmd < Pc::Digit + 12)) {
            int k = cmd == Pc::System ? 1 : cmd - Pc::Digit;
            action(Pad + (k == 0 ? 10 : k == 10 ? 9 : k == 11 ? 11 : k-1));
            return true;
        }
        return false;
    }
    if (player.menu==Player::Menu::Phone && !pc.mobileRaised &&
        (cmd==Pc::Handset || cmd==Pc::PhoneAlert) &&
        (player.signal()==47 || (player.signal()==46 && !player.handset.incoming)))
        return followSignal();
    if (outgoingEvent() && !pc.mobileRaised) {
        if (cmd==Pc::Handset || cmd==Pc::PhoneAlert) {
            auto preset=contactActions(Phone::none);
            pc.mobileRaised=true;
            pc.opening=0;
            openPhone(preset.empty()?Pc::Standby:Pc::PreparedMail);
            focus=0;
            return true;
        }
        if (cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhoneReturn || cmd==OCHA_ACT_BACK) {
            next(int(player.choices.size())-1);
            return true;
        }
    }
    if (cmd == Pc::Handset || cmd == Pc::PhoneAlert) {
        if (player.browsing) {
            returnToInbox();
            closePhone();
        } else if (!pc.mobileRaised) {
            pc.mobileRaised = true;
            pc.opening = 0;
            focus = 0;
            if (player.menu==Player::Menu::Letter) {
                stopRingtone();
                openPhone(Pc::NewMail);
            }
        } else
            action(OCHA_ACT_BACK);
        return true;
    }
    if (cmd == Pc::PhoneTop || cmd == Pc::PhoneBottom || cmd == PrevText || cmd == MoreText ||
        cmd == Pc::PageEarlier || cmd == Pc::PageLater) {
        scrollLetter(cmd == Pc::PhoneTop || cmd == PrevText || cmd == Pc::PageEarlier ?
                     -visibleMailLines() : visibleMailLines());
        return true;
    }
    if (cmd == OCHA_ACT_BACK || cmd == Pc::PhoneReturn) {
        if (composing >= 0) action(Edit);
        else if (readingMail) action(ContinueMail);
        else if (player.browsing) returnToInbox();
        else if (!player.choices.empty()) next(int(player.choices.size()) - 1);
        return true;
    }
    if (cmd == Explore) return false;
    if (cmd == Send || cmd == Edit || cmd == ContinueMail) {
        pc.mailOffset = 0;
        if (cmd == Edit) scrollLetter(0,composing);
        return false;
    }
    if (readingMail || composing >= 0) {
        if (cmd>=OCHA_ACT_UP && cmd<=OCHA_ACT_RIGHT) {
            int lines=(cmd==OCHA_ACT_DOWN || cmd==OCHA_ACT_UP)?1:visibleMailLines();
            scrollLetter((cmd==OCHA_ACT_DOWN || cmd==OCHA_ACT_RIGHT)?lines:-lines);
            return true;
        }
        return false;
    }
    if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT && !player.choices.empty()) {
        bool previous = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_LEFT;
        int n = int(player.choices.size());
        if (player.menu == Player::Menu::Reply && (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT))
            scrollLetter(previous ? -mailLines : mailLines);
        else {
            focus = (focus + (previous ? n - 1 : 1)) % n;
            if (player.menu == Player::Menu::Reply)
                scrollLetter(0, focus);
        }
        return true;
    }
    if (cmd == OCHA_ACT_CONFIRM || (cmd >= Option && cmd < Option + int(player.choices.size()))) {
        if (cmd == OCHA_ACT_CONFIRM && !pc.mobileRaised) {
            action(Pc::PhoneAlert);
            return true;
        }
        pc.mobileRaised = true;
        pc.mailOffset = 0;
        if (cmd != OCHA_ACT_CONFIRM)
            focus = cmd - Option;
        if (player.menu == Player::Menu::Phone && player.flag == 46 && !focus)
            stopRingtone();
        if (player.menu == Player::Menu::Reply && size_t(focus) >= player.replies.size()) {
            if (cmd == OCHA_ACT_CONFIRM && attachment())
                pc.phonePopup = Pc::OpenAttachment;
            else if (player.browsing)
                returnToInbox();
            else
                next(int(player.choices.size())-1);
            return true;
        }
        if (player.menu == Player::Menu::Phone && player.flag != 46) {
            next(focus);
            return true;
        }
        if (player.menu == Player::Menu::Letter) {
            next(focus);
            return true;
        }
    }
    return false;
}
void tickPhone(float dt, bool &playing) {
    if (settleIncoming()) playing = true;
    if (pc.phonePopup == Pc::Sending && pc.sendTime < 1 && mobilePanel() &&
        !inBackground && !hasPrompt()) {
        playing = true;
        pc.sendTime = min(1.f, pc.sendTime + clamp(dt, 0.f, .25f));
        if (pc.sendTime >= 1 && player.browsing) {
            // The result stays on screen until the player acknowledges
            // it. Persist on arrival so a suspend cannot lose a sent mail.
            if (!player.sendMail(composing)) {
                pc.phonePopup = Pc::NoPopup;
                message("无法发送短信");
                return;
            }
            saves.latest = player.mark;
            persist();
            records.visit(player);
            syncRecords();
            collection.awards |= player.awards;
            saveCollection();
        }
    }
    if (!atTitle && panel==Panel::None && !pc.system && !hidden &&
        currentPhone().enabled && (tab==Closed || phoneTab())) {
        if (pc.smsAlert>0 || phoneUnseen()) {
            if (pc.smsAlert>0) {
                pc.smsAlert=max(0.f,pc.smsAlert-dt);
                if (!pc.smsAlert && pc.ringtoneBus>=2 && !pc.mobileRaised &&
                    player.menu==Player::Menu::None) stopRingtone();
            }
            else pc.unreadTime=fmodf(pc.unreadTime+dt,3.f);
            playing=true;
        } else pc.unreadTime=0;
    }
    if (pc.photoReturn>0) {
        pc.photoReturn=max(0.f,pc.photoReturn-dt*60);
        playing=true;
    }
    if (pc.videoReturn>0) {
        pc.videoReturn=max(0.f,pc.videoReturn-dt*60);
        playing=true;
    }
    if ((tab==Ringtone && detail>=0) || fileIndex>=0) {
        pc.previewSeconds+=dt;
        if(tab==Ringtone || pc.ringtoneBus>=2 || (videoLine==0 && pc.previewSeconds<.25f) ||
           (pc.photo>=0 && pc.previewSeconds<32.f/60))
            playing=true;
    }
    if (pc.toastTime > 0) {
        pc.toastTime = max(0.f, pc.toastTime - dt);
        if (!pc.toastTime) pc.mobileToast = -1;
        playing = true;
    }
    if (pc.vibrationTime > 0) {
        pc.vibrationTime = max(0.f, pc.vibrationTime - dt);
        playing = true;
    }
    if (mobilePanel() && (pc.phone != Pc::Off || pc.mobileRaised) && pc.opening < 1) {
        pc.opening = min(1.f, pc.opening + 6.f * dt);
        playing = true;
    }
    if (pc.closing>0 && !mobilePanel()) {
        pc.closing=max(0.f,pc.closing-6.f*dt);
        playing=true;
    }
    if (phoneEvent() && !outgoingEvent() && !pc.mobileRaised && panel == Panel::None)
        playing = true;
}
vector<u32> visibleContacts() const { return player.phone.addressBook(arc.contacts.size()); }
int addressFirst() const {
    return clamp(pc.address - 11, 0, max(0, int(visibleContacts().size()) - 12));
}
void phoneButtons(vector<Button> &b) const {
    b.clear();
    auto hit = [&](int cmd, const string &name, layout::Box box) {
        b.push_back(Pc::region(cmd, name, box));
    };
    auto row = [&](int cmd, const string &label, int region) {
        hit(cmd,label,layout::phone[region]);
    };
    if (replyPopup()) {
        if (pc.phonePopup == Pc::Sending) {
            if (pc.sendTime >= 1) {
                hit(OCHA_ACT_CONFIRM,"确认",{1350,217,440,476});
                hit(Pc::PhoneReturn,"返回来信",{1450,771,351,291});
            }
            return;
        }
        if (pc.phonePopup==Pc::ConfirmReply) {
            row(Pc::SelectMail,"回复",10);
            if (attachment()) row(Pc::PhoneFiles,"打开附件",11);
        } else row(Send,"发送",10);
        hit(Pc::PhoneReturn,"返回",{1650,771,151,128});
        hit(OCHA_ACT_CONFIRM,"确认",{1450,902,231,160});
        return;
    }
    if (pc.phonePopup==Pc::DialContact) {
        int index=0;
        for (auto &a:addressActions()) {
            row(a.flag==54?Pc::PhoneCall:Pc::PhoneSms,a.flag==54?"电话呼叫":"发送短信",10+index);
            if (++index>=2)break;
        }
        hit(Pc::PhoneReturn,"返回通讯簿",{1650,771,151,128});
        hit(OCHA_ACT_CONFIRM,"确认",{1450,902,231,160});
        return;
    }
    if (phoneEvent() && player.menu == Player::Menu::Timer) {
        static constexpr const char *pad[] = {"1","2","3","4","5","6","7","8","9","*","0","#"};
        for (int i = 0; i < 12; ++i) row(Pad+i,pad[i],34+i);
        if (!digits.empty()) hit(Pc::PhoneReturn,"删除一位",{1650,771,151,128});
        return;
    }
    if (phoneEvent() && !pc.mobileRaised) {
        if (outgoingEvent()) {
            hit(Pc::PhoneAlert,"打开手机",{1620,0,300,210});
            hit(OCHA_ACT_CONFIRM,"继续对白",{0,210,1920,870});
            return;
        }
        hit(Pc::PhoneAlert, "打开手机", {1270,0,650,1080});
        hit(Pc::PhoneReturn, "忽略", {0,0,1270,1080});
        return;
    }
    if (pc.phone==Pc::NewMail) {
        row(Pc::PhoneMenu,"打开收件箱",1);
    } else if (pc.phone==Pc::PreparedMail) {
        row(Pc::PhoneSms,"发送短信",10);
    } else if (pc.phone == Pc::Standby) {
        row(Pc::PhoneMenu,"主菜单",1);
        hit(Tabs,"邮件",{1356,781,100,110});
        hit(Pc::BookList,"通讯录",{1572,781,100,110});
    } else if (pc.phone == Pc::Home) {
        row(Pc::PhoneMenu,"邮件",2);
        row(Pc::BookList,"通讯录",3);
        if (hasForum()) hit(Tabs+int(Forum),"@channel",{1445,416,88,88});
        row(Pc::PhoneSettings,"设置",4);
    } else if (pc.phone == Pc::MailPage) {
        row(Tabs,"收件箱",5);
        row(Tabs+int(Sent),"发件箱",6);
    } else if (pc.phone == Pc::Contacts) {
        int start = addressFirst(), count = int(visibleContacts().size());
        for (int i = 0; i < 12 && i+start < count; ++i)
            row(Pc::DeviceRow + i + start, "联系人 " + to_string(1+i+start), 12+i);
        if (start) hit(Prev,"向上",{1360,217,207,43});
        if (start+12 < count) hit(More,"向下",{1567,217,207,43});
    } else if (pc.phone == Pc::ContactDetails) {
        row(Pc::PhoneBookDetail,"通讯录",1);
    } else if (pc.phone == Pc::SettingsPage) {
        static constexpr const char *settings[] = {"更改壁纸","来电铃声","短信铃声","来电振动","短信振动"};
        for (int i=0;i<3;++i) row(Pc::DeviceRow+i,settings[i],5+i);
        // The PC list has three items. The two Android-only vibration
        // controls use the spare soft keys, outside that list.
        hit(Pc::DeviceRow+3,settings[3],{1350,781,142,105});
        hit(Pc::DeviceRow+4,settings[4],{1500,781,146,105});
    } else if (pc.phone == Pc::Vibrate) {
        for (int i = 0; i < 4; ++i)
            row(Pc::DeviceRow+i,i ? "类型 " + to_string(i) : "关闭",5+i);
    } else if (auto letter = mobileLetter()) {
        auto lines = letterLayout(*letter);
        if (pc.phonePopup==Pc::OpenAttachment) {
            row(Explore,"打开附件",10);
            hit(Pc::PhoneReturn,"返回邮件",{1650,771,151,128});
            hit(OCHA_ACT_CONFIRM,"确认",{1450,902,231,160});
            return;
        }
        if (attachment() && composing < 0 && !pc.mailOffset)
            hit(Pc::PhoneFiles,"打开附件",{1360,260,414,43});
        if (storyReply())
            hit(Pc::SelectMail,"短信操作",{1360,303,370,336});
        if (pc.mailOffset) row(Pc::PhoneTop,"上页",46);
        if (pc.mailOffset+visibleMailLines() < int(lines.size())) row(Pc::PhoneBottom,"下页",47);
        if (player.menu == Player::Menu::Reply && composing < 0 && tab == Closed) {
            // A keyword can wrap. Give every visible fragment its own
            // hit rectangle and control ID, preserving a single reply.
            int last=-1;
            MailViewport view(false,pc.mailOffset,int(lines.size()));
            for (int i=view.start;i<view.end;++i)
                for (auto &span : lines[i])
                    if (span.key >= 0 && size_t(span.key) < player.replies.size()) {
                        int command=last==span.key?Pc::MailFragment+span.key*mailLines+i-view.start:Option+span.key;
                        hit(command,"回复 "+to_string(span.key+1),
                            {1360+span.left,view.top(i),span.width,36});
                        last=span.key;
                    }
        }
        if (composing >= 0) {
            row(Send,"发送短信",1);
        } else if (readingMail)
            hit(ContinueMail,"继续",{1360,217,414,43});
        else if (tab != Closed)
            hit(ReturnList,"返回列表",{1360,217,414,43});
    } else if (tab == Inbox || tab == Sent) {
        row(Tabs,"收件箱",24);
        row(Tabs+int(Sent),"发件箱",25);
        for (int i=0; i<12 && i+pc.mobileFirst < int(rows.size()); ++i)
            row(Pc::DeviceRow+i, "邮件 "+to_string(i+pc.mobileFirst+1), 12+i);
    } else if (tab == Ringtone && detail >= 0)
        row(Pc::PhonePreview,"停止试听",1);
    else if (tab == Wallpaper && detail >= 0)
        row(Pc::PhonePreview,"返回预览菜单",1);
    else if (tab == Ringtone || tab == Wallpaper) {
        if (pc.phonePopup!=Pc::NoPopup) {
            row(Pc::PhonePreview,tab==Ringtone?"试听":"预览",10);
            row(Pc::PhoneApply,"设置",11);
        } else {
            for (int i=0; i<(tab==Ringtone?12:6) && i+pc.mobileFirst < int(rows.size()); ++i)
                row(Pc::DeviceRow+i,"选择 "+to_string(i+pc.mobileFirst+1),(tab==Ringtone?12:28)+i);
        }
    } else if (phoneEvent()) {
        for (int i=0;i<int(player.choices.size());++i) {
            int count = int(player.choices.size());
            hit(Option+i,player.choices[i].label,{1390,396+i*36-(count-2)*18,353,36});
        }
    }
    if (phoneTab() || mobileLetter()) {
        hit(Pc::PageEarlier, "上页", {1350,781,142,105});
        hit(Pc::PageLater, "下页", {1500,781,146,105});
    }
    hit(Pc::PhoneReturn,"返回",{1650,771,151,128});
    hit(OCHA_ACT_CONFIRM,"确认",{1450,902,231,160});
}
