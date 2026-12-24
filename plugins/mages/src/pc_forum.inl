// _ATCH keeps one authored row per entry. Script labels 194..203 and
// 206..209 point to the first visible row at each scroll stop.
u32 boardId=UINT32_MAX;
vector<int> postPages;
bool scrolling=false;
float postOffset=0;
static constexpr int postStride=30;
static int boardLines(u32 id) { return id>=23?25:30; }
void resetScroll() {
    scrolling=false;
    postOffset=0;
}
bool inForum() const {
    return !hidden && panel==Panel::None && fileIndex<0 &&
           ((tab==Forum && detail>=0) || (tab==Closed && !atTitle && player.menu==Player::Menu::Forum));
}
bool forumPanel() const {
    return inForum() || (tab==Forum && !hidden && panel==Panel::None && fileIndex<0);
}
void forumPages(u32 id) {
    boardId=id;
    resetScroll();
    sheet=0;
    pages.clear();
    postPages.clear();
    if (id>=arc.threads.size()) return;
    const auto &lines=arc.threads[id];
    int limit=max(0,int(lines.size())-boardLines(id));
    if (auto it=arc.forumStops.find(id);it!=arc.forumStops.end()) {
        // Titor's first article deliberately leaves a blank line at
        // the bottom. The authored last stop (46) wins over 70-25.
        if (id>=23 && !it->second.empty() && it->second.back()<lines.size())
            limit=int(it->second.back());
        for (unsigned row:it->second)
            if (row<=unsigned(limit)) postPages.push_back(int(row));
    }
    if (postPages.empty() || postPages.front()!=0) postPages.insert(postPages.begin(),0);
    if (postPages.back()<limit) postPages.push_back(limit);
    // One entry per legal scroll position. All consumers use the same
    // sheet index for arrows, the script's stops and continuous scrolling.
    for (int row=0;row<=limit;++row)
        pages.push_back(lines.empty()?string{}:lines[row]);
}
// MACROSYS2 172/173 move one row, then wait four ticks before
// sampling the same key again. 175..178 walk to the next script stop
// at one row per tick. Preserve the outgoing sheet during a dissolve.
struct ForumMotion {
    int target=-1, key=0, oldRow=0;
    float ticks=0, repeat=0, fade=0, opening=0;
    u32 closingId=UINT32_MAX;
    u32 oldId=UINT32_MAX;
    bool changing() const {return oldId!=UINT32_MAX;}
} postMove;
bool storyBoard() const {return tab==Closed && inForum();}
bool forumKey(ocha_event e) {
    if (e->action!=OCHA_ACT_UP && e->action!=OCHA_ACT_DOWN) return false;
    if (e->phase==OCHA_PHASE_UP || e->phase==OCHA_PHASE_CANCEL) {
        if (e->action!=postMove.key) return false;
        postMove.key=0;
        return true;
    }
    if (!storyBoard()) return false;
    if (e->phase==OCHA_PHASE_DOWN && e->action!=postMove.key) {
        postMove.key=e->action;
        postMove.repeat=0;
        action(e->action);
    }
    return true;
}
void leavePost() {
    const u32 old=boardId;
    const int row=sheet;
    if (pc.force) automatic=2;
    next(0);
    if ((player.transition.closeBoard ||
         (old>=23 && !storyBoard() && player.transition.cover)) && entering()) {
        postMove.closingId=old;
        postMove.oldRow=row;
    }
    if (storyBoard() && stage.ready && !pc.force && player.transition.total() &&
        (player.transition.cover || player.transition.reveal)) {
        postMove.oldId=old;
        postMove.oldRow=row;
        postMove.fade=0;
    }
}
void tickForum(float dt) {
    if (!storyBoard() || inBackground || !isfinite(dt)) return;
    float ticks=clamp(dt,0.f,.25f)*60;
    if (postMove.opening>0) {
        postMove.opening=pc.force?0:max(0.f,postMove.opening-ticks);
        if(postMove.opening>0) return;
    }
    if (postMove.changing()) {
        postMove.fade+=ticks;
        if (!pc.force && postMove.fade<player.transition.cover+player.transition.reveal) return;
        postMove.oldId=UINT32_MAX;
    }
    if (pc.force || postMove.target>sheet) {
        postMove.ticks+=ticks;
        while(postMove.ticks+.001f>=1) {
            postMove.ticks=max(0.f,postMove.ticks-1);
            if (sheet+1>=int(pages.size())) {
                if (pc.force) leavePost();
                return;
            }
            ++sheet;
            postTips();
            if (!pc.force && sheet>=postMove.target) {
                postMove.target=-1;
                break;
            }
        }
    } else if (postMove.key) {
        postMove.repeat+=ticks;
        while (postMove.repeat+.001f>=5) {
            postMove.repeat-=5;
            action(postMove.key);
        }
    }
}
void tickPost(float dt) {
    if (!scrolling || inBackground || !inForum() || !isfinite(dt)) return;
    postOffset+=clamp(dt,0.f,.25f)*(12+3*min(4u,u32(saves.speed)));
    while (postOffset>=postStride && sheet+1<int(pages.size())) {
        ++sheet;
        postOffset-=postStride;
        postTips();
    }
    if (sheet+1>=int(pages.size())) resetScroll();
}
void postTips() {
    if (tab!=Closed || player.menu!=Player::Menu::Forum) return;
    auto it=arc.forumTips.find(player.flag?player.flag:boardId);
    if (it==arc.forumTips.end()) return;
    // The table describes scroll offsets, not row numbers within
    // the page. TIP 65 appears as the top row crosses offset 18.
    bool changed=false;
    for (auto [row,id]:it->second) {
        if (row>unsigned(sheet) || id>=collection.tips.size()) continue;
        player.unlocked.insert(id);
        if (collection.tips[id]) continue;
        collection.tips[id]=1;
        pc.recentTips.push_back(id);
        if (pc.settings.tips) pc.enqueueNotice(id);
        changed=true;
    }
    if (changed && host) saveCollection();
}
int threadFirst() const {
    return clamp(focus-11,0,max(0,int(rows.size())-12));
}
bool forumAction(int cmd) {
    bool back=cmd==OCHA_ACT_BACK || cmd==Pc::PhoneReturn || cmd==ReturnList;
    if (tab==Forum && detail<0) {
        int count=int(rows.size());
        if (cmd==Pc::Handset || cmd==Leave) list(Closed);
        else if (back || !count) {
            list(Closed);
            openPhone(Pc::Home,2);
        } else if (cmd==OCHA_ACT_UP || cmd==OCHA_ACT_DOWN ||
                   cmd==OCHA_ACT_LEFT || cmd==OCHA_ACT_RIGHT || cmd==Prev || cmd==More) {
            int delta=cmd==OCHA_ACT_UP?-1:cmd==OCHA_ACT_DOWN?1:
                      cmd==OCHA_ACT_LEFT || cmd==Prev?-12:12;
            focus=(focus+delta%count+count)%count;
        } else {
            if (cmd>=Pc::DeviceRow && cmd<Pc::DeviceRow+12) {
                focus=threadFirst()+cmd-Pc::DeviceRow;
                cmd=OCHA_ACT_CONFIRM;
            }
            if (cmd==OCHA_ACT_CONFIRM && unsigned(focus)<rows.size()) select(rows[focus]);
        }
        return true;
    }
    // The story loop consumes Left, Right and Backspace without
    // leaving the thread. The touch margins still provide direct jumps.
    if (storyBoard() && (cmd==OCHA_ACT_LEFT || cmd==OCHA_ACT_RIGHT || cmd==OCHA_ACT_BACK))
        return true;
    if (postMove.changing() || postMove.target>=0 || postMove.opening>0) return true;
    if (cmd==ScrollPosts) {
        scrolling=!scrolling && sheet+1<int(pages.size());
        return true;
    }
    if (cmd==Pc::Handset && tab==Forum) {
        list(Closed);
        return true;
    }
    if (back || cmd==Leave || (cmd==OCHA_ACT_CONFIRM && sheet+1>=int(pages.size()))) {
        if (tab==Closed) leavePost();
        else {
            int previous=focus;
            list(Forum);
            focus=clamp(previous,0,max(0,int(rows.size())-1));
        }
        return true;
    }
    if (cmd==Option && tab==Closed) {
        next(0);
        return true;
    }
    resetScroll();
    if (cmd==OCHA_ACT_UP || cmd==PrevText) sheet=max(0,sheet-1);
    else if (cmd==OCHA_ACT_DOWN || cmd==MoreText)
        sheet=clamp(sheet+1,0,max(0,int(pages.size())-1));
    else if (cmd==PrevPost || cmd==OCHA_ACT_LEFT || cmd==Pc::PageEarlier) {
        auto it=lower_bound(postPages.begin(),postPages.end(),sheet);
        if (it!=postPages.begin()) sheet=*prev(it);
    } else if (cmd==NextPost || cmd==OCHA_ACT_RIGHT || cmd==OCHA_ACT_CONFIRM || cmd==Pc::PageLater) {
        auto it=upper_bound(postPages.begin(),postPages.end(),sheet);
        if (it!=postPages.end()) {
            if (cmd==OCHA_ACT_CONFIRM && storyBoard() && stage.ready) {
                postMove.target=*it;
                postMove.ticks=0;
                postMove.key=0;
                return true;
            }
            sheet=*it;
        }
    }
    postTips();
    return true;
}
void forumButtons(vector<Button> &b) const {
    b.clear();
    auto hit=[&](int cmd,string label,layout::Box box){
        b.push_back(Pc::region(cmd,std::move(label),box));
    };
    if (tab==Forum && detail<0) {
        int start=threadFirst();
        for (int i=0;i<12 && i+start<int(rows.size());++i)
            hit(Pc::DeviceRow+i,"帖子 "+to_string(start+i+1),layout::phone[12+i]);
        if (start) hit(Prev,"向上",{1360,217,207,43});
        if (start+12<int(rows.size())) hit(More,"向下",{1567,217,207,43});
        hit(Pc::PhoneReturn,"返回",{1650,771,151,128});
        hit(OCHA_ACT_CONFIRM,"确认",{1450,902,231,160});
        return;
    }
    bool browser=boardId>=23;
    int x=browser?340:545,w=browser?1215:828,y=browser?235:71,h=browser?754:934;
    if (sheet) {
        hit(PrevText,"上一行",{x,y,w,94});
        hit(PrevPost,"上一帖",{0,y,x,h});
    }
    if (sheet+1<int(pages.size())) {
        hit(MoreText,"下一行",{x,y+h-94,w,94});
        hit(NextPost,"下一帖",{x+w,y,1920-x-w,h});
        hit(ScrollPosts,scrolling?"暂停滚动":"自动滚动",{x,0,w,y});
    }
    hit(OCHA_ACT_CONFIRM,sheet+1<int(pages.size())?"下一帖":tab==Closed?"继续剧情":"返回列表",
        {x,y+94,w,h-188});
    hit(Pc::PhoneReturn,tab==Closed?"关闭帖子":"返回列表",{0,1005,1920,75});
}
void drawBoardLine(u32 id,int row,int x,int y,int width,u32 tint) {
    const auto &line=arc.threads[id][row];
    if (line.empty()) return;
    int start=0,ink=0;
    auto segment=[&](int end){
        end=clamp(end,start,int(line.size()));
        if (end<=start || width<=0) return;
        u32 color=ink==32?0xff0000ff:ink>=10 && ink<20?
            0xff000000|layout::textColors[ink][1]:0xff000000;
        color&=tint;
        string run=line.substr(start,end-start);
        int length=0;
        for (size_t i=0;i+1<run.size();i+=2) {
            unsigned glyph=((u8(run[i])&127)<<8)|u8(run[i+1]);
            length+=PcText::phoneAdvance(glyph,30);
        }
        int visible=min(width,length);
        phoneString(run,x,y,visible,color,30);
        if (ink==32) phoneUnderline(x,y+30,visible,30,color);
        x+=visible;
        width-=visible;
        start=end;
    };
    if (id<arc.threadInk.size() && size_t(row)<arc.threadInk[id].size())
        for (auto &change:arc.threadInk[id][row]) {
            segment(int(change.offset));
            ink=int(change.index);
        }
    segment(int(line.size()));
}
void threadPicker() {
    sceneWithMovie(true);
    phoneCalendar();
    phoneBody();
    phoneStatus();
    mailPaper();
    pcChip("phone",2656,190,414,44,1360.5f,217.5f);
    phoneString(PcText::latin("@channel"),1409,220,348,white,36);
    int start=threadFirst();
    for (int i=0;i<12 && i+start<int(rows.size());++i) {
        u32 id=rows[start+i];
        if (id>=arc.threads.size() || arc.threads[id].empty()) continue;
        int y=260+i*36;
        if (focus==start+i) phoneRect(1360,y,414,36,0xffffb993);
        auto title=arc.threads[id].front();
        int width=0;
        for(size_t j=0;j+1<title.size();j+=2) {
            width+=PcText::phoneAdvance(((u8(title[j])&127)<<8)|u8(title[j+1]),30);
            if (width>406) { title.resize(j);break; }
        }
        phoneString(title,1363,y+3,408,0xff000000,30);
    }
    phoneGlass();
    drawWords();
}
void boardScreen() {
    tell(OCHA_NOTICE_MODAL,"1");
    if (!stage.ready) return;
    if (tab==Forum && detail<0) {
        threadPicker();
        return;
    }
    auto &transition=player.transition;
    bool outgoing=postMove.changing() && postMove.fade<transition.cover;
    u32 id=outgoing?postMove.oldId:boardId;
    if (id>=arc.threads.size()) return;
    int row=outgoing?postMove.oldRow:sheet;
    u32 alpha=255;
    if (postMove.opening>0 && transition.openBoard) {
        if (id>=23) {
            // All article primitives are below the outgoing website.
            // The calendar and the old message box first dissolve at
            // separate speeds, leaving the pending TIPS on top.
            int duration=int(transition.openBoard);
            int left=int(ceilf(postMove.opening-.001f));
            if (left>=duration) {
                stage.compose(arc,player,previous,previous,previous.duration(),u64(previousTime));
                int gone=clamp(16+duration-left,0,16);
                if (gone<8)
                    phoneCalendar((u32(min(255,256-gone*32))<<24)|0xffffff,true);
                if (gone<16)
                    idleDialogue((u32(min(255,256-gone*16))<<24)|0xffffff);
                tipNotice();
                return;
            }
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
            if (stage.captureScene(arc,player,previous,u64(previousTime))) {
                drawBoard(id,row,255);
                u32 cover=u32(left*256/duration);
                stage.drawQuad(stage.snapshot,0,0,1280,720,(cover<<24)|0xffffff,false,0,true);
                tipNotice();
                return;
            }
#endif
        } else {
            alpha=u32(clamp(256.f*(1-postMove.opening/transition.openBoard),0.f,255.f));
            stage.compose(arc,player,player.scene,previous,player.scene.duration(),u64(elapsed));
        }
    }
    drawBoard(id,row,alpha);
    if(tab!=Closed) return;
    if (postMove.changing()) {
        int tick=int(postMove.fade);
        int a=outgoing?tick*256/int(max(transition.cover,1u)):
            256-(tick-int(transition.cover))*256/int(max(transition.reveal,1u));
        stage.drawColorRect(0,0,1280,720,(u32(clamp(a,0,255))<<24)|(transition.color&0xffffff));
    } else if (!postMove.opening) {
        waitingGear();
    }
    tipNotice();
}
// Work[6834] applies to each primitive. A single translucent image
// would incorrectly brighten the white panel and its black lettering.
void drawBoard(u32 id,int row,u32 alpha) {
    if (id>=arc.threads.size() || !alpha) return;
    u32 tint=(min(alpha,255u)<<24)|0xffffff;
    bool browser=id>=23;
    if (browser)
        stage.picture(arc,"bg/477");
    else {
        pcChip("phone2",0,0,1920,1080,0,0,tint);
        pcChip("phone2",1,1081,829,71,545.5f,0,tint);
        phoneRect(546,71,828,936,tint);
    }
    // The handset uses a 30-unit baseline grid starting at y=72.
    // The two arrows cover part of the text at either end of the screen.
    int x=browser?340:546,y=browser?237:72,width=browser?1215:828,lines=boardLines(id);
    int pad=browser?8:1;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    glEnable(GL_SCISSOR_TEST);
    int top=browser?y:71,height=browser?lines*postStride:936;
    glScissor(int(x*stage.surfaceW/1920),int((1080-top-height)*stage.surfaceH/1080),
              int(width*stage.surfaceW/1920),int(height*stage.surfaceH/1080));
#endif
    for (int i=0;i<lines+(!browser || postOffset>0);++i)
        if (unsigned(row+i)<arc.threads[id].size())
            drawBoardLine(id,row+i,x+pad,y+i*postStride-int(postOffset),width-2*pad,tint);
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    glDisable(GL_SCISSOR_TEST);
#endif
    if (!browser) {
        if (row) pcChip("phone2",2,1228,828,24,546,69.5f,tint);
        // The down bar is visible on the first row while the next
        // page is being revealed. A short page loses it once settled.
        bool arriving=postMove.changing() && postMove.fade>=player.transition.cover;
        if (row+lines<int(arc.threads[id].size()) || (arriving && !row))
            pcChip("phone2",2,1254,828,24,546,982,tint);
    }
}
