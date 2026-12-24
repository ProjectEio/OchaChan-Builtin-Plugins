#include "frame_json.hpp"
// Exercise a complete installed FILECMB trial through the native plugin API.
// No dialogue, decoded images or audio are exported by this test.
#include "trial_display.hpp"
#include "runtime/inputs.hpp"
#include <cassert>
#include <iostream>
#include <string>
using namespace std;

int main(int argc, char **argv) {
    assert(argc==3);
    string path=argv[1], folder=argv[2];
    ocha::Engine host("", &path);
    auto info=host.analyze(folder,false);
    assert(info.find("engine_id\tdjsystem\n")!=info.npos);
    assert(info.find("playable\tyes\n")!=info.npos);
    TrialDisplay display(host);
    display.open(folder);
    int frames=0;
    set<int> controls;
    bool ended=false;
    auto poll=[&](float dt=0.f){
        auto response=display.frame(dt);
        ++frames;
        display.consume();
        for(auto message:{"音频播放失败","音频解码失败","无法打开或写入 Android 音频设备","无法绘制图层","无法写入 DJSYSTEM 存档","失败","无效","无法","暂无存档","暂不支持"})
            if(response.find(message)!=response.npos){
                cerr<<"failure at frame "<<frames<<" error type "<<message<<endl;
                abort();
            }
        if(response.find("\"panel\":")!=response.npos){
            controls.clear();
            for(int id:{4,5,6,7,8,11,14,15,16,120,121,123,124,125,150,151,152,153,200,201,202})
                if(response.find("\"id\":"+to_string(id)+",\"kind\"")!=response.npos)
                    controls.insert(id);
        }
        if(response.find("剧本已结束")!=response.npos)ended=true;
    };
    auto key=[&](const char *code){
        host.dispatchInput(code,OCHA_PHASE_UP,0,0,OCHA_DEV_KEY);
        poll();
    };
    auto contains=[&](int id){return controls.contains(id);};
    key("F10");
    for(int id=123;id<=125;++id){
        assert(contains(id));
        OchaEvent e{};
        e.type=OCHA_CONFIG;
        e.action=id;
        e.value=0;
        host.dispatch(e);
        poll();
    }
    key("Escape");
    display.attach(false);
    poll();
    assert(contains(121) && !contains(8));
    key("Enter");
    auto settle=[&](){
        for(int i=0;i<5000 && !ended && !contains(8);++i)poll(.1f);
        if(!ended && !contains(8)){
            cerr<<"timeout at frame "<<frames<<" controls "<<controls.size()<<endl;
            abort();
        }
    };
    settle();
    assert(contains(4) && !ended);
    key("KeyH");
    assert(!contains(8));
    key("Enter");
    assert(contains(8));
    key("PageUp");
    assert(contains(14) && contains(15));
    key("Escape");
    assert(contains(8));
    key("KeyS");
    assert(contains(150) && contains(153));
    key("ArrowDown");
    key("Enter");
    assert(contains(8));
    key("Enter");
    settle();
    key("KeyL");
    key("ArrowDown");
    key("Enter");
    assert(contains(8) && contains(4));
    OchaEvent e{};
    e.type=OCHA_PAUSE;
    host.dispatch(e);
    key("Enter");
    assert(contains(8));
    e.type=OCHA_RESUME;
    host.dispatch(e);
    int prefix=0;
    while(!contains(200) && !ended && prefix<200){
        assert(contains(4));
        ++prefix;
        key("Enter");
        settle();
        if(prefix==18)display.detach();
    }
    cout<<"DJSYSTEM choice after "<<prefix<<" pages in "<<frames<<" frames"<<endl;
    assert(contains(200) && contains(201) && !contains(202));
    key("F5");
    for(int route=0;route<2;++route){
        if(route==1){
            ended=false;
            key("F9");
            assert(contains(200) && contains(201));
            key("ArrowDown");
        }
        int pages=prefix;
        key("Enter");
        settle();
        while(!ended && pages<220){
            assert(!contains(200) && contains(4));
            ++pages;
            key("Enter");
            settle();
        }
        cout<<"DJSYSTEM route "<<route+1<<" pages="<<pages<<" frames="<<frames<<" end="<<ended<<endl;
        assert(ended && pages==196 && contains(16));
    }
    if(display.attached)display.detach();
    cout<<"PASS DJSYSTEM host controls, numbered save, quick load and both endings"<<endl;
}
