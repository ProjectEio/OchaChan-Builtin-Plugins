// Run the complete, unmodified trial outside the source tree.
#include "formats.hpp"
#include "plugins/supernekox/src/machine.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <chrono>
using namespace supernekox;
using namespace ocha::pack;
namespace fs=std::filesystem;
int main(int argc,char **argv){
 assert(argc>=2);
 const string root=string(argv[1])+"/";
 const string path=root+"START_UP.SNX";
 Program game;
 assert(game.parse(Entry{path,0,u32(fileSize(path))}.read()));
 for (auto &e: fs::recursive_directory_iterator(root)){
  if (!e.is_regular_file()) continue;
  auto name=lower(fs::relative(e.path(),root).generic_string());
  if(!name.ends_with(".gpc"))continue;
  auto &pack=game.archives[name];
  if (!mountArchive<mountSuperNekoXGpc7>(e.path().string().c_str(),pack)) {
    cout<<"bad archive "<<name<<endl;return 1;
  }
 }
 cout<<"GPC files "<<game.archives.size()<<" fp "<<hex<<game.fingerprint<<dec<<endl;
size_t slots=0,images=0,alpha=0,ogg=0,empty=0,units=0,tables=0,bad=0,records=0,other=0;
 for(auto& [name,pack]:game.archives){
   for(size_t i=0;i<pack.entries.size();++i){
      ++slots;
      Bytes bytes;
      if(!readMember(pack,i,bytes)){
        if(++bad<6)cout<<"decode "<<name<<" "<<i<<endl;continue;
      }
      Program::Key key{name,int(i)};
      if(bytes.size()==2 && bytes[0]==32 && bytes[1]==32) {++empty;continue;}
      if(bytes.size()>4 && !memcmp(bytes.data(),"OggS",4)) {++ogg; continue;}
      if(name=="system.gpc" || name.starts_with("scenario/")) {
         if(game.script(key)) ++units;
         else if(++bad<7)cout<<"SNX "<<name<<" "<<i<<" "<<bytes.size()<<endl;
         continue;
      }
      if(name.starts_with("data/") && name.find("_rb.gpc")!=string::npos) {
         if(auto table=game.table(key)) {++tables;records+=table->size()-1;}
         else if(++bad<8)cout<<"RB "<<name<<" "<<i<<" "<<bytes.size()<<endl;
         continue;
      }
      if(name.starts_with("cg/") || (name=="sysdata.gpc"&&(i==0||i==8))) {
        if(auto image=bitmap(bytes)) {
          assert(image->rgba.size()==image->w*image->h);++images;
          if(any_of(image->rgba.begin(),image->rgba.end(),[](u32 v){return (v>>24)<255;})) ++alpha;
          if(name=="sysdata.gpc")cout<<"SYS "<<i+1<<" "<<image->w<<"x"<<image->h<<endl;
        } else if(++bad<20)cout<<"image "<<name<<" "<<i<<" "<<bytes.size()<<" type "<<(int)bytes[2]<<endl;
        continue;
      }
      ++other;
   }
 }
 cout<<"resources "<<slots<<" pics "<<images<<" alpha "<<alpha<<" Ogg "<<ogg<<" blanks "<<empty<<" SNX "<<units<<" tables "<<tables<<" rows "<<records<<" other "<<other<<" bad "<<bad<<endl;
 assert(slots==4487 && ogg==1768 && empty==1859 && units==99 && images==635 && alpha==424 &&
           tables==69 && records==5989 && other==57 && !bad);
 assert(Player::validate(game) && game.interactive);
 auto check=[&](Player &vm,int answer=-1) {
   if(!vm.step(answer)){
     cerr<<"stop at "<<vm.fault<<" opcode "<<hex<<vm.opcode<<dec<<" page "<<vm.mark.page;
     for(auto &f:vm.frames){
        for(auto &[key,unit]:game.scripts)if(&unit==f.module)cerr<<" "<<key.first<<"/"<<key.second+1<<"@"<<f.pc;
     }
     cerr<<endl;abort();
   }
   assert(vm.cycles<50000000 && vm.canvas.pixels<48u<<20);
 };
 Player title;
 title.begin(game);
 while(title.choices.empty())check(title);
 assert(title.choices.size()==5 && title.inputSequence>0 && title.scene.canvas);
 auto titleUnit=title.frames.back().module;
 auto first=title.choices.front();
 assert(first.w>0 && first.h>0 && first.x>0 && first.y>0);
 auto menu=[&](Player &p,int i) {
   check(p,i);
   while(!p.inputWait && p.choices.empty())check(p);
 };
 auto atTitle=[&](const Player &p){
    return !p.frames.empty() && p.frames.back().module==titleUnit && p.choices.size()==5;
 };
 {
   Player exit=title;
   bool more=exit.step(4);
   while(more)more=exit.step();
   assert(exit.ended);
   Player cancel=title;
   menu(cancel,255);
   assert(cancel.inputWait);
   while(cancel.choices.empty())check(cancel);
   assert(atTitle(cancel));
 }
 auto window=[&](Player &p,int n,int ctrl,int button) {
    assert(p.signal(n,ctrl,button));
    menu(p,-1);
 };
 for(int option:{1,2,3}) {
    Player p=title;
    menu(p,option);
    assert(p.windows.contains(44) && p.windows.at(44).visible && !p.layers[44].empty());
    if(option==1){
        for(int i=1;i<6;i++)window(p,44,102,0);
        window(p,44,0,255);
    } else if(option==2){
        for(int k:{1,1,1,201,3})window(p,44,k,0);
    } else {
        for(int i=1;i<14;i++){
           window(p,44,2,0);
           assert(!p.layers[44].empty());
        }
        window(p,44,0,255);
    }
    while(!atTitle(p))check(p);
    Player restored;
    assert(restored.restore(game,"",p.mark) && atTitle(restored));
    if(option==2)assert(restored.strings.at(27)==p.strings.at(27));
 }
 cout<<"PASS title, back, load panel, name entry and 14 help pages"<<endl;
 {
    auto p=title;
    while(p.mark.page<21)check(p,p.choices.empty()?-1:0);
    auto text=p.text;
    auto pixels=p.scene.canvas;
    auto click=[&](int x,int y,int id){
        assert(p.pointer(x,y));
        auto hit=p.hit(x,y);
        assert(hit.control==id);
        window(p,hit.window,hit.control,0);
    };
    assert(p.pointer(22,110) && !p.windows.at(40).visible);
    click(162,12,201);
    click(222,76,402);
    click(588,448,16);
    assert(p.keyboardWait);
    for(int key:{'a'+0,'b'+0,29,2,28,8,13})window(p,46,key,0);
    assert(!p.keyboardWait && p.saves.size()==2);
    auto bank=p.saves.pack(game.fingerprint);
    auto fingerprint=game.fingerprint;
    game.finishFingerprint();
    assert(fingerprint==game.fingerprint);
    assert(game.slots.unpack(bank,fingerprint));
    p=Player{};
    p.begin(game);
    while(!atTitle(p))check(p);
    menu(p,1);
    click(588,448,16);
    assert(p.choices.size()==2);
    menu(p,0);
    while(p.transient())check(p);
    assert(p.text==text && p.scene.canvas->rgba==pixels->rgba);
    auto saved=p.mark;
    Player resumed;
    assert(resumed.restore(game,"",saved));
    assert(resumed.text==text && resumed.scene.canvas->rgba==pixels->rgba);
    game.slots={};
 }
 cout<<"PASS native slot, edited note, boot, load, second restore and complete canvas match"<<endl;
 using Site=pair<const Module*,size_t>;
 set<Site> messages,menus;
 set<pair<const Module*,int>> targets;
 set<const Module*> scenes;
 size_t waits=0,polls=0,inputs=0,voices=0,displays=0;
 unsigned paths=0,crossed=0;
 bool firstRoute=true;
 bool complete=argc>2 && string_view(argv[2])=="--all";
 bool combinations=argc>2 && (complete || string_view(argv[2])=="--routes");
 string_view script;

 auto walk=[&](auto &&self,Player &p,int answer,unsigned depth)->void {
    assert(depth<80);
    auto serial=p.sound.buses[4].serial;
    for(;;){
       check(p,answer);
       answer=-1;
       if(atTitle(p)) {
          ++paths;
          if(!complete || paths%8==1)
             cout<<"title return "<<paths<<" page "<<p.mark.page<<" decisions "<<p.mark.count-1<<" sites "<<menus.size()<<" edges "<<targets.size()<<" distinct messages "<<messages.size()<<endl;
          break;
       }
       if(p.sound.buses[4].serial!=serial){
           serial=p.sound.buses[4].serial;
           voices+=p.sound.buses[4].voice;
       }
       if(p.delay>0)++waits;
       if(p.pollWait)++polls;
       if(p.inputWait)++inputs;
       if(p.transient())continue;
       assert(p.scene.canvas && p.scene.canvas->w==800 && p.scene.canvas->h==600);
       auto &base=p.frames.front();
       Site at{base.module,p.inHook?p.hook.pc:base.pc};
       scenes.insert(base.module);
       if(!p.text.empty()){
          messages.insert(at);
          ++displays;
          if(!crossed && p.mark.page>=100) {
             Player restored;
             assert(restored.restore(game,"",p.mark) && restored.text==p.text &&
                    restored.scene.canvas->rgba==p.scene.canvas->rgba);
             assert(restored.layers.at(3).size()==p.layers.at(3).size());
             ++crossed;
          }
          continue;
       }
       assert(!p.choices.empty());
       auto &items=p.choices;
       for(size_t k=0;k<items.size();++k){
           auto *region=p.optionRegion(k);
           assert(region && region->kind==4 && !region->disabled);
           auto image=p.canvas.view(region->graphic);
           assert(image && image->w==u32(region->w) && image->h==u32(2*region->h));
           assert(!p.layers.at(region->graphic).empty());
           auto &item=items[k];
           auto hit=p.hit(int((item.x+item.w*.5f-p.originX())/p.scale()),
                          int((item.y+item.h*.5f-p.originY())/p.scale()));
           assert(hit.window==p.currentWindow && hit.control==int(k+1));
       }
       bool fresh=menus.insert(at).second;
       answer=firstRoute ? 0:int(items.size())-1;
       if(!script.empty()){
           assert(p.mark.count>0 && p.mark.count<=script.size());
           answer=script[p.mark.count-1]-'0';
           assert(size_t(answer)<items.size());
       }
       if(complete && fresh && script.empty()) {
          for(int i=int(items.size())-1;i>=0;--i) {
             if(i==answer)continue;
             targets.insert({base.module,items[i].result});
             Player next=p;
             self(self,next,i,depth+1);
          }
       }
       targets.insert({base.module,items[answer].result});
    }
 };
 auto primary=title;
 walk(walk,primary,0,0);
 assert(primary.mark.count==31 && primary.mark.page==3491);
 firstRoute=false;
 auto last=title;
 walk(walk,last,0,0);
 assert(last.mark.count==28 && last.mark.page==2822);
 if(complete)assert(menus.size()==34 && targets.size()==76 && scenes.size()==54 && messages.size()==4802);
 if(combinations){
    // Only button indices for this trial. Some scenes depend on a
    // combination of earlier choices. Do not patch any flags or counters.
    static constexpr string_view inputs[]={
        "21102011011000011201001021000",
        "102110000111011101011110100111",
        "1100202100111110010011111101",
        "20101011200001001112021112000",
        "00121111211000011000110102010",
        "0111200110110010000201011110",
        "1111101011110111100121111200000",
        "00101011200001110102121002001",
    };
    for(auto route:inputs) {
        script=route;
        auto next=title;
        walk(walk,next,0,0);
        cout<<"route completed choices="<<next.mark.count-1<<" sites="<<messages.size()<<endl;
        assert(next.mark.count==route.size()+1);
    }
    assert(messages.size()==5056 && scenes.size()==56);
 }

 cout<<"PASS SNX completed paths="<<paths<<" story scripts="<<scenes.size()
     <<" messages="<<messages.size()<<" choices="<<menus.size()<<" destinations="<<targets.size()
     <<" text visits="<<displays<<" voice starts="<<voices<<" waits="<<waits<<" inputs="<<inputs
     <<" mouse loops="<<polls<<" exact restores="<<crossed<<endl;
}
