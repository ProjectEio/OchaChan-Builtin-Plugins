#include "frame_json.hpp"
// Run the publisher trial through the engine's actual input and frame API.
// Do not dump any dialogue, scene images or audio from the installation.
#include "trial_display.hpp"
#include "runtime/inputs.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
using namespace std;

int main(int argc,char **argv) {
    assert(argc>=3);
    string path=argv[1],folder=argv[2];
    ocha::Engine host("",&path);
    auto info=host.analyze(folder,false);
    assert(info.find("engine_id\tsupernekox\n")!=info.npos);
    assert(info.find("playable\tyes\n")!=info.npos);
    bool writing=argc>3 && string_view(argv[3])=="--write-slot";
    bool reading=argc>3 && string_view(argv[3])=="--read-slot";
    bool quick=argc>3 && string_view(argv[3])=="--read-quick";
    TrialDisplay display(host);
    display.open(folder);
    display.muteReader();
    int menu=0,frames=0;
    bool dialogue=false;
    auto poll=[&](float dt=0.f) {
        auto s=display.frame(dt);
        ++frames;
        display.consume();
        if(s.find("暂不支持")!=s.npos || s.find("无法解码")!=s.npos ||
           s.find("无法读取该存档")!=s.npos || s.find("存档文件无效")!=s.npos ||
           s.find("存档写入失败")!=s.npos || s.find("剧本已结束")!=s.npos ||
           s.find("鼠标事件脚本处理失败")!=s.npos || s.find("无法保存本次启动状态")!=s.npos) {
            cerr<<"failed frame "<<frames<<" unsupported "<<(s.find("暂不支持")!=s.npos)
                <<" decoder "<<(s.find("无法解码")!=s.npos)<<" load "<<(s.find("无法读取该存档")!=s.npos)<<endl;
            abort();
        }
        if(s.find("\"panel\":")!=s.npos) {
            menu=0;
            while(s.find("\"id\":"+to_string(150+menu)+",\"kind\"")!=s.npos)++menu;
            dialogue=s.find("\"id\":"+to_string(OCHA_ACT_QSAVE)+",\"kind\"")!=s.npos;
        }
        return s;
    };
    auto key=[&](const char *code) {
        host.dispatchInput(code,OCHA_PHASE_UP,0,0,OCHA_DEV_KEY);
        return poll();
    };
    auto touch=[&](float x,float y) {
        OchaEvent e{};
        e.device=OCHA_DEV_POINTER;
        e.type=OCHA_DOWN;
        e.phase=OCHA_PHASE_DOWN;
        e.x=160+x*1.2f;
        e.y=y*1.2f;
        host.dispatch(e);
        e.type=OCHA_TOUCH;
        e.phase=OCHA_PHASE_UP;
        host.dispatch(e);
        return poll();
    };
    display.attach(true);
    for(int i=0;i<125 && !menu;++i) {
        poll(.08f);
        if(i>45 && i%8==0)key("Enter");
    }
    cout<<"host boot frames="<<frames<<" menu="<<menu<<endl;
    assert(menu==5);
    if(quick){
        key("F9");
        assert(!menu && dialogue);
        display.detach();
        cout<<"PASS resumed quick save in a separate process"<<endl;
        return 0;
    }
    key("F5");
    key("ArrowDown");
    key("Enter");
    for(int j=0;j<10;++j)poll(.05f);
    assert(!menu);
    auto settle=[&](){for(int i=0;i<7;++i)poll(.12f);};
    auto advance=[&](){
        key("Enter");
        for(int i=0;i<16 && !dialogue && !menu;++i)poll(.2f);
    };
    if(reading){
        touch(588,448);
        settle();
        cout<<"load confirm="<<menu<<endl;
        assert(menu==2);
        advance();
        for(int k=0;k<32 && !dialogue;++k)poll(.12f);
        assert(!menu && dialogue);
        key("F5");
        advance();
        key("F9");
        assert(!menu && dialogue);
        display.detach();
        cout<<"PASS resumed native slot in a separate process"<<endl;
        return 0;
    }
    key("Escape");
    for(int j=0;j<10 && !menu;++j)poll(.05f);
    assert(menu==5);
    touch(395,214);
    for(int i=0;i<240 && !dialogue;i++)poll(.05f);
    cout<<"first dialogue frames="<<frames<<" menu="<<menu<<" text="<<dialogue<<endl;
    assert(!menu && dialogue);
    if(writing){
        int spoken=1;
        for(int i=0;i<96 && spoken<21;i++){
            advance();
            if(dialogue)++spoken;
        }
        assert(spoken==21);
        touch(162,12);
        settle();
        touch(222,76);
        settle();
        cout<<"native save panel frames="<<frames<<" menu="<<menu<<" text="<<dialogue<<endl;
        assert(!menu && !dialogue);
        auto slot=[&](){
            touch(588,448);
            settle();
            if(menu==2){key("Enter");settle();}
            assert(!menu && !dialogue);
        };
        slot();
        key("KeyS");
        settle();
        touch(489,345);
        settle();
        slot();
        for(auto code:{"KeyA","KeyL","KeyH","Digit4","ArrowLeft","Backspace","ArrowRight","Delete","KeyQ"}){
            key(code);settle();
            assert(!menu && !dialogue);
        }
        touch(317,345);
        settle();
        key("Escape");
        settle();
        assert(!menu && dialogue);
        key("F5");
        ifstream slots(folder+"/supernekox-slots.save",ios::binary|ios::ate);
        assert(slots && slots.tellg()>115000);
        display.detach();
        cout<<"PASS native slot, remark editor, cancel and commit bytes="<<slots.tellg()<<endl;
        return 0;
    }
    key("F5");
    OchaEvent life{};
    life.type=OCHA_PAUSE;
    host.dispatch(life);
    poll(.5f);
    life.type=OCHA_RESUME;
    host.dispatch(life);
    key("Enter");
    for(int i=0;i<120 && !dialogue;++i)poll(.1f);
    assert(dialogue);
    key("F9");
    assert(dialogue);
    auto resume=[&](){
        for(int i=0;i<120 && !dialogue && !menu;i++)poll(.05f);
        assert(!menu && dialogue);
    };
    touch(785,462);
    assert(!dialogue);
    key("Enter");
    resume();
    cout<<"window hide and show passed"<<endl;
    for(auto [x,y]:{pair{729,586},pair{687,480}}){
        touch(float(x),float(y));
        for(int j=0;j<5;j++)poll(.05f);
        assert(!dialogue);
        key("Escape");
        resume();
        cout<<"window opened and returned x="<<x<<endl;
    }
    touch(687,572);
    resume();
    key("Enter");
    poll(.04f);
    key("Enter");
    resume();
    key("F9");
    assert(dialogue);
    for(int i=0;i<40;++i)poll(.03f);
    display.detach();
    int pages=0,actions=0;
    int cap=argc>3?stoi(argv[3]):400;
    for(;actions<cap && menu!=5;++actions) {
        if(dialogue)++pages;
        key("Enter");
        for(int t=0;t<12 && !dialogue && !menu;t++)poll(.75f);
    }
    cout<<"host actions="<<actions<<" pages="<<pages<<" menu="<<menu<<" frames="<<frames<<endl;
    assert(pages>50);
    if(cap>=6000)assert(pages==3459 && menu==5);
}
