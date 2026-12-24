#pragma once
#include "display.hpp"
#include "mixer.hpp"
#include "progress.hpp"

namespace supernekox {
struct Runtime: Reader<Player,Program,Runtime,Progress,Mixer,Display> {
    using Base=Reader<Player,Program,Runtime,Progress,Mixer,Display>;
    Runtime():Base("supernekox") {}
    bool audioError=false,slotsWritable=false,writeError=false;
    double partial=0;
    u32 lastCycles=0;
    SlotBank initial;
    bool originError=false;
    bool freezeStart(){
        if(player.mark.origin!=Position::current)return true;
        if(!initial.size()){
            player.mark.origin=0;
            return true;
        }
        array<bool,SlotBank::origins+1> used{};
        auto protect=[&](const Position &slot){
            if(slot.page && slot.origin<used.size())used[slot.origin]=true;
        };
        protect(saves.quick);
        protect(saves.latest);
        for(auto &m:saves.slots)protect(m);
        for(u32 i=1;i<=SlotBank::origins;++i){
            if(used[i])continue;
            u32 sum=0;
            if(!initial.freeze(ocha_save_dir(host),arc.fingerprint,i,sum))return false;
            player.mark.origin=i;
            player.mark.originSum=sum;
            return true;
        }
        return false;
    }
    bool prepareBookmark(){
        if(saves.locked || (arc.interactive && !slotsWritable))return false;
        if(arc.interactive && !freezeStart()){
            if(!originError)message("Super NekoX 无法保存本次启动状态");
            originError=true;
            return false;
        }
        originError=false;
        return true;
    }
    void startScript() {
        player={};
        initial=arc.slots;
        player.begin(arc);
        originError=false;
        history.clear();
        sound.reset();
        audioError=atTitle=false;
        partial=elapsed=previousTime=0;
        lastCycles=0;
        show(Panel::None);
        next();
    }
    int onStart(ocha_session env,ocha_event event) {
        arc.output=env;
        int result=Base::onStart(env,event);
        if(!result && saves.locked)message("Super NekoX 书签文件无效或版本不符，已禁止覆盖");
        if(!result && arc.interactive) {
            arc.checkpoint.reset();
            slotsWritable=arc.slots.load(ocha_save_dir(host),arc.fingerprint);
            writeError=false;
            startScript();
            if(!slotsWritable)message("Super NekoX 存档文件无效或版本不符，已禁止覆盖");
        }
        return result;
    }
    int onPause(ocha_session env,ocha_event event) {
        syncSlots(true);
        shiftLeft=shiftRight=false;
        return Base::onPause(env,event);
    }
    bool keepHistory()const {return !player.repeated;}
    bool transientPage()const {return player.transient();}
    bool native()const {return arc.interactive && !atTitle && panel==Panel::None;}
    void syncSlots(bool retry=false) {
        if(!arc.interactive || !player.saves.dirty)return;
        if(slotsWritable && (!writeError || retry)){
            if(!player.saves.commit(ocha_save_dir(host),arc.fingerprint)){
                if(!writeError)message("Super NekoX 存档写入失败");
                writeError=true;
            }else writeError=false;
        }
        // Retain unsaved changes in memory. Retry on a stable page or pause.
        arc.slots=player.saves;
    }
    void onPage() { if(writeError)syncSlots(true); }
    void playPageAudio() {
        syncSlots();
        if(player.cycles<=lastCycles) sound.reset();
        lastCycles=player.cycles;
        if(!sound.apply(player.sound,player.clock,player.levels) && !audioError) {
            audioError=true;
            message("Super NekoX 音轨无法解码");
        }
    }
    bool customFrame(float dt,bool &playing) {
        if(!native() || inBackground)return false;
        partial += 1000. * dt;
        unsigned budget=unsigned(partial);
        partial-=budget;
        for(int i=0;i<128 && native() && player.delay>0;++i) {
            unsigned spend=min(budget,unsigned(player.delay));
            if(automatic==2)spend=unsigned(player.delay);
            player.advance(spend);
            budget-=min(budget,spend);
            if(player.delay>0)break;
            next();
        }
        if(!native())return false;
        if(!player.delay)player.clock+=budget;
        if(player.scene.fadeMs>0)
            fade=1.f-float(player.delay)/player.scene.fadeMs;
        playing=player.delay>0;
        for(auto &[id,a]:player.animations)
            if(a.at(player.clock))playing=true;
        for(auto &b:player.sound.buses)
            if(b.clip && player.clock-b.fadeStart<b.fadeMs)playing=true;
        if(!sound.apply(player.sound,player.clock,player.levels) && !audioError){
            audioError=true;
            message("Super NekoX 音轨无法解码");
        }
        return false;
    }
    bool customScreen() {
        if(!native())return false;
        stage.scene(arc,player,previous,fade,u64(elapsed),u64(previousTime),hidden);
        return true;
    }
    bool drawHotspot(const Button &b,bool selected) {
        if(!native() || b.command<Option)return false;
        auto i=size_t(b.command-Option);
        if(i>=player.choices.size())return false;
        stage.choice(arc,player,player.choices[i],selected);
        return true;
    }
    void extraButtons(vector<Button> &items)const {
        if(!native() || hidden)return;
        // Leave the original viewport free of host controls. Put the
        // optional reader controls in the side border when there is room.
        if(player.originX()<120 || player.transient() || !player.choices.empty()){
            erase_if(items,[](const Button &b){return b.command<Option;});
            return;
        }
        unsigned i=0;
        for(auto &b:items) {
            b.x=6;b.w=player.originX()-12;
            b.y=65.f+(i++)*74;b.h=54;
        }
    }
    int inputWindow()const {
        if(!player.inputWait || player.pollWait)return 0;
        auto order=player.stack();
        for(auto it=order.rbegin();it!=order.rend();++it) {
            auto &w=player.windows.at(*it);
            if(player.regions.contains(w.attr(12,-1)))return *it;
        }
        return 0;
    }
    bool extraAction(int cmd) {
        if(!arc.interactive)return false;
        if(atTitle && panel==Panel::None && (cmd==NewGame || (cmd==OCHA_ACT_CONFIRM && !focus))){
            startScript();
            return true;
        }
        if(!native())return false;
        if(player.keyboardWait && !hidden && !automatic) {
            switch(cmd) {
            case OCHA_ACT_BACK: sendKey(27);return true;
            case OCHA_ACT_CONFIRM:sendKey(13);return true;
            case OCHA_ACT_LEFT:sendKey(29);return true;
            case OCHA_ACT_RIGHT:sendKey(28);return true;
            }
        }
        if(cmd==OCHA_ACT_CONFIRM && !hidden && !automatic && player.dialog && player.delay) {
            player.buttons=1;
            return true;
        }
        if(cmd==OCHA_ACT_BACK && !hidden && !automatic) {
            if(!player.choices.empty() && player.cancel!=0xffff) {
                next(255);
                return true;
            }
            if(player.transient() && inputWindow() && player.signal(inputWindow(),0,255)) {
                next();return true;
            }
        }
        if(cmd==OCHA_ACT_QSAVE || cmd==OCHA_ACT_SAVE) {
            if(player.transient()) {
                message("请在台词或选项处保存");
                return true;
            }
            if(!prepareBookmark()){
                message("Super NekoX 当前书签不可写");
                return true;
            }
            // Keep a single in-session snapshot. All image and sound
            // payloads remain shared until the script modifies a canvas.
            arc.checkpoint=make_shared<const Player>(player);
        }
        if(cmd==OCHA_ACT_QLOAD || cmd==Resume)sound.reset();
        return false;
    }
    void sendKey(int key) {
        if(player.signal(inputWindow(),key))next();
        else message("Super NekoX 输入记录超出容量");
    }
    bool shiftLeft=false,shiftRight=false;
    static int editCode(string_view code,bool shift){
        if(code.size()==4 && code.starts_with("Key") && code[3]>='A' && code[3]<='Z')
            return code[3]+(shift?0:'a'-'A');
        if(code.size()==6 && code.starts_with("Digit") && code[5]>='0' && code[5]<='9')
            return shift?")!@#$%^&*("[code[5]-'0']:code[5];
        if(code.size()==7 && code.starts_with("Numpad") && code[6]>='0' && code[6]<='9')
            return code[6];
        if(code=="Enter" || code=="NumpadEnter")return 13;
        if(code=="Escape")return 27;
        if(code=="ArrowLeft")return 29;
        if(code=="ArrowRight")return 28;
        if(code=="Backspace")return 8;
        if(code=="Delete")return 2;
        if(code=="Space")return 32;
        static constexpr string_view symbols[]={"Backquote","Minus","Equal","BracketLeft","BracketRight",
            "Backslash","Semicolon","Quote","Comma","Period","Slash"};
        for(size_t i=0;i<size(symbols);i++)if(code==symbols[i])
            return shift?"~_+{}|:\"<>?"[i]:"\x60-=[]\\;',./"[i];
        return 0;
    }
    bool pointer(float x,float y) {
        if(!native() || !isfinite(x) || !isfinite(y) || hidden || automatic)return false;
        auto coord=[&](float n,int limit){return int(clamp(n,-1.f,float(limit)));};
        if(player.pointer(coord((x-player.originX())/player.scale(),player.width),
                          coord((y-player.originY())/player.scale(),player.height))){
            for(size_t i=0;i<player.choices.size();++i){
                const auto &item=player.choices[i];
                if(x>=item.x && y>=item.y && x<item.x+item.w && y<item.y+item.h){
                    focus=int(i);
                    break;
                }
            }
            return true;
        }
        message("Super NekoX 鼠标事件脚本处理失败");
        titleScreen();
        return false;
    }
    int onInput(ocha_session env,ocha_event event) {
        if(event->device==OCHA_DEV_POINTER && event->phase==OCHA_PHASE_MOVE){
            pointer(event->x,event->y);
            return 0;
        }
        if(event->device==OCHA_DEV_KEY && event->code) {
            string_view code=event->code;
            if(code=="ShiftLeft")shiftLeft=event->phase==OCHA_PHASE_DOWN;
            if(code=="ShiftRight")shiftRight=event->phase==OCHA_PHASE_DOWN;
            if(native() && player.keyboardWait && !hidden && !automatic) {
                auto key=editCode(code,shiftLeft || shiftRight);
                if(key){
                    if(event->phase==OCHA_PHASE_UP)sendKey(key);
                    return 0;
                }
            }
        }
        return Base::onInput(env,event);
    }
    int onDown(ocha_session env,ocha_event event) {
        if(native())pointer(event->x,event->y);
        return Base::onDown(env,event);
    }
    int onTouch(ocha_session env,ocha_event event) {
        if(!isfinite(event->x) || !isfinite(event->y) || event->x<0 || event->x>1280 ||
           event->y<0 || event->y>720)return 0;
        if(native() && !hidden && player.inputWait && !player.pollWait && !automatic) {
            for(auto &button:buttons())if(button.hit(event->x,event->y))return Base::onTouch(env,event);
            if(!pointer(event->x,event->y))return 0;
            int x=player.mouseX,y=player.mouseY;
            auto hit=player.hit(x,y);
            if(player.keyboardWait) {
                pressed=0;
                if(hit.window==inputWindow() && (hit.control==1 || hit.control==2))
                    sendKey(hit.control==1?13:27);
                return 0;
            }
            if(hit.control) {
                pressed=0;
                player.mouseX=x;player.mouseY=y;
                if(player.signal(hit.window,hit.control))next();
                else message("Super NekoX 输入记录超出容量");
                return 0;
            }
        }
        return Base::onTouch(env,event);
    }
    int onTimer(ocha_session env,ocha_event event) {
        if(native() && player.delay)return 0;
        return Base::onTimer(env,event);
    }
    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        auto full = path + "/" + entry;
        using namespace ocha::pack;
        if (lower(entry).ends_with(".gpc")) {
            MountedPack pack;
            if (!mountArchive<mountSuperNekoXGpc7>(full.c_str(), pack))
                return ocha_index_only(env, "Super NekoX 资源包结构不完整或版本不支持");
            auto msg =
                "Gpc7 目录共 " + to_string(pack.entries.size()) + " 个条目，缺少 START_UP.SNX";
            return ocha_index_only(env, msg.c_str());
        }
        size_t n = fileSize(full);
        if (!n || n > 65539 || !arc.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, "START_UP.SNX 压缩数据、配置头或字符串表不完整");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        char file[1025];
        auto files = ocha_list_files(env, ".gpc");
        size_t total = 0;
        while (ocha_next_path(&files, file, sizeof file) > 0) {
            string name = file;
            if (!name.starts_with(base) || !ocha_valid_path(file))
                continue;
            auto key = lower(name.substr(base.size()));
            auto [it, fresh] = arc.archives.try_emplace(key);
            if (!fresh ||
                !mountArchive<mountSuperNekoXGpc7>((path + "/" + name).c_str(), it->second) ||
                (total += it->second.entries.size()) > 262144)
                return ocha_index_only(env, "Super NekoX 包重复、目录过大或条目越界");
        }
        auto ini=ocha_list_files(env,".ini");
        while(ocha_next_path(&ini,file,sizeof file)>0) {
            string name=file;
            if (!ocha_valid_path(file) || name.substr(0,name.rfind('/')+1)!=base) continue;
            auto key=lower(name.substr(base.size()));
            auto bytes=fileSize(path+"/"+name);
            if (bytes>256*1024 || arc.files.size()>=256 || arc.files.contains(key))
                return ocha_index_only(env,"SNX profile directory is ambiguous or too large");
            arc.put(key,Entry{path+"/"+name,0,u32(bytes)});
        }
        if (!Player::validate(arc))
            return ocha_index_only(env, arc.error.empty() ? "SNX 执行分支无效或超限"
                                                          : arc.error.c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Super NekoX SNX");
        title = arc.boot.title.empty() ? ocha_get(env, OCHA_FIELD_TITLE) : arc.boot.title;
        return OCHA_READY;
    }
};
} // namespace supernekox
