// PC coordinate space. The visible handset area is one 414 x 476 screen
// below a separate 48-pixel status bar, shared with the zoomed-in view.
static constexpr u32 mobileInk = 0xff111627, mobileBlue = 0xff31549c;
void phoneRect(int x, int y, int w, int h, u32 color) {
    stage.drawColorRect(layout::px(x),layout::px(y),layout::px(w),layout::px(h),color);
}
// The hyperlink stroke covers a fractional pixel above the solid
// baseline. Use screen coordinates so both phone sizes use the same
// coverage when the display is scaled or letterboxed.
void phoneUnderline(int x,int baseline,int width,int cell,u32 color) {
    if (!stage.surfaceH || width<=0) return;
    float scale=stage.surfaceH/1080.f;
    float thickness=cell*scale/14.f;
    float solid=floorf(thickness);
    float unit=720.f/stage.surfaceH;
    float top=(roundf(baseline*scale)-solid)*unit;
    if(solid>0)
        stage.drawColorRect(layout::px(x),top,layout::px(width),solid*unit,color);
    auto alpha=u32(roundf((color>>24)*(thickness-solid)));
    if (alpha)
        stage.drawColorRect(layout::px(x),top-unit,layout::px(width),unit,(color&0xffffff)|(alpha<<24));
}
void phoneString(const string &line, float x, float y, int width, u32 color = white, int size = 30,
                 bool center = false) {
    if (!stage.ready || line.empty() || width <= 0) return;
    int surface=clamp(int(stage.surfaceW),640,1920);
    float scale=surface/1920.f, unit=1280.f/surface;
    int pixels=clamp(int(roundf(size*scale)),8,48);
    int pad=(pixels+31)/32;
    auto t=stage.texture(arc,"hand/"+to_string(pixels)+"/"+line);
    if (!t.id || t.w<=u32(2*pad) || t.h<=u32(2*pad)) return;
    float fit=min({1.f,width*scale/(t.w-2*pad),36.f*scale/(t.h-2*pad)});
    float left=x*scale+(center?(width*scale-(t.w-2*pad)*fit)*.5f:0.f);
    stage.drawQuad(t.id,(roundf(left)-pad)*unit,(roundf(y*scale)-pad)*unit,
                   t.w*fit*unit,t.h*fit*unit,color,false);
}
void phoneWord(int id,int x,int y,int width,u32 color=white,int size=30,bool center=false) {
    if (size_t(id)<arc.mobileText.size())
        phoneString(arc.mobileText[id],x,y,width,color,size,center);
}
void phoneBody() {
    pcChip("phone",0,0,564,1080,1282.5f,1.5f);
}
bool phoneUnseen() const {
    if (auto h=activeHold(); h && h->unread) return true;
    return any_of(player.phone.log.begin(),player.phone.log.end(),[&](u32 i){
        return i<arc.mail.size() && arc.mail[i].incoming() && unread(i);
    });
}
void phoneCalendar(u32 tint=white,bool outgoing=false) {
    // 2010/07/28 is Wednesday. The PC version prints the date with
    // individual seven-segment sprites and a separate weekday tile.
    if (pc.cueTime<pc.cueTicks && storyTime()<player.transition.calendarAt)
        return;
    unsigned m = player.date / 100, d = player.date % 100;
    if (!stage.ready || (!outgoing && !currentPhone().enabled) || m < 7 || m > 9 || !d || d > 31)
        return;
    bool unseen=phoneUnseen();
    bool incoming=(currentPhone().incoming && tab!=Inbox && unread(player.phone.last)) || (unseen && pc.smsAlert>0) ||
        (phoneEvent() && !pc.mobileRaised && player.menu==Player::Menu::Phone &&
         player.flag==46 && (player.handset.incoming || !player.signal()));
    if (incoming) pcChip("phone",947,1120,392,125,82,41,tint);
    else pcChip("phone",580,1120,360,90,99,58,tint);
    if (unseen)
        pcChip("phone",418,1212,35,24,323.5f,72,tint);
    pcChip("phone",454,1212,42,24,359.5f,72,tint);
    pcChip("phone",498,1212,36,24,403.5f,72,tint);
    if (incoming || (unseen && pc.unreadTime>=1.5f)) {
        phoneWord(incoming ? 20 : 80,144,111,265,tint,30);
        return;
    }
    int numbers[]{int(m),13,int(d/10),int(d%10)};
    for(int i=0;i<4;++i) {
        pcChip("phone",502+numbers[i]*36,1365,34,48,149.5f+36*i,90,tint);
    }
    unsigned day=((m-7)*31+d+3)%7;
    // The first cell contains the parentheses. The seven three-letter
    // names occupy the remaining cells and share their center.
    pcChip("phone",417,1237,76,26,307.5f,110.5f,tint);
    int cell=int(day)+1;
    pcChip("phone",417+76*(cell%4),1237+27*(cell/4),76,26,307.5f,110.5f,tint);
}
void phoneStatus(bool network = true) {
    pcChip("phone",2656,network ? 0 : 48,414,48,1360.5f,170.5f);
    if (phoneUnseen())
        pcChip("phone",832,1292,48,32,1652,178);
}
void phoneMenuBackground() {
    pcChip("phone",2656,284,414,476,1360.5f,217.5f);
}
void phoneMenu(int focus) {
    phoneMenuBackground();
    for (int i=0;i<4;++i)
        pcChip("phone",2658+i*102,focus==i?1423:1321,99,97,
               1431+(i%2)*156,289.5f+128*(i/2));
    phoneWord(35+clamp(focus,0,3),1388,553,371);
}
void phoneSheet(bool settings) {
    phoneMenuBackground();
    pcChip("phone",2656,763,414,295,1360.5f,217);
    if (settings) pcChip("phone",2656,1060,414,76,1360.5f,216);
}
void phoneSelection(int y, bool chosen, int height = 36) {
    if (chosen)
        phoneRect(1360,y,414,height,mobileBlue);
}
void phoneOptions(bool mail, bool vibe, int focus) {
    phoneSheet(!mail);
    int count=mail?2:vibe?4:3;
    for (int i=0;i<count;++i) {
        int y=307+i*36;
        if (i==focus) pcChip("phone",2436,1018,18,24,1386,y+8);
        phoneWord((vibe?23:mail?0:4)+i,1414,y+3,354,i==focus?0xffff0000:0xff000000,30);
    }
    int description=vibe?(pc.sms?49:48):(mail?42:45)+clamp(focus,0,count-1);
    phoneWord(description,1388,553,375);
}
void addressList(int position, bool details) {
    auto contacts=visibleContacts();
    position=clamp(position,0,max(0,int(contacts.size())-1));
    int start=clamp(position-11,0,max(0,int(contacts.size())-12));
    mailPaper(details || contacts.empty() ? -1 : position-start,true);
    pcChip("phone",2656,190,414,44,1360,217);
    phoneWord(41,1409,220,348,white,36);
    if (contacts.empty()) return;
    if (!details) {
        for (int i=0;i<12 && start+i<int(contacts.size());++i) {
            auto &contact=arc.contacts[contacts[start+i]];
            int y=260+36*i;
            if (contact.first.empty()) phoneWord(3,1360,y+1,414,0xff000000,36);
            else phoneString(contact.first,1360,y+1,414,0xff000000,36);
        }
        if (contacts.size()>12) {
            int y=260+int(386.f*position/(contacts.size()-1));
            phoneRect(1766,y,7,44,0xff56b2e9);
        }
    } else {
        auto &[name,number]=arc.contacts[contacts[position]];
        phoneString(name.empty()?arc.mobileText[3]:name,1374,353,386,mobileInk,33,true);
        phoneString(number,1370,422,394,mobileInk,33,true);
    }
}
void storyAddresses(bool prompt) {
    auto contacts=visibleContacts();
    auto &pose=currentPhone();
    auto it=find(contacts.begin(),contacts.end(),pose.person);
    addressList(it==contacts.end()?int(pose.entry):int(it-contacts.begin()),false);
    if (prompt) phoneFileMenu(16);
}
void handsetPrompt(int first, int second=-1, int selected=0) {
    pcChip("phone",2267,251,359,206,1388,386);
    int line=second<0?0:clamp(selected,0,1);
    pcChip("phone",2436,1018,18,24,1405.5f,403+36*line);
    phoneWord(first,1434,399,278,line==0?0xffff0000:0xff000000,30);
    if (second>=0) phoneWord(second,1434,435,278,line==1?0xffff0000:0xff000000,30);
}
void phoneMusic(const string &song,float seconds) {
    phoneRect(1360,217,414,476,0xff000000);
    pcChip("phone",879,1291,298,49,1416,306);
    // 48 marquee lamps run around the edge, one revolution every
    // eight groups. Each lamp has all eight brightness steps in phone.dds.
    auto dot=[&](int x,int y,int i){
        int tone=(i+6-int(seconds*15))&7;
        pcChip("phone",501+int(roundf(tone*16.5f)),1349,16,16,x-8,y-8);
    };
    for(int i=0;i<20;++i) {
        dot(1394+i*18,281,i);
        dot(1394+i*18,371,43-i);
    }
    for(int i=1;i<5;++i) {
        dot(1736,281+i*18,19+i);
        dot(1394,281+i*18,48-i);
    }
    phoneString(song,1397,441,348,white,36);
    pcChip("phone",2332,1060,232,76,1452,570);
    int elapsed=clamp(int(seconds),0,359999);
    int time[]={elapsed/36000,elapsed/3600%10,14,elapsed/600%6,elapsed/60%10,14,elapsed/10%6,elapsed%10};
    for(int i=0;i<8;++i)
        pcChip("phone",502+time[i]*36,1365,34,48,1420.5f+i*36,537);
}
void phoneAssets() {
    bool wallpaper=tab==Wallpaper;
    if (!wallpaper && detail>=0 && size_t(detail)<arc.soundNames.size()) {
        phoneMusic(arc.soundNames[detail],pc.previewSeconds);
        return;
    }
    if (wallpaper && detail>=0 && detail < int(collection.pictures.size())) {
        stage.picture(arc,"wall/"+to_string(detail),layout::px(1360.5f),layout::px(217.5f),276,layout::px(476));
        return;
    }
    mailPaper();
    pcChip("phone",2656,143,414,45,1360.5f,217.5f);
    phoneWord(wallpaper?4:pc.sms?6:5,1409,220,300,white,36);
    int lines=wallpaper?6:12;
    int height=wallpaper?72:36;
    auto pageNumber=to_string(pc.mobileFirst/lines+1)+"/"+to_string((rows.size()+lines-1)/lines);
    if(wallpaper) pcText(PcText::latin(pageNumber),1708,228,27,60,white,true,false);
    for (int i=0;i<lines && pc.mobileFirst+i<int(rows.size());++i) {
        int y=260+height*i;
        u32 id=rows[pc.mobileFirst+i];
        if(pc.mobileFirst+i==pc.mobileFocus) phoneRect(1360,y,414,height,0xffffbb96);
        auto &names = wallpaper?arc.wallpaperNames:arc.soundNames;
        if (!wallpaper) {
            auto selected=pc.sms?pc.settings.smsTone():collection.tone;
            if (id==selected) pcChip("phone",id==Settings::silentTone?2494:2464,1015,24,29,1363.5f,y+4);
            if(id==Settings::silentTone) {
                phoneWord(23,1396,y+1,378,0xff000000,36);
                continue;
            }
        }
        if (id>=names.size()) continue;
        if (wallpaper) {
            phoneRect(1360,y+71,414,1,0xff808080);
            pcChip("pwcgthum",1+(id%12)*63,1+(id/12)*72,62,71,1374,y+1);
            if (collection.wallpaper==id) {
                phoneRect(1374,y+1,62,2,0xd0ff0000);
                phoneRect(1374,y+69,62,2,0xd0ff0000);
                phoneRect(1374,y+1,2,70,0xd0ff0000);
                phoneRect(1434,y+1,2,70,0xd0ff0000);
            }
        }
        phoneString(names[id],wallpaper?1450:1390,y+1,wallpaper?320:384,0xff000000,36);
    }
    if(pc.phonePopup==Pc::PickWallpaper || pc.phonePopup==Pc::PickTone)
        handsetPrompt(wallpaper?76:21,22,pc.phoneChoice);
}
string letterDate(const Letter &letter) const {
    u32 date=letter.date, time=letter.time;
    return PcText::latin(to_string(date/100)+"/"+two(date%100)+" "+two(time/100)+":"+two(time%100));
}
void phoneGlass() {
    pcChip("phone",616,631,414,370,1360.5f,169.5f);
}
void mailPaper(int selection=-1,bool address=false) {
    // The orange cursor is beneath the paper shadow. The address book
    // leaves a narrow black strip below its last usable line.
    int height=address?426:433;
    phoneRect(1360,261,414,height-1,white);
    if (selection>=0 && selection<12)
        phoneRect(1360,261+36*selection,414,min(36,height-1-36*selection),0xffffba94);
    pcChip("phone",2239,464,414,height,1360.5f,260);
}
void mailHeading(int word) {
    pcChip("phone",2656,97,414,44,1360,217);
    phoneWord(word,1409,220,348,white,36);
}
void displayInbox(const vector<u32> &messages, bool sent, int top, int selected, bool justReceived) {
    mailPaper(selected>=int(messages.size())?-1:selected-top);
    mailHeading(sent?1:0);
    if (messages.empty()) {
        phoneWord(2,1360,408,414,0xff000000,30,true);
        return;
    }
    auto counter=PcText::latin(to_string(top/12+1)+"/"+to_string((messages.size()+11)/12));
    pcText(counter,1696,228,27,78,white,true,false);
    for (int i=0;i<12 && i+top<int(messages.size());++i) {
        int pos=i+top;
        u32 id=messages[pos];
        if (id>=arc.mail.size()) continue;
        const auto &m=arc.mail[id];
        int y=260+i*36;
        int icon = sent || player.phone.has(id,4) ? 697 :
                   (justReceived && !pos) || unread(id) ? 619 : 658;
        pcChip("phone",icon,580,32,35,1363,y+3.5f);
        phoneString(PcText::latin(to_string(m.date/100)+"/"+two(m.date%100)),1414,y+1,96,0xff000000,36);
        int x=1504;
        if (m.attachment<arc.attachments.size()) {
            pcChip("phone",744,580,18,32,1515,y+3.5f);
            x+=36;
        }
        // The native list clips long addresses at the right edge.
        auto name=m.contact;
        int advance=0;
        for(size_t p=0;p+1<name.size();p+=2) {
            int id=((u8(name[p])&127)<<8)|u8(name[p+1]);
            advance+=PcText::phoneAdvance(id,36);
            if (advance>1774-x) {
                name.resize(p);
                break;
            }
        }
        phoneString(name,x,y+1,1774-x,0xff000000,36);
    }
}
void phoneMailbox() {
    displayInbox(rows, tab==Sent, pc.mobileFirst, pc.mobileFocus,false);
}
void scriptedInbox() {
    vector<u32> letters;
    for (auto it=player.phone.log.rbegin();it!=player.phone.log.rend();++it)
        if (*it<arc.mail.size() && arc.mail[*it].incoming()) letters.push_back(*it);
    auto pos=find(letters.begin(),letters.end(),currentPhone().letter);
    int row=pos==letters.end()?0:int(pos-letters.begin());
    displayInbox(letters,false,row/12*12,row,activeHold() && activeHold()->unread);
}
// Work[6813] addresses the whole twelve-row sheet. Date, sender and
// subject scroll with the message. Only the blue title stays pinned.
void phoneMail(const Letter &item, int scriptedRow=-1, bool draft=false) {
    phoneRect(1360,261,414,432,white);
    bool preview=draft || (scriptedRow<0 && composing>=0);
    mailHeading(preview?17:item.incoming()?40:39);
    auto lines=letterLayout(item);
    MailViewport view(preview,scriptedRow<0 ? pc.mailOffset : scriptedRow,int(lines.size()));
    if (!preview && !view.offset) {
        pcChip("phone",2239,1011,36,36,1360,259.5f);
        phoneString(letterDate(item),1414,261,300,0xff000000,36);
        if (item.attachment<arc.attachments.size())
            pcChip("phone",2395,1011,36,36,1738,259.5f);
    }
    int first=view.top(-2);
    if (first>=261) {
        pcChip("phone",item.incoming()?2278:2317,1011,36,36,1360,first-1.5f);
        phoneString(item.contact,1396,first,376,0xff000000,36);
    }
    if (first+36>=261) {
        pcChip("phone",2356,1011,36,36,1360,first+34.5f);
        phoneString(item.subject,1396,first+36,378,0xff000000,36);
        phoneRect(1360,first+71,414,1,0xff151515);
    }
    for (int i=view.start;i<view.end;++i)
        for (auto &p : lines[i]) {
            bool key = player.menu==Player::Menu::Reply && tab==Closed && !preview &&
                       p.key>=0 && size_t(p.key)<player.replies.size();
            int x=1360+p.left, y=view.top(i);
            bool selected=key && p.key==(fileIndex>=0?savedMailFocus:focus);
            constexpr u32 hyperlink=0xff0000ff;
            if (selected) phoneRect(x,y,p.width,36,hyperlink);
            u32 ink=key ? (selected?white:hyperlink) : 0xff000000;
            phoneString(p.text,x,y,414-p.left,ink,36);
            if (key) phoneUnderline(x,y+36,p.width,36,ink);
        }
    if (view.offset)
        pcChip("phone",2239,943,414,15,1360.5f,260);
    if (view.end<int(lines.size()))
        pcChip("phone",2239,959,414,15,1360.5f,678);
    // The paper's shadow also darkens the scroll indicators.
    pcChip("phone",2239,464,414,433,1360.5f,260);
    if (pc.phonePopup==Pc::ConfirmReply) handsetPrompt(10,attachment()?11:-1,pc.phoneChoice);
    else if (pc.phonePopup==Pc::ConfirmSend) handsetPrompt(54);
    else if (pc.phonePopup==Pc::Sending) mailNotice(pc.sendTime<1.f?14:12);
}
void phoneFileMenu(int label=11) {
    handsetPrompt(label);
}
void incomingPhone(bool call) {
    pcChip("phone",2656,284,414,476,1360,217);
    phoneWord(call?81:80,1370,278,394,white,30,true);
    int n = int(player.choices.size());
    pcChip("phone",2267,251,359,206,1387,357);
    for (int k=0;k<n;++k) {
        int y=396+k*36-(n-2)*18;
        bool on=k==focus;
        if (on) phoneRect(1390,y,353,36,mobileBlue);
        auto color=on?white:mobileInk;
        if (player.flag>=54 && k+1<n && size_t(player.choices[k].result)<arc.contacts.size()) {
            auto &[name,number]=arc.contacts[player.choices[k].result];
            phoneString(name.empty()?number:name,1397,y+3,339,color,27,true);
        } else if (k+1==n)
            phoneString(arc.words.get(77,true),1397,y+3,339,color,27,true);
        else phoneWord(call?16:player.flag==55?17:42,1397,y+3,339,color,27,true);
    }
    if (call && player.phone.caller<arc.contacts.size()) {
        auto &[name,number]=arc.contacts[player.phone.caller];
        phoneString(name,1367,581,400,white,31,true);
        phoneString(number,1367,622,400,white,26,true);
    }
}
void phoneTransfer(int message) {
    // Four evenly spaced lights run around a 12 by 6 box. PHONE.DDS
    // contains all eight intensities of one light, including the dark tile.
    int phase = int(fmod(pc.clock, 8.f) * 30) % 8;
    constexpr int source[]{501,518,534,551,567,584,600,617};
    for (int i=0;i<32;++i) {
        int x=i<12?i:i<16?11:i<28?27-i:0;
        int y=i<12?0:i<16?i-11:i<28?5:32-i;
        int level=(i+8-phase)%8;
        pcChip("phone",source[level],1349,16,16,1458+18*x,279+18*y);
    }
    phoneWord(message,1360,313,414,white,36,true);
}
void phoneNumber(const string &number,int x,int y) {
    for (size_t i=0;i+1<number.size() && i<22;i+=2) {
        int id=((u8(number[i])&127)<<8)|u8(number[i+1]);
        int digit=id==73 ? 10 : id==76 ? 11 : id==34 ? 12 : id-1;
        if (digit>=0 && digit<=12)
            pcChip("phone",502+digit*36,1365,34,48,x+int(i)*18,y);
    }
}
void outgoingCall(u32 contact) {
    phoneTransfer(15);
    if (contact>=arc.contacts.size()) return;
    const auto &[name,number]=arc.contacts[contact];
    phoneString(name.empty()?arc.mobileText[3]:name,1388,481.5f,370,white,36);
    phoneNumber(number,1369,534);
}
void mailNotice(int message) {
    pcChip("phone",2239,0,414,241,1360,330);
    if (int(fmod(pc.clock,1.f)*6)&1)
        pcChip("phone",2242,1339,86,66,1519,357);
    else
        pcChip("phone",2340,1339,78,66,1523,357);
    phoneWord(message,1360,442,414,0xffff0000,36,true);
}
void phoneDraft(const Letter &item) {
    // The same 36px grid, ink and margins are used for a typed script
    // reply and for a manual one. Keep the newest row in the viewport.
    auto h=mailPause();
    phoneMail(item,h && h->gate==34?pauseRow(*h):numeric_limits<int>::max(),true);
}
void scriptedPhoneScreen() {
    const auto &pose=currentPhone();
    u32 screen=pose.screen;
    auto hold=activeHold();
    u32 letter=hold && hold->letter<arc.mail.size()?hold->letter:player.shownLetter();
    if (screen == 99) return;
    phoneStatus();
    if (pose.incoming) {
        stage.picture(arc,"wall/"+to_string(collection.wallpaper),layout::px(1360),layout::px(217),
                      276,layout::px(476));
        mailNotice(9);
    } else if (screen==4)
        scriptedInbox();
    else if (screen==25)
        phoneTransfer(18);
    else if (screen==10)
        outgoingCall(player.phone.caller);
    else if (screen==11 || screen==12 || screen==23) {
        pcChip("phone",501,1290,279,58,1428,418.5f);
        if (screen==23 && !player.timerInput.empty())
            phoneNumber(PcText::latin(player.timerInput),1369+36*7,534);
    }
    else if (screen==1)
        phoneMenu(clamp(int(pose.menu),0,3));
    else if (screen==6 || screen==39)
        storyAddresses(screen==39);
    else if (screen==20)
        phoneOptions(true,false,clamp(int(pose.mailbox),0,1));
    else if ((screen==22 || screen==9 || screen==24) && pose.draft<arc.mail.size()) {
        phoneDraft(arc.mail[pose.draft]);
        if (screen!=22) mailNotice(screen==9?14:12);
    }
    else if (screen==3) {
        vector<u32> messages;
        for (auto it=player.phone.log.rbegin();it!=player.phone.log.rend();++it)
            if (*it<arc.mail.size() && !arc.mail[*it].incoming()) messages.push_back(*it);
        displayInbox(messages,true,0,0,false);
    }
    else if ((screen==19 || screen==5) && letter<arc.mail.size()) {
        phoneMail(arc.mail[letter],hold && hold->gate==33 ? pauseRow(*hold) : int(pose.row));
        if (screen==19) phoneFileMenu();
    } else {
        stage.picture(arc,"wall/"+to_string(collection.wallpaper),layout::px(1360),layout::px(217),
                      276,layout::px(476));
        if (screen==24 || screen==26 || screen==9)
            mailNotice(screen==24?12:screen==26?9:14);
    }
}
void mobileTimer() {
    // SC3 waits for keypad input with an empty message box. The number
    // is shown on the phone under Voice Only, aligned to the last digit.
    phoneBody();
    scriptedPhoneScreen();
    phoneNumber(PcText::latin(digits),1369+36*(11-int(digits.size())),534);
    phoneGlass();
    idleDialogue();
    pcChip("phone",1033,368,504,368,707.5f,342.5f);
    auto r=layout::phone[34+clamp(focus,0,11)];
    pcChip("phone",r.x+326,r.y+396,r.w,r.h,r.x+.5f,r.y);
}
void mailVideoScreen() {
    if (!stage.ready) return;
    if (videoLine<clearSignal) {
        closeupFrame();
        if (missingDecoder || !cinema.show(stage,arc.film(6),layerTime,true,true))
            label("无法播放影像，请检查影片与解码库",205,270,27,870,cyan,true);
    } else {
        stage.picture(arc,"bg/482");
    }
    if(videoLine==0) {
        // The free-phone video starts while the last message fades out.
        u32 fade=u32(clamp(255.f-pc.previewSeconds*60*16,0.f,255.f));
        if (fade && !player.text.empty())
            drawMessageText(pc.speaker,pc.body,(fade<<24)|0xffffff,false);
    } else {
        auto it=arc.story.find(184);
        if (it!=arc.story.end() && size_t(videoLine)<it->second.lines.size()) {
            auto [speaker,body]=PcText::split(it->second.lines[videoLine]);
            drawMessageText(speaker,body,white,false);
        }
    }
}
void phoneFlip(float progress) {
    // PHONE3 contains ten consecutive poses on the same canvas. The
    // phone rises from below in the artwork itself. Mirroring the cell
    // order closes the phone without reversing the dialogue animation.
    int frame=clamp(int(progress*10+.0001f),0,9);
    chip("phone3",frame%7*438,frame<7?0:758,438,758,
         layout::px(1245.85f),layout::px(frame<7?-2.f:-1.43f),
         layout::px(626.1f),layout::px(1082.9f));
}
void mobileScreen(bool underPhoto=false) {
    tell(OCHA_NOTICE_MODAL,"1");
    if (!stage.ready) return;
    sceneWithMovie(true);
    if (!underPhoto && pc.photoReturn<=0) {
        phoneCalendar();
        tipNotice();
    }
    if (phoneEvent() && player.menu == Player::Menu::Timer) {
        mobileTimer();
        return;
    }
    if (phoneEvent() && !pc.mobileRaised) {
        if (player.menu == Player::Menu::Letter || player.signal()) drawWords();
        if (player.signal()==46 && !player.handset.incoming) return;
        if (outgoingEvent()) {
            drawWords();
            return;
        }
        bool call=player.menu==Player::Menu::Phone && player.flag==47;
        int tick = int(pc.clock * 8) % 7;
        float x = 1746 + (pc.vibrationTime>0 ? 5.f*sinf(pc.clock*72.f) : 0);
        pcChip("data01",0,319+tick*48,48,48,x,63);
        if (!call) pcChip("phone",2242,1339,86,61,x-96,56);
        return;
    }
    if ((pc.phone!=Pc::Off || pc.mobileRaised) && pc.opening<1) {
        phoneFlip(pc.opening);
        drawWords();
        return;
    }
    phoneBody();
    phoneStatus();
    if (pc.phone==Pc::Home)
        phoneMenu(focus);
    else if (pc.phone==Pc::Standby || pc.phone==Pc::NewMail) {
        stage.picture(arc,"wall/"+to_string(collection.wallpaper),layout::px(1360),layout::px(217),
                      276,layout::px(476));
        if (pc.phone==Pc::NewMail) mailNotice(9);
    } else if (pc.phone==Pc::Contacts || pc.phone==Pc::ContactDetails)
        addressList(pc.address,pc.phone==Pc::ContactDetails);
    else if (pc.phone==Pc::SettingsPage || pc.phone==Pc::Vibrate || pc.phone==Pc::MailPage)
        phoneOptions(pc.phone==Pc::MailPage,pc.phone==Pc::Vibrate,focus);
    else if (const auto *letter=mobileLetter())
        phoneMail(*letter);
    else if (tab==Inbox || tab==Sent)
        phoneMailbox();
    else if (tab==Wallpaper || tab==Ringtone)
        phoneAssets();
    else if (pc.phone==Pc::PreparedMail || outgoingEvent()) {
        if (player.handset.draft<arc.mail.size()) phoneDraft(arc.mail[player.handset.draft]);
        else phoneMenuBackground();
        handsetPrompt(pc.phone==Pc::PreparedMail || player.flag==55?17:16);
    } else if (phoneEvent())
        incomingPhone(player.menu==Player::Menu::Phone && player.flag==47);
    if (pc.phonePopup==Pc::OpenAttachment) phoneFileMenu();
    if (pc.phonePopup==Pc::DialContact) {
        auto options=addressActions();
        if (!options.empty()) handsetPrompt(options[0].flag==54?16:17,
            options.size()>1?(options[1].flag==54?16:17):-1,pc.phoneChoice);
    }
    phoneGlass();
    if (underPhoto) return;
    if (pc.photoReturn>0 && pc.photo>=0) {
        photoOverlay(32-pc.photoReturn,true);
        return;
    }
    // Opening the free phone only hides the advance gear and the two
    // fast-mode buttons. The underlying text stays above the keypad.
    if(pc.videoReturn>0) {
        u32 dim=u32(255.f*clamp(pc.videoReturn/12.f,0.f,1.f));
        u32 tint=(dim<<24)|0xffffff;
        pcChip("phone2",0,0,1920,1080,0,0,tint);
        pcChip("phone2",1,1081,829,71,545.5f,0,tint);
        drawMessageText(pc.speaker,pc.body,((255-dim)<<24)|0xffffff,false);
    } else drawWords();
    phoneToastBox();
}
void phoneToastBox() {
    if (pc.mobileToast>=0 && pc.toastTime>0) {
        pcChip("phone",2267,251,359,206,1387.5f,386.5f);
        phoneWord(pc.mobileToast,1404,411,331,0xff000000,30);
    }
}
