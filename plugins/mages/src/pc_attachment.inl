// Mail attachments share the phone's LCD and physical keys. All hit
// regions use the same 1920x1080 coordinates as the PC artwork.
int savedMailFocus=0;
bool fileMenu=false;
bool canUseFile(const Attachment &a) const {
    return size_t(fileIndex)<a.count() && (!a.tones.empty() ||
        (size_t(fileIndex)<a.wallpaper.size() && a.wallpaper[size_t(fileIndex)]<
        min(collection.pictures.size(),arc.wallpaperNames.size())));
}
void fileButtons(vector<Button> &out) const {
    auto item=attachment();
    out.clear();
    if (!item || size_t(fileIndex)>=item->count()) return;
    auto hit=[&](int cmd,const char *name,layout::Box r){
        out.push_back(Pc::region(cmd,name,r));
    };
    if (videoLine==0) {
        hit(BackToMail,"返回邮件",{0,0,1920,1080});
        return;
    }
    if (videoLine>0) {
        hit(MoreText,videoLine==lastVideoLine?"结束":"下一句",{225,743,1468,337});
        if (videoLine>firstVideoLine) hit(PrevText,"上一句",{0,743,225,337});
        hit(Replay,"重听",{1693,743,227,337});
        hit(BackToMail,"返回邮件",{0,0,250,200});
        return;
    }
    bool tone=!item->tones.empty();
    if (fileMenu) {
        hit(UseFile,tone?"设为来电铃声":"设为壁纸",tone?layout::Box{1387,386,359,206}:
                                                          layout::Box{600,396,718,412});
        hit(Pc::PhoneReturn,"取消",{0,0,1920,1080});
        return;
    }
    if (fileIndex>0) hit(PrevFile,"上个附件",tone?layout::Box{1348,772,146,120}:layout::Box{0,71,545,934});
    if (fileIndex+1<int(item->count()))
        hit(NextFile,"下个附件",tone?layout::Box{1497,772,146,120}:layout::Box{1373,71,547,934});
    if (canUseFile(*item))
        hit(Pc::PhoneApply,"设置",tone?layout::Box{1360,217,414,476}:layout::Box{545,71,828,934});
    if (sheet) hit(PrevText,"上一页",{545,71,828,195});
    if (sheet+1<int(pages.size())) hit(MoreText,"下一页",{545,266,828,739});
    hit(BackToMail,"返回邮件",tone?layout::Box{1650,771,151,128}:layout::Box{0,1005,1920,75});
}
void enlargedPhoto(u32 image,u32 tint) {
    pcChip("phone2",0,0,1920,1080,0,0,tint);
    pcChip("phone2",1,1081,829,71,545.5f,0,tint);
    // The enlarged image rests on the 364,47 pixel grid at 720p.
    auto t=stage.texture(arc,"attachment/"+to_string(image));
    if (t.id) stage.drawQuad(t.id,layout::px(546),layout::px(70.5f),layout::px(828),
                             layout::px(936),tint,false);
}
void photoOverlay(float ticks,bool leaving) {
    float time=clamp(floorf(ticks+.001f),0.f,32.f);
    u32 opacity=u32(clamp((leaving?16-time:time)*16,0.f,255.f));
    if (opacity) {
        u32 tint=(opacity<<24)|0xffffff;
        enlargedPhoto(pc.photo,tint);
    }
    if (opacity<255) phoneCalendar(((255-opacity)<<24)|0xffffff);
    tipNotice();
    u32 ink=u32(clamp(leaving?8*(time-1):255-8*time,0.f,255.f));
    if (ink && !pc.body.empty())drawMessageText(pc.speaker,pc.body,(ink<<24)|0xffffff,false);
}
void attachmentScreen() {
    auto item=attachment();
    tell(OCHA_NOTICE_MODAL,"1");
    if (!stage.ready || !item || size_t(fileIndex)>=item->count()) return;
    if (videoLine>=0) {
        mailVideoScreen();
        return;
    }
    if (!item->articles.empty()) {
        boardScreen();
        return;
    }
    if (!item->tones.empty() && item->tones[fileIndex]<arc.soundNames.size()) {
        sceneWithMovie(true);
        phoneCalendar();
        phoneBody();
        phoneStatus();
        phoneMusic(arc.soundNames[item->tones[fileIndex]],pc.previewSeconds);
        if (fileMenu) handsetPrompt(22);
        else if (pc.toastTime>0) phoneToastBox();
        phoneGlass();
        drawWords();
        return;
    }
    if (item->images.empty()) return;
    if (pc.previewSeconds<16.f/60) mobileScreen(true);
    photoOverlay(pc.previewSeconds*60,false);
    if (fileMenu || pc.toastTime>0) {
        chip("phone",2267,251,359,206,layout::px(600),layout::px(396),layout::px(718),layout::px(412));
        if (fileMenu) chip("phone",2436,1018,18,24,layout::px(634),layout::px(430),24,32);
        int label=fileMenu?22:pc.mobileToast;
        if (size_t(label)<arc.mobileText.size())
            pcText(arc.mobileText[label],690,424,60,596,fileMenu?0xffff0000:0xff000000,false,false);
    }
}
bool fileAction(int cmd) {
    auto item=attachment();
    if (!item || size_t(fileIndex)>=item->count()) {
        backToMail();
        return true;
    }
    bool back=cmd==OCHA_ACT_BACK || cmd==Pc::PhoneReturn || cmd==Pc::Handset;
    if (fileMenu && cmd!=BackToMail) {
        if (back) fileMenu=false;
        else if (cmd==OCHA_ACT_CONFIRM || cmd==UseFile) {
            fileMenu=false;
            cmd=UseFile;
        }
        if (cmd!=UseFile) return true;
    }
    if (back || cmd==BackToMail) {
        backToMail();
        return true;
    }
    if (videoLine>=0) {
        if (videoLine==0) {
            if (cmd==OCHA_ACT_CONFIRM) backToMail();
        } else if (cmd==OCHA_ACT_CONFIRM || cmd==MoreText || cmd==OCHA_ACT_RIGHT) {
            if (videoLine==lastVideoLine) backToMail();
            else showVideoLine(videoLine+1);
        } else if (cmd==PrevText || cmd==OCHA_ACT_LEFT)
            showVideoLine(max(firstVideoLine,videoLine-1));
        else if (cmd==Replay) showVideoLine(videoLine);
        return true;
    }
    // Photos are a sequence on PC. Enter advances to the next photo
    // and returns to the mail after the final one. The two explicit
    // touch targets remain available to navigate in either direction.
    if (!item->images.empty()) {
        if (cmd==OCHA_ACT_LEFT || cmd==OCHA_ACT_RIGHT) return true;
        if (cmd==OCHA_ACT_CONFIRM) {
            if (fileIndex+1<int(item->images.size())) viewFile(fileIndex+1);
            else backToMail();
            return true;
        }
    }
    if (cmd==PrevFile || cmd==NextFile || cmd==OCHA_ACT_LEFT || cmd==OCHA_ACT_RIGHT) {
        viewFile(fileIndex+((cmd==PrevFile || cmd==OCHA_ACT_LEFT)?-1:1));
        return true;
    }
    if (!item->articles.empty()) {
        if (cmd==OCHA_ACT_CONFIRM && sheet+1>=int(pages.size())) {
            if (fileIndex+1<int(item->count())) viewFile(fileIndex+1);
            else backToMail();
            return true;
        }
        int delta=cmd==OCHA_ACT_UP?-1:cmd==OCHA_ACT_DOWN?1:
            cmd==PrevText || cmd==Pc::PageEarlier?-boardLines(boardId):
            cmd==OCHA_ACT_CONFIRM || cmd==MoreText || cmd==Pc::PageLater?boardLines(boardId):0;
        sheet=clamp(sheet+delta,0,max(0,int(pages.size())-1));
        return true;
    }
    if (cmd==OCHA_ACT_CONFIRM || cmd==Pc::PhoneApply) {
        if (canUseFile(*item)) fileMenu=true;
        else backToMail();
    } else if (cmd==UseFile && canUseFile(*item)) {
        if (!item->images.empty()) {
            u32 wall=item->wallpaper[fileIndex];
            if (collection.wallpaper!=wall) records.give(28);
            collection.wallpaper=wall;
            collection.pictures[wall]=1;
            phoneToast(75);
        } else if (!item->tones.empty()) {
            u32 tone=item->tones[fileIndex];
            if (tone>=collection.tones.size()) return true;
            if (collection.tone!=tone) records.give(29);
            collection.tone=tone;
            collection.tones[tone]=1;
            phoneToast(34);
        }
        syncRecords();
        saveCollection();
    }
    return true;
}
