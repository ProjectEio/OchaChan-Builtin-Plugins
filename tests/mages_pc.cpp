// Offscreen PC-layout and decoder regression. Usage: mages_pc USRDIR OUTPUT MEDIA [VORBIS]
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <set>
#include "game.hpp"
#include <iostream>
#include <cassert>
using namespace ocha::mages;
using namespace std;
#ifdef _WIN32
static auto load(const char *path) { return LoadLibraryW(filesystem::path(path).c_str()); }
static auto symbol(HMODULE library, const char *name) { return GetProcAddress(library, name); }
#else
static auto load(const char *path) { return dlopen(path, RTLD_NOW|RTLD_LOCAL); }
static auto symbol(void *library, const char *name) { return dlsym(library, name); }
#endif
string output;
void validate(const vector<Button> &items) {
    set<int> ids;
    for (auto &b : items) {
        if (b.label.empty()) continue;
        if (b.command <= 0 || !ids.insert(b.command).second || b.label.size() > 1024) {
            cerr<<"Invalid control "<< b.command << " " << b.label << endl;
            abort();
        }
    }
    assert(ids.size()<=OCHA_MAX_CONTROLS);
}
Game game;
Book &arc=game.arc;
Stage &stage=game.stage;
void capture(u32 i){
 static set<u32> images;
 assert(images.insert(i).second && "duplicate screenshot number");
 glFinish();
 vector<u32> pixels(1280*720);
 glReadPixels(0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 auto f=fopen((output+"/shot"+to_string(i)+".bmp").c_str(),"wb");
 assert(f); assert(glGetError()==GL_NO_ERROR); fwrite("BM",1,2,f); u32 fields[]={54+1280*720*4,0,54,40,1280,720,0x200001,0,0,0,0,0,0};
 fwrite(fields,1,52,f);
 for(auto &v:pixels)v=(v&0xff00ff00)|((v&255)<<16)|((v>>16)&255);
 fwrite(pixels.data(),4,pixels.size(),f);fclose(f);
 stage.endFrame();
}
int main(int argc,char **argv){
 assert(argc==4||argc==5);
 string dir=argv[1];output=argv[2];filesystem::create_directories(output);
 for(string k: {"script","bg","chara","system","bgm","se","voice","manual"})assert(arc.mount(dir+"/"+k+".mpk",k));
 if(filesystem::exists(dir+"/mask.mpk")) assert(arc.mount(dir+"/mask.mpk","mask"));
 assert(arc.loadStory()&&arc.loadFont());
 assert(stage.attachWindow((void*)1,1280,720));


 for(auto &file:filesystem::directory_iterator(dir+(filesystem::exists(dir+"/movie/1280x720")?"/movie/1280x720":"/movie/1920x1080")))
  arc.movies[lower(file.path().filename().string())]=file.path().string();
 auto lib=load(argv[3]);assert(lib);
 auto &cinema=game.cinema;
 cinema.open=(decltype(cinema.open))symbol(lib,"ocha_media_open");
 cinema.next=(decltype(cinema.next))symbol(lib,"ocha_media_next");
 cinema.close=(decltype(cinema.close))symbol(lib,"ocha_media_close");
 cinema.bink=(decltype(cinema.bink))symbol(lib,"ocha_bink_next");
 assert(cinema.open&&cinema.next&&cinema.close&&cinema.bink);
 bool playing=false;
 auto show=[&](float dt=.03333f){
  // Most reference captures are made at rest after the notification
  // slides down. Explicit timings sample the entrance/exit separately.
  if (game.pc.tipSeconds==3) game.pc.tipSeconds-=16.f/60;
  assert(!game.customFrame(dt,playing));assert(stage.beginFrame());assert(game.customScreen());
  game.extraDisplay();auto b=game.buttons();validate(b);
  for(int k=0;k<int(b.size());k++)game.drawButton(b[k],b[k].active||(k==game.focus&&(game.atTitle||game.panel!=Panel::None||b[k].command>=Option)));
 };
 game.beginStartup();assert(game.pc.intro==Pc::Reading);game.pc.intro=Pc::Creating;show();capture(1600);game.action(Pc::SkipStartup);game.pc.introTick=35.5f;show(0);capture(1601);
 game.action(Pc::SkipStartup); game.pc.introTick=38;show();capture(1602);
 game.action(OCHA_ACT_SKIP);assert(game.pc.intro==Pc::Ready);
 for(int i=0;i<10;i++){show();stage.endFrame();}
 show();assert(playing && cinema.texture); capture(1500);
 // Only a stand-alone reel uses wall time. An event at +180 ms
 // advances a movie 180 ms even if the host supplied 100 ms. In-game
 // overlays instead freeze with their parent scene.
 {
   using namespace std::chrono_literals;
   Cinema sample;
   const auto origin = Cinema::Timer::time_point{} + 1s;
   sample.realtime=true;
   sample.anchor=origin;
   assert(abs(sample.advance(.1f,false,origin+180ms)-.18)<1e-6);
   assert(abs(sample.advance(.1f,true,origin+360ms)-.1)<1e-6);
   sample.pause(true);
   sample.pause(false);
   assert(abs(sample.advance(.02f,false,origin+1h)-.02)<1e-6);
   sample.suspend(true);
   sample.suspend(false);
   assert(abs(sample.advance(.04f,false,origin+2h)-.04)<1e-6);
   assert(sample.advance(.1f,false,origin+2h+900ms)==.5);
 }
 // Exercise fully composited Bink frames and opaque prologue playback.
 auto reel=[&](int movie,int index,u32 shot) {
   cinema.stop(stage);
   assert(stage.beginFrame());
   auto paint=[&](float dt){
     if(movie==37)stage.picture(arc,"title");
     assert(cinema.show(stage,arc.film(movie),dt,true,false));
   };
   paint(0);
   assert(cinema.texture && cinema.pictureTime==0 && cinema.planar);
   if (movie==35) {
     assert(cinema.queued>=35000 && cinema.queued<=Cinema::audioLimit);
     cinema.pause(true);paint(.1f);
     assert(cinema.clock==0 && cinema.pictureTime==0);
     cinema.pause(false);
     cinema.suspend(true);paint(.1f);assert(cinema.clock==0);cinema.suspend(false);
   }
   int ticks=0;
   double interval=movie==7?1001./30000:movie==10?166833./5000000:1./30;
   double to=index*interval+.001;
   while(cinema.clock+.0001<to && ticks++<70)paint(float(min(.14,to-cinema.clock)));
   assert(cinema.texture && !cinema.finished);
   assert(abs(cinema.pictureTime-index*interval)<.002);
   assert(cinema.queued<Cinema::audioLimit);
   if (movie==35 || movie==10) {
     // The pbuffer can lose its textures between two frames. The
     // displayed planes must survive looking ahead to the next frame.
     auto pixels=[] {
       vector<u32> rgba(1280*720);
       glReadPixels(0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
       return rgba;
     };
     stage.endFrame();
     assert(stage.beginFrame());
     cinema.pause(true);
     paint(0);
     auto saved=pixels();
     auto elapsed=cinema.clock;
     auto pts=cinema.pictureTime;
     cinema.release(stage);
     assert(!cinema.texture);
     stage.endFrame();
     assert(stage.beginFrame());
     paint(.25f);
     assert(cinema.texture && cinema.clock==elapsed && cinema.pictureTime==pts);
     assert(pixels()==saved);
     cinema.pause(false);
   }
   if(movie==37)game.titleMenu();
   capture(shot);
   cinema.stop(stage);
 };
 // A host using the prior media ABI must keep displaying RGBA frames.
 {
   auto planar=exchange(cinema.bink,nullptr);
   assert(stage.beginFrame());
   assert(cinema.show(stage,arc.film(35),0,true));
   assert(cinema.texture && !cinema.planar && cinema.pictureTime==0);
   assert(cinema.show(stage,arc.film(35),.08f,true));
   assert(cinema.texture && !cinema.planar && cinema.pictureTime>0);
   cinema.stop(stage);
   assert(!cinema.stream && !cinema.texture && cinema.pending.empty() && !cinema.queued);
   stage.endFrame();
   cinema.bink=planar;
 }
 reel(35,50,1930);reel(35,110,1931);
 reel(10,18,1940);reel(10,122,1941);
 reel(7,29,1942);reel(7,45,1943);reel(7,85,1944);reel(7,123,1945);
 // Keep same-timestamp comparisons above. The two source masters
 // differ in their edits. Measure the nearest visual matches separately.
 if (arc.film(7).find("1920x1080")!=string::npos) {
   reel(7,28,51942);reel(7,44,51943);reel(7,84,51944);reel(7,121,51945);
 }
 game.action(OCHA_ACT_CONFIRM);
 for(int k=0;k<11;++k){show();stage.endFrame();}show();capture(1501);
 reel(37,178,1932);
 game.action(Pc::TitleExtra);show();capture(1502);game.action(OCHA_ACT_BACK);
 game.pc.history.seconds=20;game.list(Game::Records);show();capture(1603);game.list(Game::Tips);show();capture(1604);game.list(Game::Closed);
 game.action(OCHA_ACT_LOAD);show();capture(1605);game.action(Close);
 game.action(OCHA_ACT_CONFIG);show();capture(1503);
 game.action(Pc::NextSetting);game.pc.pageTurn=0;show();capture(1504);
 game.action(Pc::NextSetting);game.pc.pageTurn=0;show();capture(1505);game.action(Pc::ResetPage);show();capture(1614);game.action(Pc::ConfirmNo);game.action(Close);
 game.action(Pc::Help);show();capture(1506);game.action(OCHA_ACT_BACK);
 show();string bmp;assert(game.writeScreenshot(output,bmp));
 assert(filesystem::file_size(output+"/"+bmp)==54+1280*720*4);stage.endFrame();
 game.action(Pc::ExitGame);show();capture(1615);game.action(Pc::ConfirmNo);
 game.action(Pc::TitleExtra);game.collection.music.fill(1);game.collection.films.fill(1);
 game.list(Game::Music);show();capture(1620);game.action(Game::Item+4);show();capture(1621);
 game.action(Pc::NormalMode);game.action(Pc::PageLater);game.action(Pc::PageLater);show();capture(1622);
 game.list(Game::Movies);show();capture(1623);game.action(Pc::PageLater);show();capture(1624);
 game.list(Game::Closed);
 auto &p=game.player;
 game.atTitle=false;
 assert(p.restore(arc,"",Bookmark{1}));
 for(int k=0;k<8;++k){if(!p.filmActive()){game.onPage();game.pc.revealed=true;
   if(k==2){
    assert(p.lensTicks==128&&game.pc.lensLeft==128&&p.handset.raised);
    for(int v:{180,164,140,116}){
      game.pc.lensLeft=float(v)*128/255+1.9998f;
      show();capture(1700+v);
    }
    game.finishLens();
   }
   show();capture(1630+k);if(k==3||k==6){game.action(OCHA_ACT_LOG);show();capture(1640+k);game.action(Close);}if(k==6){game.action(Pc::System);show();capture(1647);
game.action(OCHA_ACT_SAVE);show();capture(1650);assert(game.panel==Panel::Save);
game.action(Pc::SaveCell);assert(game.panel==Panel::Save&&game.pc.saveTick>0);
arc.previewDir=output+"/pc-shots";filesystem::create_directories(arc.previewDir);
auto &stamp=game.pc.history.cells[0];stamp.date=20261223;stamp.minute=906+(13<<16);stamp.elapsed=72;
assert(stage.beginFrame());stage.scene(arc,p,game.previous,1);game.scriptedPhone();
auto thumb=make_unique<PcPicture>();thumb->signature=stamp.signature;thumb->revision=stamp.revision;
assert(thumb->capture(stage));stage.endFrame();
assert(ocha::runtime::writeSaveFile(arc.previewDir.c_str(),PcPicture::file(0).c_str(),thumb.get(),sizeof *thumb));
show();capture(1651);game.pc.saveTick=0;show();capture(1652);
game.action(Pc::LockCell);show();capture(1653);game.action(Pc::LockCell);
game.action(Close);assert(game.pc.system&&game.focus==3);show();capture(1648);
game.action(Pc::HideSystem);
game.action(OCHA_ACT_LOAD);show();capture(1654);game.action(Pc::SaveCell);show();capture(1655);
game.action(OCHA_ACT_LEFT);show();capture(1656);
game.action(Pc::ConfirmNo);game.action(Close);
}}assert(p.step());}
 assert(p.restore(arc,"",Bookmark{1}));
for(int i=0;i<650&&(!game.manualPhone()||p.text.empty()||!p.choices.empty()||p.currentLine<374);++i) {
 if(p.currentLine==349 && !p.text.empty()) {
   game.onPage();if(game.entering())game.finishLens();game.pc.revealed=true;
   show();capture(1660);
   game.action(Pc::Handset);assert(game.pc.phone==Pc::Off);
 }
 assert(p.step(p.choices.empty()?-1:0));
}
assert(game.manualPhone()&&p.handset.scripted);
game.onPage();if(game.entering())game.finishLens();game.pc.revealed=true;
game.pc.tipSeconds=0;game.pc.quickTick=0;show();capture(1678);game.action(Pc::Handset);assert(game.pc.phone==Pc::Standby);
game.pc.opening=.5f;show(0);capture(8172);game.pc.opening=0;
for(int i=0;i<8;++i){show();capture(1670+i);}
game.action(OCHA_ACT_CONFIRM);show();capture(1661);
game.action(OCHA_ACT_RIGHT);show();capture(1680);
game.action(OCHA_ACT_DOWN);show();capture(1681);
game.action(Pc::BookList);show();capture(1662);
game.action(OCHA_ACT_DOWN);game.action(OCHA_ACT_CONFIRM);show();capture(1663);
game.action(Pc::PhoneSettings);show();capture(1664);
game.action(OCHA_ACT_CONFIRM);show();capture(1665);
game.action(OCHA_ACT_DOWN);show();capture(1682);
game.action(OCHA_ACT_CONFIRM);show();capture(1683);
game.action(OCHA_ACT_CONFIRM);show();capture(1666);
game.action(OCHA_ACT_BACK);game.action(OCHA_ACT_DOWN);show();capture(1684);
game.action(OCHA_ACT_CONFIRM);show();capture(1685);
game.pc.toastTime=0;show();capture(1686);
game.action(OCHA_ACT_BACK);
game.action(Pc::DeviceRow+1);show();capture(1667);
game.action(OCHA_ACT_DOWN);show();capture(1687);
game.action(OCHA_ACT_CONFIRM);show();capture(1688);
game.action(OCHA_ACT_CONFIRM);show();capture(1689);
game.action(OCHA_ACT_BACK);show();capture(1690);
game.action(OCHA_ACT_BACK);game.action(Pc::DeviceRow+3);show();capture(1668);
game.action(Pc::Handset);game.action(Pc::Handset);game.pc.opening=1;
game.action(OCHA_ACT_CONFIRM);game.action(OCHA_ACT_CONFIRM);
assert(game.pc.phone==Pc::MailPage);show();capture(1691);
game.action(OCHA_ACT_CONFIRM);assert(game.tab==Game::Inbox);show();capture(1669);
game.action(OCHA_ACT_CONFIRM);assert(game.detail>=0);show();capture(1692);
game.action(OCHA_ACT_CONFIRM);assert(game.pc.phonePopup==Pc::OpenAttachment);show();capture(1693);
game.action(OCHA_ACT_CONFIRM);assert(game.fileIndex==0);show();capture(1694);
for(int i=0;i<6;++i){show(.15f);stage.endFrame();}show(.069f);capture(1695);
game.action(OCHA_ACT_BACK);game.action(Pc::Handset);
game.collection.wallpaper=0;
game.list(Game::Closed);
assert(p.restore(arc,"",Bookmark{1}));
bool sawLayer=false,ruby=false;
 for(int i=0;i<1200;i++){
  if(p.script>12)break;
  if(p.videoLayer==23 && !p.text.empty() && !sawLayer){
    sawLayer=true;game.onPage();
    for(int k=0;k<5;k++){show();stage.endFrame();}
    show();assert(cinema.texture && cinema.route==arc.film(23));capture(1302);
  }
  for(size_t t=0;t<p.text.size()&&!ruby;t+=u8(p.text[t])>=128||p.text[t]==4?2:1){
   if(p.text[t]==9){
    game.onPage();if(game.entering())game.finishLens();game.pc.revealed=true;show();capture(1507);
    game.action(Pc::System);show();capture(1508);
    game.action(OCHA_ACT_SAVE);game.action(Pc::SaveCell);
    game.action(OCHA_ACT_LOAD);show();capture(1509);game.action(Pc::SaveCell);show();capture(1606);game.action(Pc::ConfirmNo);game.action(Close);
    game.action(Pc::OpenTitle);show();capture(1607);game.action(Pc::ConfirmNo);
    game.action(OCHA_ACT_LOG);show();capture(1510);game.action(Close);
    game.action(Pc::Handset);for(int k=0;k<7;++k){show();stage.endFrame();}show();capture(1511);
    game.action(Pc::BookList);show();capture(1512);game.action(Pc::Handset);game.pc.revealed=false;game.pc.letterTime=0;for(int k=0;k<12;++k){show();stage.endFrame();}show();capture(1513);
    ruby=true;
   }
  }
  if(sawLayer&&ruby)break;
  if(!p.step(p.choices.empty()?-1:0))break;
 }
 assert(ruby&&sawLayer);
 cinema.stop(stage);game.playingLayer=false;
 for(int i=207;i<219;i++)game.collection.gallery[i]=1;
 game.list(Game::Album);game.onPage();if(game.entering())game.finishLens();
 assert(stage.beginFrame());assert(game.customScreen());capture(1303);
 for(int i=207;i<340;i++)game.collection.gallery[i]=1;
 game.list(Game::Album);show();capture(1610);
 game.action(Game::Item+3);show();capture(1611);
 game.action(Pc::ZoomIn);game.action(Pc::NormalMode);show();capture(1612);game.action(OCHA_ACT_BACK);
 game.action(Pc::AlbumPage+6);show();capture(1613);
 for(int id:{0,296,645}){
   game.list(Game::Inbox);game.select(id);game.action(Game::Explore);assert(game.fileIndex==0);
   if(id==296){
    for(int k=0;k<18;++k)game.action(Game::MoreText);
    assert(game.videoLine==29);
   }
   if(id==645)game.pc.previewSeconds=1;
   show();if(id==0)assert(cinema.texture&&cinema.route==arc.film(6));
   capture(id==645 ? 52045 : 1400+id);
   game.action(Game::BackToMail);
 }
 for (int id:{391,442,607}) {
   game.list(Game::Inbox);game.select(id);game.action(Game::Explore);
   assert(game.fileIndex==0);game.pc.previewSeconds=1;show();capture(108100+id);
   game.action(Game::NextFile);assert(game.fileIndex==1);show();capture(108800+id);
   if (id!=442) {
      game.action(Pc::PhoneApply);assert(game.fileMenu);show();capture(109600+id);
      game.action(OCHA_ACT_CONFIRM);assert(!game.fileMenu);show();capture(111000+id);
   }
   game.action(Game::BackToMail);assert(game.fileIndex<0);
 }
 game.list(Game::Album);
 game.select(527);
 show();capture(1450);
 game.list(Game::Forum);game.select(24);game.action(Game::ScrollPosts);
 for(int k=0;k<31;++k)game.tickPost(.25f);
 show();assert(game.scrolling&&playing);capture(1451);
 game.list(Game::Closed);
 assert(p.restore(arc,"",Bookmark{1}));
game.collection.tips.fill(0);
game.collection.wallpaper=0; // fresh prologue, before applying a wallpaper attachment
game.pc.recentTips.clear();
game.pc.reset();
set<int> sceneLines{4,8,10,11,20,32,35,45,50,59,75,97,99,104,107,108,119,120,143,144,146,148,156,161,164,165,171,173,183,185,187,189,190,196,204,207,209,210,212,216,217,218,227,230,239,250,252,255,270,282,300,319,332,341,342,344,349,350,351,352,353,354,355,360,361,362,371,373,374,438,502,512,528};
int tipsCaptured=0;
game.pc.enqueueNotice(36);game.pc.enqueueNotice(158);
assert(game.pc.noticeTip==36);
game.pc.nextNotice();assert(game.pc.noticeTip==158);
game.pc.nextNotice();assert(!game.pc.tipSeconds);
game.pc.quickTick=0;
for(int page=0;page<650 && p.script==12;++page) {
 if(!p.text.empty() && (sceneLines.contains(p.currentLine)||p.latestTip<arc.tips.size())){
   if (p.latestTip<arc.tips.size() && p.currentLine!=165 && p.currentLine!=232)
       game.pc.nextNotice();
   if (p.currentLine==232) game.pc.nextNotice();
   if (p.currentLine==341) game.pc.nextNotice();
   game.fade=p.scene.duration()?0.f:1.f;
   stage.captured=false;
   game.onPage(); game.pc.revealed=true;
   if (p.currentLine==4) {
       assert(game.entering()&&p.scene.fadeMs==266);
       show(0);capture(1920);
       game.fade=.875f;game.pc.cueTime=14;
       show(0);capture(1921);
   }
   if (p.currentLine==374) {
       assert(p.transition.cover==32&&p.transition.reveal==32&&p.waitTicks()==48);
       int k=0;
       for(float t:{29.f,53.f,95.f}) {
           game.pc.cueTime=t;show(0);capture(1937+k++);
       }
   }
   if (p.currentLine==32) {
       assert(p.transition.cover==32&&p.transition.reveal==32&&p.waitTicks()==48);
       int k=0;
       for(float t:{16.f,48.f,96.f}){
           game.pc.cueTime=t;
           show(0);capture(1922+k++);
       }
   }
   if(p.currentLine==342||p.currentLine==344||p.currentLine==239) {
       assert(game.entering()&&p.transition.ticks);
       game.pc.cueTime=p.transition.ticks*.5f+(game.windowSwap()?Game::windowOut:0);game.fade=.5f;
       show(0);capture(p.currentLine==239?1925:p.currentLine==342?1926:1927);
       if(arc.find("mask/2"))assert(game.wipeProgram && stage.captured);
   }
   if(p.currentLine==99)assert(p.transition.quake==24);
   cout<<"line "<<p.currentLine<<" bg="<<p.scene.background;
   for(auto &[slot,s]:p.scene.sprites)
     cout<<"("<<slot<<":"<<s.file<<" x"<<s.x<<" y"<<s.y<<" "<<s.width<<")";
   cout<<" tip "<<game.pc.noticeTip<<endl;
   if (p.currentLine >= 349 && p.currentLine <= 375) {
       if (p.currentLine==355)assert(p.waitTicks()==180&&p.handset.closeup&&p.videoLayer==6);
       if (p.currentLine==361)assert(!p.handset.closeup&&p.waitTicks()==210);
       cout << "wait " << p.currentLine << " = " << p.waitTicks() << endl;
       auto clock=game.pc.clock;
       if(p.currentLine==355) {
           show(0);stage.endFrame();
           show(.1003f);capture(1933);
           show(.06676f);capture(1934);
           show(.09997f);stage.endFrame();
           show(.1004f);capture(1935);
           game.finishLens();show(0);capture(1936);game.pc.cueTime=0;
       }
       for (int i=0;i<int(p.holds.size());++i) {
           if(p.currentLine==362)game.pc.clock=.03334f;
           game.pc.cueTime=float(i?p.holds[i-1].until:0);
           show();capture(3000+p.currentLine*10+i);
       }
       game.pc.clock=clock;
   }
   if (p.currentLine==512) {
       assert(p.holds.size()==6 && p.waitTicks()==720);
       for(int j=0;j<6;++j) {
           game.pc.cueTime=120.f*j;
           assert(game.currentPhone().draft==unsigned(2+j));
           show(0);capture(1950+j);
       }
   }
   if(game.entering()) game.finishLens();
   game.fade=1;
   if(p.currentLine>=340) game.pc.tipSeconds=0;
   if(p.currentLine==351) game.pc.clock=1.98f;
   if(p.currentLine==350) game.pc.clock=.13334f;
   show();capture(2000+p.currentLine);
   if (p.currentLine==227 || p.currentLine==252 || p.currentLine==438) {
       game.pc.force=true;game.automatic=2;
       show(0);capture(7000+p.currentLine);
       game.automatic=0;game.pc.force=false;
   }
   if(p.latestTip<arc.tips.size()&&tipsCaptured<6){show();capture(1900+tipsCaptured++);}
 }
 game.previous=p.scene;
 if(!p.step(p.choices.empty()?-1:0))break;
}
 // Keep original SC3 page IDs for the first branch, microwave timer,
 // manual replies and both flavors of @channel display.
 assert(p.restore(arc,"",Bookmark{1}));
 game.pc.reset();
 game.atTitle=false;
 game.collection.tips.fill(0);
 game.pc.recentTips.clear();
 game.pc.settings.autoSave=0;
 game.pc.settings.textSpeed=10;
 game.pc.settings.tips=1;
 set<unsigned> milestones{535,602,651,688,734,781,806,839,861,862,863,864,865,866,867,868,869,870,874,881,882,883,944,945,950,953,956,957,958,959,960,961,962,963,964,965,966,967,969,970,975,985,996,1012,1502,1503,1625,1651,1652,1653,1654,1655,1656,1657,1693,1912,2119,2222,2223};
 for (int i=0;i<2240 && !milestones.empty();++i) {
    unsigned page=p.mark.page;
    if (milestones.erase(page)) {
        // The controller resolves a free-phone SMS to the next dialogue
        // on the first frame. Preserve the separate old bookmark path for
        // the immediate choices and following page indices in this pass.
        auto pending=p.menu==Player::Menu::Letter ? make_unique<Player>(p) : nullptr;
        stage.captured=false;
        game.fade=1;game.elapsed=1000;
        game.onPage();
        if (page==869) {
            assert(game.entering() && game.currentPhone().screen==10);
            assert(game.running[2]=="se/158");
        }
        if (game.entering()) game.finishLens();
        if (page==869)assert(game.running[2].empty());
        game.pc.clock=0;
        game.pc.revealed=true;
        game.pc.tipSeconds=game.pc.quickTick=0;
        // PC capture timestamps fall on different entries of the
        // same FIFO as Ctrl runs past the queued SC3 notifications.
        static const map<unsigned,unsigned> tipAt={
           {602,50},{651,75},{688,69},{734,222},{781,222},{806,51},{839,218},
           {861,101},{862,20},{863,20},{864,5},{865,25},{866,208},{867,116},{868,112},{869,83},{870,132},{882,132},{883,157}
        };
        if(auto it=tipAt.find(page);it!=tipAt.end()) {
           game.pc.tipQueue.clear();game.pc.enqueueNotice(it->second);
           if (page==602)game.pc.quickTick=1.5;
        }
        if(page==651) {game.automatic=2;game.pc.force=true;}
        show(0);capture(3000+page);
        game.automatic=0;game.pc.force=false;
        if (page==867) {
            game.collection.wallpaper=1; // selected in the free-phone settings
            game.action(Pc::Handset);game.pc.opening=1;
            show(0);capture(4900);
            game.pc.enqueueNotice(112);
            game.pc.tipSeconds=.01f;
            bool ticking=false;
            game.tickDesktop(.02f,ticking);
            assert(ticking && game.pc.noticeTip==112);
            show(0);capture(4905);
            game.action(OCHA_ACT_CONFIRM);show(0);capture(4901);
            game.action(OCHA_ACT_RIGHT);show(0);capture(4906);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.pc.phone==Pc::Contacts);
            show(0);capture(4902);
            game.action(OCHA_ACT_DOWN);
            assert(game.visibleContacts()[game.pc.address]==3);
            show(0);capture(4903);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.pc.phonePopup==Pc::DialContact);
            show(0);capture(4904);
            game.action(Pc::PhoneReturn);
            game.closePhone();
        }
        if (page==869) {
            assert(p.handset.screen==11 && p.handset.raised && p.holds.size()==1);
            game.pc.cueTime=0;game.pc.cueTicks=float(p.waitTicks());
            game.pc.tipQueue.clear();game.pc.tipSeconds=0;game.pc.enqueueNotice(112);
            assert(game.currentPhone().screen==10);
            game.pc.clock=.075f;
            show(0);capture(4907);
            game.finishLens();
        }
        if (page==959 || page==1502) {
            game.action(Pc::Handset);
            game.pc.opening=1;show(0);capture(6000+page);
        }
        if (page==960 || page==1625) {
            game.action(Option+1);assert(game.pc.phonePopup==Pc::ConfirmReply);
            game.action(OCHA_ACT_CONFIRM);assert(game.composing==1);
            show(0);capture(6000+page);
            game.action(Game::Edit);assert(game.composing<0);
        }
        if (page==882) {
            game.pc.enqueueNotice(95);
            game.pc.nextNotice();
            assert(p.handset.screen==23 && game.focus==0);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.digits=="1");show(0);capture(4910);
            game.action(OCHA_ACT_RIGHT);show(0);capture(4911);
            game.action(OCHA_ACT_CONFIRM);show(0);capture(9012);
            game.action(OCHA_ACT_UP);show(0);capture(4913);
            assert(game.focus==10);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.digits=="120");
            show(0);capture(6000+page);
            game.action(OCHA_ACT_RIGHT);
            assert(game.focus==11);show(0);capture(4914);
            game.action(OCHA_ACT_RIGHT);assert(game.focus==9);show(0);capture(4915);
            game.action(OCHA_ACT_LEFT);game.action(OCHA_ACT_BACK);
            assert(game.digits=="12" && game.focus==11);
            show(0);capture(4916);
            game.pc.enqueueNotice(170);game.pc.nextNotice();
            game.action(OCHA_ACT_RIGHT);game.action(OCHA_ACT_CONFIRM);
            assert(game.digits=="12*");show(0);capture(4917);
            auto beforeTimer=make_unique<Player>(p);
            game.action(OCHA_ACT_CONFIRM);
            assert(p.currentLine==105 && p.timerInput=="12**");
            if(game.entering())game.finishLens();
            game.pc.revealed=true;game.fade=1;
            show(0);capture(4918);
            p=std::move(*beforeTimer);
            game.onPage();game.focus=0;
            show(0);capture(4919);
        }
        if(page==1653 || page==2223) {
            assert(game.inForum());
            game.action(Game::NextPost);
            show(0);capture(6000+page);
        }
        if(pending) {
            assert(p.available==pending->target && p.menu==Player::Menu::None);
            game.closePhone();
            p=std::move(*pending);
        }
    }
    game.previous=p.scene;
    if (!p.step(p.choices.empty()?-1:0))break;
 }
 assert(milestones.empty());
 // Capture a second trip through the same chapter with already-read
 // lines. On the PC, Ctrl reaches the in-scene phone prompt at line 84.
 game.pc.reset();game.list(Game::Closed);
 game.atTitle=false;
 game.pc.settings.autoSave=0;
 game.pc.settings.textSpeed=10;
 game.collection.wallpaper=1;
 assert(p.restore(arc,"",Bookmark{1}));
 auto cleanFrame=[&](int shot){
    game.pc.tipQueue.clear();game.pc.tipSeconds=game.pc.quickTick=0;
    show(0);capture(shot);
 };
 while(p.mark.page<=914) {
    unsigned page=p.mark.page;
    if(page==639 || page==668 || page==835 || page==914 || page==867) {
        game.fade=1;game.elapsed=1000;stage.captured=false;
        game.onPage();
        if(game.entering()) game.finishLens();
        game.pc.clock=0;game.pc.revealed=true;
        if(page==867) {
            auto beforeCtrl=make_unique<Player>(p);
            OchaEvent ctrl{};
            ctrl.action=Pc::HoldSkip;
            ctrl.phase=OCHA_PHASE_DOWN;
            game.onInput(nullptr,&ctrl);
            for(int i=0;i<5 && game.automatic;++i)game.onTimer(nullptr,nullptr);
            assert(!game.automatic && !game.pc.force && p.currentLine==84);
            game.pc.revealed=true;
            cleanFrame(7900);
            game.action(Pc::Handset);
            game.pc.opening=1;
            cleanFrame(7901);
            int id=7902;
            for(int cmd:array<int,5>{OCHA_ACT_CONFIRM,OCHA_ACT_RIGHT,OCHA_ACT_CONFIRM,OCHA_ACT_DOWN,OCHA_ACT_CONFIRM}) {
                game.action(cmd);
                cleanFrame(id++);
            }
            assert(game.pc.phonePopup==Pc::DialContact);
            game.action(OCHA_ACT_CONFIRM);
            assert(p.currentLine==86 && game.entering() && game.currentPhone().screen==10);
            game.pc.clock=0;
            cleanFrame(7907);
            game.finishLens();
            p=std::move(*beforeCtrl);game.onPage();
        } else {
            game.automatic=2;game.pc.force=true;
            game.pc.skipTicks=3;
            cleanFrame(8000+page);
            game.automatic=0;game.pc.force=false;
        }
    }
    game.previous=p.scene;
    assert(p.step(p.choices.empty()?-1:0));
 }
 // Check a delayed reply before the branch expires while the elevator
 // is on screen. The letter stays tied to this specific scene and line.
 game.pc.reset();game.list(Game::Closed);game.atTitle=false;
 game.automatic=0;game.pc.settings.autoSave=0;game.pc.settings.textSpeed=10;
 game.collection.wallpaper=1;
 assert(p.restore(arc,"",StoryMark::start(1866)));
 while(p.menu!=Player::Menu::Letter) {assert(p.mark.page<980 && p.step(p.choices.empty()?-1:0));}
 game.onPage();
 game.deferIncoming(2,true);
 game.automatic=0;game.pc.force=false;
 assert(p.currentLine==14 && p.menu==Player::Menu::None);
 game.previous=p.scene;
 assert(p.step() && p.currentLine==15);
 game.fade=1;game.elapsed=1000;stage.captured=false;
 game.onPage();
 if(game.entering())game.finishLens();
 game.pc.revealed=true;game.pc.clock=0;game.pc.smsAlert=0;
 game.pc.unreadTime=2;
 game.pc.settings.textSpeed=7;game.pc.settings.sync=0;
 game.pc.revealed=false;
 game.action(Pc::Handset);game.pc.opening=1;
 bool ink=false;
 game.tickDesktop(16.f/60-.02f,ink);game.tickDesktop(.02f,ink);
 assert(!game.pc.revealed && game.pc.letterAlpha(8)==255 &&
        game.pc.letterAlpha(9)==224 && game.pc.letterAlpha(15)==32 && game.pc.letterAlpha(16)==0);
 cleanFrame(8100);
 game.tickDesktop(.25f,ink);game.tickDesktop(.25f,ink);
 assert(game.pc.revealed);
 game.pc.settings.textSpeed=10;
 game.pc.unreadTime=0;
 game.action(OCHA_ACT_CONFIRM);assert(game.tab==Game::Inbox && game.rows[0]==388);
 cleanFrame(8101);
 game.action(OCHA_ACT_CONFIRM);assert(p.menu==Player::Menu::Reply && p.target==388);
 cleanFrame(8102);
 game.action(OCHA_ACT_DOWN);
 assert(!game.focus);
 cleanFrame(8103);
 game.action(OCHA_ACT_DOWN);
 assert(game.focus==1);
 cleanFrame(8104);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmReply);
 cleanFrame(8105);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.composing==1);
 cleanFrame(8106);
 game.action(OCHA_ACT_BACK);
 assert(game.composing<0 && game.focus==1);
 cleanFrame(8107);
 game.action(OCHA_ACT_UP);
 cleanFrame(8108);
 game.action(OCHA_ACT_CONFIRM);
 cleanFrame(8109);
 game.action(OCHA_ACT_CONFIRM);
 assert(!game.composing);
 cleanFrame(8110);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmSend);
 cleanFrame(8111);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::Sending);
 bool ticking=false;
 for(int i=0;i<8;i++) {
    assert(game.pc.phonePopup==Pc::Sending);
    game.pc.clock=i*.25f;
    if(i==0 || i==1 || i==4 || i==5)cleanFrame(8112+i);
    game.tickPhone(.25f,ticking);
 }
 assert(game.pc.phonePopup==Pc::Sending && p.phone.has(388,4) && p.phone.has(389,0));
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.detail==388 && p.menu==Player::Menu::None);
 for(int k=0;k<6;++k) {
    assert(p.script==16 && p.currentLine==15 && !p.text.empty());
    game.pc.clock=0;
    if(k==5)game.tickPhone(.2f,ticking);
    cleanFrame(8120+k);
    if(k<5)game.action(OCHA_ACT_BACK);
 }
 assert(!game.mobilePanel() && game.isReading());
 game.action(OCHA_ACT_CONFIRM);
 assert(p.currentLine==16);

 // Ctrl visits these two positions with the message box visible
 // one tick before text, including a TIP that spans the scene cut.
 auto afterLift = [&](unsigned at, int image, int tip=-1,int skipTicks=1) {
    while(p.mark.page<at) assert(p.step());
    assert(p.mark.page==at && p.script>=16 && p.script<=19);
    game.fade=1;game.elapsed=0;stage.captured=false;
    game.onPage();
    if (game.entering()) game.finishLens();
    game.pc.force=skipTicks>=0;game.automatic=skipTicks>=0?2:0;game.pc.skipTicks=float(max(0,skipTicks));
    game.pc.clock=.39f;game.pc.revealed=true;
    game.pc.quickTick=game.pc.tipSeconds=0;game.pc.tipQueue.clear();
    if (tip>=0) game.pc.enqueueNotice(tip);
    show(0);capture(image);
    game.pc.force=false;game.automatic=0;
 };
 afterLift(1020,71021);
 afterLift(1096,71096,179);
 afterLift(1142,71143,38);
 afterLift(1160,61161,85,0);
 afterLift(1250,8313,89,-1);
 game.pc.settings.textSpeed=0;
 game.pc.revealed=false;game.pc.letterTime=0;
 game.tickDesktop(4.f/60,ink);show(0);capture(8310);
 game.pc.letterTime=9.f/6;
 game.tickDesktop(0,ink);show(0);capture(8311);
 game.pc.letterTime=19.f/6;
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.revealed && game.pc.fillTime==0);
 game.tickDesktop(7.f/60,ink);show(0);capture(8312);
 assert(game.pc.letterAlpha(0)==255 && game.pc.letterAlpha(8)==224);
 game.tickDesktop(1.f/60,ink);
 game.pc.settings.textSpeed=10;
 afterLift(1313,61314,102,0);
 afterLift(1391,71392,216);
 afterLift(1445,8314,13,-1);
 afterLift(1479,61480,13,0);
 afterLift(1486,61487,10,0);
 afterLift(1490,71491,10);
 game.previous=p.scene;stage.captured=false;
 assert(p.step()&&p.currentLine==14&&p.transition.group);
 game.fade=0;game.elapsed=0;game.onPage();
 game.pc.tipQueue.clear();game.pc.tipSeconds=0;game.pc.enqueueNotice(10);
 assert(game.entering());
 for(int k=0;k<2;k++){
    int tick=k?14:6;
    game.fade=tick/32.f;game.pc.cueTime=float(tick);
    show(0);capture(8446+k);
 }
 game.finishLens();
 // Seed 1866 places the second message at the same SC3 position as
 // the PC run, during the close-up of the landlord (019, message 19).
 while(p.menu!=Player::Menu::Letter)assert(p.mark.page<1503 && p.step());
 assert(p.target==391 && p.currentLine==18);
 game.onPage();game.deferIncoming(2,true);
 assert(p.script==19 && p.currentLine==19 && p.available==391);
 game.fade=1;game.elapsed=0;stage.captured=false;
 if(game.entering())game.finishLens();
 game.pc.quickTick=0;game.pc.revealed=true;
 game.pc.smsAlert=2;game.pc.unreadTime=1.5f;
 auto phoneFrame=[&](int id,int tip=149) {
    game.pc.tipQueue.clear();game.pc.tipSeconds=0;
    if(tip>=0)game.pc.enqueueNotice(tip);
    show(0);capture(id);
 };
 game.pc.clock=.39f;
 game.automatic=2;game.pc.force=true;game.pc.skipTicks=1;
 phoneFrame(8350,10);
 game.automatic=0;game.pc.force=false;game.elapsed=5000;
 phoneFrame(8351);
 game.action(Pc::Handset);
 game.pc.opening=.9f;phoneFrame(83515);
 game.pc.opening=1;
 game.pc.smsAlert=game.pc.unreadTime=0;
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.rows[0]==391);
 phoneFrame(8352);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.menu==Player::Menu::Reply && p.target==391 && game.focus==2);
 phoneFrame(8353);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::OpenAttachment);
 phoneFrame(8354);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.fileIndex==0);
 game.pc.previewSeconds=13.f/60;
 phoneFrame(83545,149);
 game.pc.previewSeconds=2;
 phoneFrame(8355,135);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.fileIndex==1 && !game.fileMenu);
 phoneFrame(8356,135);
 game.action(OCHA_ACT_BACK);
 assert(game.fileIndex<0 && p.menu==Player::Menu::Reply);
 game.tickPhone(13.f/60,ink);
 phoneFrame(83565,135);
 game.tickPhone(.25f,ink);game.tickPhone(.1f,ink);
 assert(game.pc.photoReturn==0);
 phoneFrame(8357,135);
 game.action(OCHA_ACT_DOWN);
 assert(!game.focus);
 phoneFrame(8358,135);
 game.action(OCHA_ACT_DOWN);
 assert(game.focus==1);
 phoneFrame(8359,135);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmReply);
 phoneFrame(8360,135);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.composing==1);
 phoneFrame(8361,135);
 game.action(OCHA_ACT_BACK);
 game.action(OCHA_ACT_CONFIRM);
 game.action(OCHA_ACT_DOWN);
 assert(game.pc.phoneChoice==1 && game.focus==1);
 phoneFrame(8362,136);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.fileIndex==0 && !game.fileMenu);
 game.pc.previewSeconds=2;
 phoneFrame(8363,136);
 game.action(OCHA_ACT_RIGHT);assert(game.fileIndex==0);
 game.action(OCHA_ACT_LEFT);assert(game.fileIndex==0);
 game.action(OCHA_ACT_CONFIRM);assert(game.fileIndex==1);
 phoneFrame(8364,136);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.focus==1 && game.fileIndex<0 && !game.fileMenu);
 game.tickPhone(.25f,ink);phoneFrame(8365,136);
 game.tickPhone(.25f,ink);game.tickPhone(.1f,ink);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(8366,151);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(8367,151);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(8368,151);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::Sending);
 for(int i=0;i<5;i++) {
    game.pc.clock=i*.25f;
    phoneFrame(8370+i,151);
    game.tickPhone(.25f,ink);
 }
 game.action(OCHA_ACT_CONFIRM);
 assert(p.phone.has(391,4) && p.currentLine==19 && p.menu==Player::Menu::None);
 phoneFrame(8375,55);
 game.action(OCHA_ACT_BACK);phoneFrame(8376,55);
 for(int i=0;i<4;i++)game.action(OCHA_ACT_BACK);
 assert(game.isReading());
 assert(game.pc.closing==1);
 game.tickPhone(8.f/60,ink);
 phoneFrame(8377,55);
 game.tickPhone(2.1f/60,ink);assert(!game.pc.closing);
 auto workshop=[&](unsigned line) {
    game.previous=p.scene;stage.captured=false;
    assert(p.step());
    assert(p.script==19 && p.currentLine==line);
    game.fade=p.scene.duration()?0:1;
    game.elapsed=0;
    game.onPage();game.pc.revealed=true;game.pc.clock=.39f;
    game.pc.quickTick=0;
 };
 auto pan=[&](int tick,int id,int tip=-1) {
    assert(game.entering() && p.transition.moveTicks==64);
    game.fade=tick/64.f;
    game.pc.cueTime=float(tick);
    phoneFrame(id,tip);
 };
 workshop(20);if(game.entering())game.finishLens();phoneFrame(8383,40);
 workshop(21);if(game.entering())game.finishLens();phoneFrame(8385,40);
 workshop(22);
 assert(p.planes[0].id==23 && p.planes[0].offsetX==640 && p.planes[0].sourceW==640);
 pan(22,8387,57);pan(50,8388,57);
 game.finishLens();phoneFrame(8390,57);
 workshop(23);pan(32,8394);game.finishLens();phoneFrame(8396,-1);
 workshop(24);pan(4,8399);pan(14,8400);pan(30,8401);pan(46,8402);
 game.finishLens();phoneFrame(8404,-1);
 workshop(25);if(game.entering())game.finishLens();
 assert(p.planes[0].offsetX==160 && p.planes[0].sourceW==960);
 auto workshopUntil=[&](unsigned line) {
    while(p.currentLine<line){workshop(p.currentLine+1);if(game.entering())game.finishLens();}
 };
 workshopUntil(54);
 game.automatic=2;game.pc.force=true;game.pc.skipTicks=3;
 phoneFrame(8506,-1);
 workshopUntil(73);
 assert(p.scene.sprites.at(-2).file=="negative/23");
 game.pc.skipTicks=1;
 game.pc.tipQueue.clear();game.pc.tipSeconds=0;game.pc.enqueueNotice(78);
 game.pc.tipSeconds=6.f/60;show(0);capture(8507);
 workshopUntil(114);
 game.automatic=0;game.pc.force=false;
 game.pc.settings.textSpeed=2;game.pc.revealed=false;game.pc.letterTime=0;
 game.tickDesktop(0,ink);phoneFrame(8508,78);
 game.pc.revealed=true;game.pc.tipSeconds=8.f/60;show(0);capture(8510);
 game.pc.settings.textSpeed=10;
 while(p.menu!=Player::Menu::Letter) assert(p.script<=20 && p.mark.page<1630 && p.step());
 assert(p.target==473 && p.script==20);
 game.onPage();game.deferIncoming(0,false);
 assert(p.script==20 && p.currentLine==0 && p.available==473 && p.transition.reveal==128);
 game.automatic=0;game.pc.force=false;
 game.pc.tipSeconds=0;game.pc.tipQueue.clear();game.pc.quickTick=0;
 game.pc.clock=.39f;game.elapsed=0;
 assert(game.entering());
 for(auto [tick,id]:{pair{6,8515},pair{14,8516},pair{34,8517},pair{64,8518},pair{78,8519},pair{94,8520}}) {
    game.pc.cueTime=float(p.waitTicks()+p.transition.cover+tick);
    show(0);capture(id);
 }
 assert(game.windowEntrance());
 game.pc.smsAlert=0;game.pc.unreadTime=1.5f;
 for(auto [tick,id]:{pair{3,8522},pair{8,8523}}) {
    game.pc.cueTime=game.pc.cueTicks-16+tick;show(0);capture(id);
 }
 game.finishLens();game.pc.revealed=true;
 game.pc.smsAlert=game.pc.unreadTime=0;
 phoneFrame(8525,-1);
 game.previous=p.scene;stage.captured=false;
 assert(p.step() && p.currentLine==1 && p.available==473);
 game.onPage();
 if(game.entering())game.finishLens();
 game.pc.revealed=true;game.pc.clock=.39f;
 game.pc.unreadTime=1.5f;
 game.pc.settings.textSpeed=7;game.pc.letterTime=0;game.pc.revealed=false;
 game.tickDesktop(14.f/60,ink);
 phoneFrame(8526,-1);
 game.pc.settings.textSpeed=10;game.pc.revealed=true;
 game.action(Pc::Handset);game.pc.opening=1;
 game.pc.unreadTime=0;
 phoneFrame(8527,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.rows[0]==473);
 phoneFrame(8528,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.menu==Player::Menu::Reply && p.target==473 && game.focus==3);
 phoneFrame(8529,-1);
 for(int i=0;i<3;i++) {
    game.action(OCHA_ACT_DOWN);
    assert(game.focus==i);
    phoneFrame(8530+i,-1);
 }
 for(int i=2;i>=0;i--) {
    int first=8533+4*(2-i);
    if(i!=2) {
        game.action(OCHA_ACT_UP);
        assert(game.focus==i);
        phoneFrame(first-1,-1);
    }
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup==Pc::ConfirmReply);
    phoneFrame(first,-1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.composing==i && p.replies[i]==unsigned(474+i));
    phoneFrame(first+1,-1);
    if(i) {
        game.action(OCHA_ACT_BACK);
        assert(game.focus==i && game.composing<0);
        phoneFrame(first+2,-1);
    }
 }
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmSend);
 phoneFrame(8543,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::Sending);
 for(int i=0;i<5;i++) {
    game.pc.clock=i*.25f;
    phoneFrame(8544+i,-1);
    game.tickPhone(.25f,ink);
 }
 game.action(OCHA_ACT_CONFIRM);
 assert(p.phone.has(473,4) && p.currentLine==1 && p.menu==Player::Menu::None);
 phoneFrame(8549,-1);
 game.action(OCHA_ACT_BACK);phoneFrame(8550,-1);
 for(int i=0;i<4;i++){
    game.action(OCHA_ACT_BACK);
    if(i<3) phoneFrame(8551+i,-1);
 }
 assert(game.isReading());
 game.tickPhone(.2f,ink);
 phoneFrame(8554,-1);
 auto street=[&](int line) {
    while(int(p.currentLine)<line){
        game.previous=p.scene;stage.captured=false;
        assert(p.step() && p.script==20 && p.menu==Player::Menu::None);
        game.fade=game.automatic!=2 && p.scene.duration()?0:1;
        game.elapsed=0;game.onPage();
        if(game.entering())game.finishLens();
        game.pc.revealed=true;game.pc.clock=.39f;game.pc.quickTick=0;
    }
 };
 street(12);phoneFrame(8560,-1);
 street(15);phoneFrame(8561,197);
 street(20);
 game.automatic=2;game.pc.force=true;game.pc.skipTicks=3;
 game.pc.tipQueue.clear();game.pc.tipSeconds=0;game.pc.enqueueNotice(197);
 assert(game.pc.tipOffsetTicks()==16);
 game.pc.tipSeconds-=8.f/60;assert(game.pc.tipOffsetTicks()==8);
 show(0);capture(8555);
 game.pc.force=false;game.automatic=0;
 street(21);phoneFrame(8562,67);
 street(24);phoneFrame(8563,103);
 assert(p.step() && p.menu==Player::Menu::Forum && p.target==0);
 game.onPage();
 assert(game.inForum() && !game.sheet && game.postMove.opening==32);
 game.tickForum(.25f);game.tickForum(.25f);game.tickForum(.1f);
 assert(!game.postMove.opening);
 phoneFrame(8600,-1);
 game.action(OCHA_ACT_DOWN);
 assert(game.sheet==1);
 phoneFrame(8601,-1);
 game.action(OCHA_ACT_UP);
 assert(!game.sheet);
 // A held Ctrl travels through the long pages. Releasing the key
 // must keep the same row; Up/Down repeat, but Left and Right do not.
 OchaEvent forumKey{};
 auto boardKey=[&](int cmd,int phase) {
    forumKey.action=cmd;forumKey.phase=phase;
    game.onInput(nullptr,&forumKey);
 };
 boardKey(Pc::HoldSkip,OCHA_PHASE_DOWN);
 game.tickForum(2.f/60);
 assert(game.pc.force && game.boardId==1 && game.sheet==0);
 game.tickForum(4.f/60);phoneFrame(91556,197);
 game.tickForum(7.f/60);
 assert(game.pc.force && game.boardId==2);
 game.tickForum(5.f/60);
 boardKey(Pc::HoldSkip,OCHA_PHASE_UP);
 assert(!game.pc.force && game.sheet==5);
 phoneFrame(91557,197);
 boardKey(OCHA_ACT_UP,OCHA_PHASE_DOWN);
 game.tickForum(5.f/60);
 boardKey(OCHA_ACT_UP,OCHA_PHASE_UP);
 assert(game.sheet==3);
 phoneFrame(91559,197);
 game.action(OCHA_ACT_LEFT);
 assert(game.sheet==3);
 phoneFrame(91560,67);
 game.action(OCHA_ACT_UP);game.action(OCHA_ACT_UP);game.action(OCHA_ACT_UP);
 assert(game.sheet==0);
 phoneFrame(91563,67);
 game.action(OCHA_ACT_DOWN);assert(game.sheet==1);
 phoneFrame(91564,67);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.sheet==1 && game.postMove.target==12);
 game.tickForum(11.f/60);
 assert(game.sheet==12);
 phoneFrame(91565,67);
 game.action(OCHA_ACT_CONFIRM);game.tickForum(1.f/60);
 assert(game.sheet==13);
 game.action(OCHA_ACT_BACK);
 assert(game.boardId==2 && game.sheet==13);
 phoneFrame(91566,43);
 auto switchPost=[&](unsigned thread) {
    game.action(OCHA_ACT_CONFIRM);
    assert(game.boardId==thread && !game.sheet && game.postMove.changing());
    assert(p.transition.cover==32 && p.transition.reveal==32);
 };
 auto forumFade=[&](int tick,int id,int tip) {
    assert(game.postMove.changing());
    game.postMove.fade=float(tick);
    phoneFrame(91000+id,tip);
 };
 switchPost(3);
 forumFade(4,569,43);forumFade(14,570,43);forumFade(28,571,43);
 forumFade(35,572,43);forumFade(49,573,43);forumFade(61,574,43);
 game.tickForum(3.f/60);
 assert(!game.postMove.changing());
 phoneFrame(91575,43);
 game.action(OCHA_ACT_CONFIRM);
 game.tickForum(1.f/60);assert(game.sheet==1);phoneFrame(91576,43);
 game.tickForum(4.f/60);assert(game.sheet==5);phoneFrame(91577,43);
 game.tickForum(5.f/60);assert(game.sheet==10);phoneFrame(91578,43);
 game.action(OCHA_ACT_CONFIRM);game.tickForum(8.f/60);
 assert(game.sheet==14);phoneFrame(91579,43);
 switchPost(4);forumFade(26,580,103);forumFade(61,581,103);
 game.tickForum(4.f/60);
 phoneFrame(91582,103);
 game.action(OCHA_ACT_CONFIRM);game.tickForum(8.f/60);
 assert(game.sheet==7);phoneFrame(91583,103);
 auto settleThread=[&](int index,int shot) {
    switchPost(index);
    for(int i=0;i<5;i++)game.tickForum(.25f);
    assert(!game.postMove.changing());
    phoneFrame(shot,207);
 };
 switchPost(5);forumFade(63,584,207);game.tickForum(.1f);
 settleThread(6,91585);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.menu==Player::Menu::None && p.currentLine==25 && p.handset.raised);
 assert(!p.handset.screen && p.transition.closeBoard==32 && game.entering());
 for(auto [t,id]:{pair{3,91589},pair{11,91590},pair{27,91591}}) {
    game.pc.cueTime=float(t);
    phoneFrame(id,207);
 }
 assert(game.windowEntrance() && game.pc.cueTicks==48);
 game.pc.quickTick=0;
 game.pc.cueTime=34;phoneFrame(91592,207);
 game.pc.cueTime=42;phoneFrame(91593,198);
 game.finishLens();game.pc.settings.textSpeed=7;game.pc.letterTime=0;game.pc.revealed=false;
 game.tickDesktop(0,ink);phoneFrame(91594,198);game.pc.settings.textSpeed=10;
 street(26);
 game.automatic=2;game.pc.force=true;
 street(27);assert(p.transition.foldPhone && game.pc.closing==1);
 street(28);game.pc.skipTicks=3;
 game.tickPhone(1.f/60,ink);phoneFrame(91595,198);
 street(37);game.pc.skipTicks=3;
 game.tickPhone(7.f/60,ink);phoneFrame(91596,198);
 game.tickPhone(.25f,ink);assert(!game.pc.closing);
 street(51);game.pc.skipTicks=3;
 phoneFrame(91597,198);
 street(59);game.automatic=0;game.pc.force=false;
 phoneFrame(91599,198);
 assert(!p.offers().empty());
 game.action(Pc::Handset);
 assert(game.pc.phone==Pc::Standby);
 for(int i=0;i<10;i++) {
    game.pc.opening=(i+.01f)/10;
    phoneFrame(92000+i,i<=2?198:105);
 }
 game.pc.opening=1;phoneFrame(91604,105);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(91606,105);
 game.action(OCHA_ACT_RIGHT);phoneFrame(91607,105);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(91608,105);
 game.action(OCHA_ACT_DOWN);phoneFrame(91609,105);
 game.action(OCHA_ACT_DOWN);phoneFrame(91610,105);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::NoPopup && game.pc.address==2);
 phoneFrame(91611,31);
 game.action(OCHA_ACT_UP);phoneFrame(91612,31);
 game.action(OCHA_ACT_UP);phoneFrame(91613,31);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::DialContact);
 phoneFrame(91614,31);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.script==20&&p.currentLine==65&&p.handset.screen==11&&game.activeHold()&&game.activeHold()->pose.screen==10);
 for(int i=0;i<8;i++){
    game.pc.cueTime=10+2*i;game.pc.clock=(i+.1f)/30;phoneFrame(92100+i,31);
 }
 game.finishLens();game.pc.revealed=true;game.pc.clock=.39f;
 game.pc.quickTick=0;
 assert(game.callWindow());
 auto alternateSpeech=[&](int first,int tip) {
    assert(game.callWindow() && !p.text.empty());
    Player restored;
    assert(restored.restore(arc,"",p.mark));
    assert(restored.window==p.window && restored.text==p.text &&
           restored.handset.screen==p.handset.screen && restored.currentLine==p.currentLine);
    game.pc.revealed=false;game.pc.settings.textSpeed=7;
    game.pc.letterTime=0;
    assert(game.layoutWords() && !game.pc.edges.empty());
    game.pc.lettersPerTick=.5f;
    for(int i=0;i<3;i++) {
        game.pc.letterTime=float(i)*2;
        phoneFrame(first+i,tip);
    }
    game.pc.revealed=true;game.pc.settings.textSpeed=10;
    game.pc.fillTime=Pc::inkTicks;
    phoneFrame(first+3,tip);
 };
 alternateSpeech(91619,211);
 street(66);assert(!game.callWindow());phoneFrame(91630,202);
 street(67);alternateSpeech(91636,-1);
 street(68);assert(!game.callWindow());phoneFrame(91643,-1);
 street(69);assert(game.callWindow());phoneFrame(91645,-1);
 game.automatic=2;game.pc.force=true;
 street(73);game.pc.skipTicks=3;phoneFrame(91646,-1);
 // The phone call is followed by two alternating picture slots.
 // Resetting their transforms does not discard either resident image.
 auto walk=[&](unsigned segment,unsigned line) {
    while(p.script!=segment || p.currentLine!=line) {
        game.previous=p.scene;stage.captured=false;
        assert(p.step() && p.script<=segment && p.mark.page<2570 && p.menu==Player::Menu::None);
        game.fade=game.automatic!=2 && p.scene.duration()?0:1;
        game.elapsed=0;game.onPage();
        if(game.entering())game.finishLens();
        game.pc.revealed=true;game.pc.clock=.39f;game.pc.quickTick=0;
    }
 };
 auto city=[&](int line,int shot,int tip,int ticks) {
    walk(21,line);game.pc.skipTicks=ticks;
    if(shot)phoneFrame(91000+shot,tip);
 };
 walk(20,78);game.automatic=0;game.pc.force=false;
 assert(p.step() && p.script==21 && p.currentLine==0);
 game.fade=1;stage.captured=false;game.onPage();
 game.pc.cueTime=p.transition.calendarAt;phoneFrame(91647,165);
 game.finishLens();game.automatic=2;game.pc.force=true;
 city(0,648,165,0);
 city(22,649,165,3);
 city(29,650,165,0);
 city(48,651,-1,3);
 city(82,652,-1,3);
 city(110,653,221,3);
 assert(p.planes[1].y==-5);
 city(129,654,221,0);
 city(143,655,221,0);
 city(148,0,-1,0);
 assert(p.planes[1].visible && p.planes[1].id==196);
 city(150,0,-1,0);
 assert(p.planes[0].visible && p.planes[0].id==42 && p.planes[0].sourceW==960);
 city(162,656,221,1);
 city(170,658,200,3);
 city(180,659,200,3);
 city(192,0,-1,1);
 game.automatic=0;game.pc.force=false;
 game.pc.settings.textSpeed=7;game.pc.revealed=false;
 game.pc.letterTime=0;game.tickDesktop(0,ink);phoneFrame(91661,200);
 game.pc.settings.textSpeed=10;game.pc.revealed=true;
 game.automatic=2;game.pc.force=true;
 city(195,664,200,1);
 city(199,665,167,0);
 city(203,0,167,3);
 game.automatic=0;game.pc.force=false;
 assert(!p.offers().empty());
 game.action(Pc::Handset);game.pc.opening=1;
 phoneFrame(91668,167);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(91669,167);
 game.action(OCHA_ACT_RIGHT);phoneFrame(91670,167);
 game.action(OCHA_ACT_CONFIRM);phoneFrame(91671,167);
 assert(game.pc.address==0 && !game.addressActions().empty());
 auto firstAddressee=game.addressActions().front();
 assert(firstAddressee.flag==55);
 game.action(OCHA_ACT_CONFIRM);assert(game.pc.phonePopup==Pc::DialContact);
 phoneFrame(91672,167);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.script==21 && p.currentLine==229 && p.handset.screen==9);
 assert(game.activeHold() && game.activeHold()->pose.screen==22);
 game.pc.cueTime=30;phoneFrame(91673,167);
 game.finishLens();game.pc.revealed=true;
 for(int i=0;i<8;i++){
    game.pc.clock=(i+.1f)/30;phoneFrame(92200+i,167);
 }
 game.previous=p.scene;game.elapsed=0;stage.captured=false;
 assert(p.step() && p.script==21 && p.currentLine==230);
 game.fade=p.scene.duration()?0:1;game.onPage();game.pc.clock=.39f;
 assert(game.activeHold() && game.activeHold()->pose.screen==24);
 assert(game.foldAfterSend() && game.pc.cueTicks>=75);
 game.pc.quickTick=0;
 game.pc.cueTime=20;phoneFrame(91681,-1);
 game.pc.cueTime=67;phoneFrame(91684,-1);
 game.finishLens();game.pc.revealed=true;phoneFrame(91689,-1);
 game.automatic=2;game.pc.force=true;game.pc.skipTicks=3;
 city(231,690,-1,3);city(234,691,-1,3);city(246,692,-1,3);city(254,693,-1,3);
 walk(22,0);game.pc.skipTicks=0;phoneFrame(91694,-1);
 walk(22,3);game.pc.skipTicks=0;phoneFrame(92303,-1);
 walk(22,7);game.pc.skipTicks=0;phoneFrame(91695,-1);
 // The next letter arrives during the exchange at MayQueen.
 auto cafe=[&](int line,int image,int tip,int ticks=3,bool incoming=false) {
    walk(22,line);game.pc.skipTicks=ticks;
    game.pc.smsAlert=incoming ? 1.2f:0;
    game.pc.unreadTime=0;
    phoneFrame(image,tip);
 };
 cafe(24,91696,58,1);
 cafe(29,92329,58,1);
 cafe(34,92334,58,1);
 walk(22,39);
 assert(p.step() && p.menu==Player::Menu::Letter && p.target==477);
 game.onPage();game.deferIncoming(2,true);
 assert(p.currentLine==40 && p.available==477);
 game.automatic=2;game.pc.force=true;
 cafe(49,91697,58,3,true);
 cafe(58,92358,58,1,true);cafe(60,92360,58,1,true);
 cafe(61,91698,58,1,true);cafe(67,92367,58,1,true);
 cafe(72,92372,58,1,true);
 cafe(80,91699,-1,0,true);
 cafe(91,92491,56,1,true);cafe(94,92494,56,1,true);cafe(97,92497,56,1,true);
 cafe(99,92499,56,1,true);
 game.pc.tipSeconds=3-6.f/60;show(0);capture(91720);
 cafe(100,91700,56,1,true);
 cafe(108,91701,56,1);
 game.automatic=0;game.pc.force=false;
 walk(22,110);assert(p.actors[0].y==280);game.pc.settings.textSpeed=7;
 game.pc.unreadTime=game.pc.smsAlert=0;
 game.pc.letterTime=0;game.pc.revealed=false;
 game.tickDesktop(0,ink);phoneFrame(91702,56);
 assert(game.pc.edges.size()>=16);
 auto speak=[&](int id,float letters,int tip=-1) {
    game.pc.letterTime=letters;phoneFrame(91000+id,tip);
 };
 speak(703,2.4f,56);
 game.action(Pc::Handset);game.pc.opening=.9f;
 speak(704,3.8f,56);
 game.pc.opening=1;
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.rows.front()==477);
 speak(705,5.1f,56);
 game.pc.tipSeconds=10.f/60;show(0);capture(91721);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.menu==Player::Menu::Reply && p.target==477 && p.replies.size()==1);
 assert(game.writesText() && !game.pc.revealed && p.browsing);
 float initial=game.pc.letterTime;
 game.tickDesktop(1.f/60,ink);
 assert(game.pc.letterTime>initial);
 speak(706,6.7f);
 game.action(OCHA_ACT_DOWN);assert(!game.focus);
 speak(707,8.7f);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmReply);speak(708,10.1f);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.composing==0);speak(709,11.8f);
 speak(710,14.3f);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::ConfirmSend);speak(711,15.6f);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::Sending);
 game.pc.revealed=true;game.pc.settings.textSpeed=10;
 for (int t=0;t<=4;++t) {
    game.pc.clock=t*.25f;phoneFrame(91712+t,-1);
    game.tickPhone(.25f,ink);
 }
 game.action(OCHA_ACT_CONFIRM);
 assert(p.phone.has(477,4) && p.currentLine==110 && p.menu==Player::Menu::None);
 phoneFrame(91717,-1);
 auto returnOne=[&](int id) {
    game.action(OCHA_ACT_BACK);
    game.pc.clock=.42f;
    game.tickPhone(.2f,ink);
    phoneFrame(91000+id,-1);
 };
 returnOne(725);assert(game.tab==Game::Inbox && game.detail<0);
 returnOne(726);assert(game.pc.phone==Pc::MailPage);
 returnOne(727);assert(game.pc.phone==Pc::Home);
 returnOne(728);assert(game.pc.phone==Pc::Standby);
 returnOne(729);assert(!game.mobilePanel());
 game.automatic=2;game.pc.force=true;
 cafe(116,91730,-1,1);
 cafe(125,91731,-1,3);
 cafe(132,91732,159,0);
 cafe(148,91733,159,3);
 cafe(162,91734,159,3);
 walk(22,164);
 assert(p.signal()==46 && p.handset.incoming && p.phone.last==17);
 game.pc.skipTicks=3;game.pc.smsAlert=1;game.pc.unreadTime=0;
 game.pc.clock=.39f;
 phoneFrame(91735,159);
 game.automatic=0;game.pc.force=false;
 game.action(Pc::Handset);
 assert(game.pc.phone==Pc::NewMail);
 game.pc.opening=.9f;phoneFrame(91736,88);
 game.pc.opening=1;phoneFrame(92736,88);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.rows.front()==17);
 assert(!game.pc.smsAlert);phoneFrame(91737,88);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.detail==17 && game.pc.receivedTrigger);
 phoneFrame(91738,88);
 game.action(OCHA_ACT_DOWN);
 assert(game.pc.mailOffset==1);
 phoneFrame(91739,88);
 assert(game.attachment());
 game.action(OCHA_ACT_CONFIRM);
 assert(game.pc.phonePopup==Pc::NoPopup && p.currentLine==169 && p.phone.has(17,1) && p.handset.raised);
 assert(p.transition.mailStride==20 && p.handset.row==29 && game.entering() && game.pc.cueTime==20);
 game.fade=1;stage.captured=false;
 game.pc.quickTick=0;
 for (int i=2;i<30;++i) {
    game.pc.cueTime=float((i-1)*20);
    assert(game.currentPhone().row==u32(i));
    int tip=i<3?88:i<=9?94:i<=16?212:i<=22?141:-1;
    phoneFrame(93000+i,tip);
 }
 assert(game.mailPause() && game.mailPause()->gate==33);
 float endOfMail=game.pc.cueTime;
 game.tickDesktop(.2f,ink);
 assert(endOfMail==game.pc.cueTime);
 game.action(OCHA_ACT_UP);
 assert(game.pc.readRow==28);
 phoneFrame(91778,-1);
 game.action(OCHA_ACT_DOWN);
 assert(game.pc.readRow==29);
 phoneFrame(91779,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(!game.mailPause() && game.currentPhone().screen==19);
 phoneFrame(91780,-1);
 for(int i=0;i<=16;i++) {
    game.pc.cueTime=endOfMail+31+i;phoneFrame(93100+i,-1);
 }
 game.action(OCHA_ACT_CONFIRM);
 assert(game.mailPause() && game.mailPause()->gate==31);
 assert(game.currentPhone().photo==0);
 phoneFrame(91785,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(!game.mailPause() && game.currentPhone().screen==5);
 for(int i=0;i<=16;i++) {
    game.pc.cueTime=endOfMail+78+i;phoneFrame(93200+i,-1);
 }
 assert(game.windowEntrance());
 for(int i=2;i<16;++i) {
    game.pc.cueTime=game.pc.cueTicks-16+i;phoneFrame(93300+i,-1);
 }
 game.finishLens();game.pc.revealed=true;
 phoneFrame(93030,-1);
 walk(22,170);phoneFrame(91794,-1);
 walk(22,171);phoneFrame(91795,-1);
 walk(22,172);
 assert(p.transition.foldPhone && !p.handset.raised);
 game.pc.settings.textSpeed=7;game.pc.revealed=false;game.pc.letterTime=0;
 game.tickDesktop(0,ink);phoneFrame(93798,-1);
 game.tickPhone(.2f,ink);
 game.pc.settings.textSpeed=10;game.pc.revealed=true;
 phoneFrame(91796,-1);
 walk(22,173);phoneFrame(91797,-1);
 walk(22,174);phoneFrame(91798,-1);
 walk(22,175);phoneFrame(91799,-1);
 assert(p.signal()==46 && !p.handset.incoming);
 game.pc.settings.textSpeed=7;game.pc.revealed=false;game.pc.letterTime=0;
 game.tickDesktop(0,ink);speak(804,1);speak(805,17.6f);
 game.action(Pc::Handset);
 assert(game.pc.phone==Pc::Standby);
 for (int i=0;i<=10;++i) {
    game.pc.opening=i*.1f;game.pc.letterTime=23.5f;phoneFrame(93800+i,-1);
 }
 speak(807,31.5f);speak(808,39.4f);
 game.pc.settings.textSpeed=10;game.pc.revealed=true;
 phoneFrame(92808,-1);
 for (int i=809;i<=813;++i) {
    game.action(OCHA_ACT_CONFIRM);
    phoneFrame(91000+i,-1);
 }
 assert(game.detail==17 && game.pc.phonePopup==Pc::ConfirmReply && !game.pc.phoneChoice);
 game.action(OCHA_ACT_CONFIRM);
 assert(p.currentLine==184 && p.handset.draft==18);
 game.pc.quickTick=0;
 phoneFrame(91815,-1);
 auto crossActor=[&](int key) {
    assert(game.entering() && game.draftTransition());
    game.pc.cueTime=game.draftFadeStart()-12.5f;
    phoneFrame(key+16,-1);
    for (int i=1;i<16;++i) {
        game.fade=float(i)/16;
        game.pc.cueTime=game.draftFadeStart()+i;
        phoneFrame(key+i,-1);
    }
    game.finishLens();game.pc.revealed=true;
 };
 crossActor(93900);
 phoneFrame(91800,-1);
 game.previous=p.scene;stage.captured=false;
 assert(p.step() && p.currentLine==185);
 game.fade=p.scene.duration()?0:1;game.onPage();
 game.pc.quickTick=0;
 crossActor(93920);
 phoneFrame(91801,-1);
 walk(22,186);phoneFrame(91802,-1);
 game.previous=p.scene;stage.captured=false;game.automatic=0;
 assert(p.step() && p.currentLine==187);
 game.fade=p.scene.duration()?0:1;game.onPage();
 game.pc.quickTick=0;game.pc.clock=.39f;
 assert(game.entering() && p.holds.size()>=9);
 game.pc.cueTime=5.5f;phoneFrame(93836,-1);
 for(int i=0;i<5;++i) {
    game.pc.cueTime=30.f+120*i;
    assert(game.currentPhone().screen==22 && game.currentPhone().draft==u32(i+18));
    phoneFrame(93400+i,-1);
    assert(game.activeHold()->typing);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.cueTime==120.f*(i+1) && game.currentPhone().draft==u32(i+19));
 }
 game.pc.cueTime=615;phoneFrame(93405,-1);
 game.tickDesktop(.25f,ink);
 assert(game.mailPause() && game.mailPause()->gate==34 && game.currentPhone().draft==23);
 phoneFrame(93406,-1);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.currentPhone().screen==9);
 phoneFrame(93407,-1);
 game.pc.cueTime+=60;
 assert(game.currentPhone().screen==24);phoneFrame(93408,-1);
 game.finishLens();game.pc.revealed=true;phoneFrame(93409,-1);
 walk(22,188);phoneFrame(93410,-1);
 walk(22,189);
 game.pc.clock=.1f;
 game.automatic=2;game.pc.force=true;game.pc.skipTicks=3;
 phoneFrame(93858,-1);
 walk(22,193);
 game.pc.skipTicks=1;
 assert(game.currentPhone().screen==4 && game.phoneUnseen());
 phoneFrame(93859,-1);
 game.pc.skipTicks=3;
 assert(game.currentPhone().screen==5);
 phoneFrame(93411,-1);
 walk(22,194);game.automatic=0;game.pc.force=false;
 game.pc.settings.textSpeed=7;game.pc.revealed=false;game.pc.letterTime=0;
 game.tickDesktop(0,ink);speak(860,10.f);
 game.pc.settings.textSpeed=10;game.pc.revealed=true;
 phoneFrame(91861,-1);
 walk(22,195);game.automatic=2;game.pc.force=true;game.pc.skipTicks=3;
 phoneFrame(91862,-1);
 walk(22,197);phoneFrame(93412,-1);
 walk(22,198);
 game.pc.skipTicks=1;
 for(int i=1;i<=10;++i) {
    game.pc.closing=i*.1f;phoneFrame(93860+i,-1);
 }
 game.pc.skipTicks=3;
 phoneFrame(93413,-1);
 game.pc.closing=0;
 for (int k:{202,205,206,212,213,214,215,216,217,218,219,221,222,225,229,230,231,235,236,239,243,246,247,251,254,256,258,262}) {
    walk(22,k);
    if (k==243 || k==247) {
        assert(p.depthCut==7 && p.depthBlur==8);
        assert(p.scene.sprites.at(-1).file=="depth/2/152");
        assert(p.scene.sprites.at(0).file.ends_with("/f5") && !p.scene.sprites.at(1).file.ends_with("/f5"));
    }
    if (k==251) assert(!p.depthBlur && !p.scene.sprites.at(0).file.ends_with("/f5"));
    game.pc.quickTick=k>=230 && k<=258?1.5f:0;
    const int tip=k>=258?80:-1;
    game.pc.skipTicks=0;phoneFrame(94000+k,tip);
    game.pc.skipTicks=1;phoneFrame(95000+k,tip);
    game.pc.skipTicks=3;phoneFrame(96000+k,tip);
    if (k==258) {
        game.pc.tipSeconds=14.f/60;
        show(0);capture(93877);
    }
 }
 game.automatic=0;game.pc.force=false;
 // The four browser articles have their own text area and page stops.
 while(p.menu!=Player::Menu::Forum) {
    assert(p.mark.page<2300);
    int pick=p.menu==Player::Menu::Letter?1:-1;
    assert(pick>=0 || p.choices.empty());
    game.previous=p.scene;stage.captured=false;
    assert(p.step(pick));
    if (p.script==23 && p.menu==Player::Menu::None) {
        game.onPage();game.finishLens();game.pc.revealed=true;
        game.pc.quickTick=0;
        if (p.currentLine==0) {
            assert(p.available==576 && !p.phone.has(576,1));
            // A reply is still possible in the lab. At the transition
            // to the Future Gadget site (Phone 19), the links expire.
            Player before=p;
            assert(before.readInbox(576) && before.browseMail(576));
            assert(before.replies==vector<u32>({577,578,579}));
        }
        if (p.currentLine==5) assert(p.available==Phone::none);
        if (p.currentLine==7) {
            assert(p.phone.has(482,0) && !p.phone.has(482,1));
            game.pc.settings.textSpeed=7;
            game.pc.revealed=false;game.pc.letterTime=0;
            game.tickDesktop(0,ink);
            game.pc.smsAlert=1;
            speak(880,19,80);
            game.action(Pc::Handset);
            assert(game.pc.phone==Pc::NewMail);
            game.pc.opening=1;game.pc.clock=.1f;
            speak(881,43,80);
            game.pc.settings.textSpeed=10;
            game.pc.revealed=true;
            game.action(OCHA_ACT_CONFIRM);
            assert(game.tab==Game::Inbox && game.rows.size()>=2 &&
                   game.rows[0]==576 && game.rows[1]==482);
            phoneFrame(91882,59);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.detail==576 && !p.browsing && game.phoneUnseen());
            phoneFrame(91883,59);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.detail==-1 && game.tab==Game::Inbox);
            phoneFrame(91884,59);
            game.action(OCHA_ACT_DOWN);
            phoneFrame(91885,59);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.detail==482 && !p.browsing && !game.phoneUnseen());
            phoneFrame(91886,59);
            game.action(OCHA_ACT_CONFIRM);
            phoneFrame(91887,190);
            game.action(Pc::ZoomOut);
            assert(game.tab==Game::Inbox && game.detail==-1);
            game.action(OCHA_ACT_HIDE_UI);
            assert(game.hidden && game.mobilePanel());
            phoneFrame(91891,-1);
            game.action(OCHA_ACT_BACK);
            phoneFrame(91893,-1);
            game.action(OCHA_ACT_BACK);
            phoneFrame(91894,-1);
            game.action(OCHA_ACT_BACK);
            phoneFrame(91895,-1);
            game.action(OCHA_ACT_BACK);
            game.tickPhone(.25f,ink);
            assert(!game.mobilePanel() && game.hidden);
            phoneFrame(91896,-1);
            game.action(OCHA_ACT_CONFIRM);
            assert(game.hidden && p.currentLine==7);
            game.action(OCHA_ACT_HIDE_UI);
            assert(!game.hidden);
            phoneFrame(91899,-1);
        }
        if (p.currentLine==0 || p.currentLine==4 || p.currentLine==5 || p.currentLine==8)
            phoneFrame(94500+p.currentLine,p.currentLine==8?48:-1);
    }
 }
 game.onPage();game.pc.quickTick=0;
 for (u32 board=23;board<27;board++) {
    assert(p.menu==Player::Menu::Forum && p.target==board && game.boardId==board);
    if (board==23) {
        assert(p.transition.openBoard==64 && game.postMove.opening==80);
        game.pc.tipSeconds=0;
        game.pc.tipQueue.clear();
        bool animate=false;
        game.customFrame(5.f/60,animate);
        assert(animate && game.postMove.opening==75);
        phoneFrame(91902,48);
        game.tickForum(13.f/60);phoneFrame(91903,48);
        game.tickForum(.25f);game.tickForum(.25f);
        game.tickForum(10.f/60);
        game.pc.tipSeconds=14.f/60;show(0);capture(91904);
    }
    if (board>23) {
        assert(p.transition.cover==32 && p.transition.reveal==32 && !p.transition.color);
        if (board==24) {
            forumFade(10,913,-1);forumFade(22,914,-1);
            forumFade(39,915,-1);forumFade(61,916,-1);
        } else if (board==25) forumFade(57,927,114);
    }
    for(int t=0;t<8;t++)game.tickForum(.25f);
    assert(game.sheet==0 && !game.postMove.changing());
    int shot=97000+int(board)*100;
    phoneFrame(shot,-1);
    if (board>=25) phoneFrame(shot-750,114);
    auto positions=game.postPages;
    for (int r:positions) {
        if (!r) continue;
        game.action(OCHA_ACT_CONFIRM);
        assert(game.postMove.target==r);
        for (int t=0;t<4;t++)game.tickForum(.25f);
        assert(game.sheet==r && game.postMove.target<0);
        int notice=(board==23 && r>=19 && r<=30)?65:
                   (board==24 ? (r<39?121:194):-1);
        phoneFrame(shot+r,notice);
        if (board>=25) phoneFrame(shot+r-750,114);
    }
    assert(game.sheet==int(game.pages.size())-1);
    game.action(OCHA_ACT_CONFIRM);
 }
 assert(p.script==24 && p.currentLine==0);
 assert(game.postMove.closingId==26 && game.postMove.oldRow==19);
 assert(p.transition.cover==32 && p.transition.resetScene && game.entering());
 assert(game.windowEntrance() && game.pc.cueTicks==48);
 for (int t:{0,7,17,27,32,39,40,41,42,43}) {
    game.pc.cueTime=float(t);
    phoneFrame(99700+t,114);
 }
 game.finishLens();
 for (int line=0;line<7;line++) {
    if (line) {
        game.previous=p.scene;stage.captured=false;
        assert(p.step() && p.script==24 && int(p.currentLine)==line);
        game.fade=p.scene.duration()?0:1;game.onPage();
    }
    if (line==6) {
        assert(p.scene.background=="bg/16" && p.transition.mask==2);
        assert(game.windowSwap() && game.pc.cueTicks==74);
        assert(game.delayedTips.empty() || game.delayedTips.front()==215);
        game.pc.cueTime=9;phoneFrame(91956,-1);
        game.pc.cueTime=19.5f;phoneFrame(91957,-1);
        for(int n:{4,8,12,13,14,16,20,24,28,31,32}) {
            game.pc.cueTime=Game::windowOut+n;game.fade=n/32.f;
            phoneFrame(99850+n,-1);
        }
        for(int n=1;n<16;n++) {
            game.pc.cueTime=58.f+n;
            game.pc.tipQueue.clear();game.pc.enqueueNotice(215);
            game.pc.tipSeconds=3-n/60.f;show(0);capture(99900+n);
        }
    } else assert(p.planes.front().id==0xff000000u && p.scene.background.empty());
    game.finishLens();
    game.pc.settings.textSpeed=7;
    game.pc.revealed=false;game.pc.letterTime=0;
    game.tickDesktop(0,ink);
    if (line==0) {
        game.pc.tipQueue.clear();game.pc.enqueueNotice(114);
        game.pc.tipSeconds=6.f/60;game.pc.letterTime=5;show(0);capture(91941);
    } else if (line<=5) {
        constexpr int reveal[]{0,10,12,19,13,14};
        speak(942+line,reveal[line]);
    } else {
        for(int n=1;n<=8;n++) speak(960+n,n,215);
    }
    game.pc.settings.textSpeed=10;game.pc.revealed=true;
    phoneFrame(99800+line,line==6?215:-1);
 }
 // MACROSYS 800 bookends a white flash and a softly focused memory.
 for (int line=7;line<=58;line++) {
    game.previous=p.scene;stage.captured=false;
    assert(p.step() && p.script==24 && int(p.currentLine)==line);
    game.fade=p.scene.duration()?0:1;game.onPage();
    if (line==48 || line==52) {
        assert(game.windowSwap() && p.transition.memoryZoom &&
               p.transition.cover==32 && p.transition.reveal==16 &&
               p.transition.color==0xffffff);
        assert(p.depthBlur==(line==48?8u:0u));
        int key=line==48?100000:100100;
        for (int n:{0,8,11,12,16,18,19,20,23,24,25,28,29,30,32,36,38,40,42,44,48,49,50,51,52,53,54,55,56,58,60,62,63}) {
            game.pc.cueTime=Game::windowOut+n;
            game.fade=1;
            phoneFrame(key+n,90);
        }
    }
    game.finishLens();game.pc.revealed=true;
    if (line==12 || line==28 || line>=46)
        phoneFrame(100200+line,line==12?215:line==28?21:line>=56?-1:90);
    if (line==47 || line==51) {
        game.hidden=true;phoneFrame(100300+line,-1);game.hidden=false;
    }
 }
 // Calling the microwave is available before the script transitions
 // into its retry branch. The phone stays up through the keypad scene.
 {
    auto labPage=[&](int line) {
        stage.captured=false;game.previous=p.scene;game.elapsed=0;
        assert(p.step() && p.script==24 && int(p.currentLine)==line);
        game.fade=p.scene.duration()?0:1;
        game.onPage();game.finishLens();game.pc.revealed=true;
        game.pc.quickTick=0;game.pc.clock=.39f;
        phoneFrame(100200+line,-1);
    };
    for(int line=59;line<=61;++line) labPage(line);
    assert(!p.offers().empty() && p.menu==Player::Menu::None);
    assert(!game.phoneUnseen());
    game.action(Pc::Handset);game.pc.opening=1;
    assert(game.pc.phone==Pc::Standby);
    phoneFrame(101028,-1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phone==Pc::Home);
    phoneFrame(101029,-1);
    game.action(OCHA_ACT_RIGHT);
    phoneFrame(101030,-1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phone==Pc::Contacts);
    phoneFrame(101031,-1);
    game.action(OCHA_ACT_DOWN);game.action(OCHA_ACT_DOWN);
    assert(game.pc.address==2 && !game.addressActions().empty());
    phoneFrame(101032,-1);
    game.action(OCHA_ACT_CONFIRM);
    assert(game.pc.phonePopup==Pc::DialContact);
    phoneFrame(101033,-1);
    stage.captured=false;
    game.action(OCHA_ACT_CONFIRM);
    assert(p.currentLine==64 && p.handset.screen==11 && p.handset.raised);
    assert(game.activeHold() && game.activeHold()->pose.screen==10);
    assert(p.phone.caller==game.visibleContacts()[2]);
    assert(game.dialTransition() && game.dialStart()==42 && game.pc.cueTicks==118);
    assert(game.effectIndex<p.effectCues.size() && p.effectCues[game.effectIndex].sample==158);
    for(int n:{0,12,15,17,18,19,20,21,22,23,24,25,26,36,40}) {
        game.pc.cueTime=float(n);phoneFrame(101200+n,-1);
    }
    game.pc.cueTime=game.dialStart();game.playEffects();
    assert(game.running[2]=="se/158");
    for(int i=0;i<8;i++) {
        game.pc.cueTime=game.dialStart()+10+2*i;
        game.pc.clock=(i+.1f)/30;phoneFrame(101100+i,-1);
    }
    for(int n:{102,110,117}) {
        game.pc.cueTime=float(n);phoneFrame(101200+n,-1);
    }
    assert(game.running[2].empty() && game.effectIndex==p.effectCues.size());
    game.finishLens();game.pc.revealed=true;game.pc.clock=.39f;
    phoneFrame(100264,-1);
    for(int line=65;line<=74;++line) labPage(line);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.menu==Player::Menu::Timer && game.digits.empty() && game.focus==0);
    phoneFrame(101120,-1);
    game.action(OCHA_ACT_CONFIRM);phoneFrame(101121,-1);
    game.action(OCHA_ACT_RIGHT);game.action(OCHA_ACT_CONFIRM);phoneFrame(101122,-1);
    game.action(OCHA_ACT_UP);game.action(OCHA_ACT_CONFIRM);phoneFrame(101123,-1);
    assert(game.digits=="120");
    game.action(OCHA_ACT_RIGHT);phoneFrame(101124,-1);
    game.action(OCHA_ACT_CONFIRM);
    assert(p.script==24 && p.currentLine==83 && p.timerInput=="120#");
    game.finishLens();game.pc.revealed=true;
    phoneFrame(100283,-1);
    // Microwave result, automatic phone fold, and the adjoining SC3 file.
    for (int line=84;line<=181;++line) {
        game.previous=p.scene;stage.captured=false;
        assert(p.step() && p.script==24 && int(p.currentLine)==line);
        game.fade=p.scene.duration()?0:1;game.onPage();
        if(line==175 || line==181) {
            assert(game.windowSwap() && p.transition.focusTicks==64);
            assert(p.transition.focusMask==17 && p.transition.focusSoftness==64);
            assert(p.transition.clearingFocus==(line==181));
            assert(game.pc.cueTicks==106);
            int key=line==175?102000:102200;
            for(int t:{0,8,11,16,18,19,20,22,24,27,30,31,32,36,41,45,48,54,56,60,64,72,78}) {
                game.pc.cueTime=float(t)+Game::windowOut;phoneFrame(key+t,-1);
            }
            for(int t:{2,5,10,14,18,21,24}) {
                game.pc.cueTime=float(t);phoneFrame(key+100+t,-1);
            }
        }
        if(line==155) {
            for(int t:{4,6,8,10,12,14}) {
                game.pc.cueTime=float(t);game.fade=t/16.f;phoneFrame(102400+t,-1);
            }
        }
        game.finishLens();game.pc.revealed=true;
        if(line==155) {
            game.automatic=2;game.pc.force=true;
            for(int i=0;i<3;i++) {
                game.pc.skipTicks=i;phoneFrame(101350+i,-1);
            }
            game.pc.force=false;game.automatic=0;
        }
        if (line==131) {
            assert(p.transition.foldPhone && !p.handset.raised);
            game.automatic=2;game.pc.force=true;game.pc.skipTicks=0;
            for(int t=1;t<=10;t++) {
                game.pc.closing=.1f*t;phoneFrame(101330+t,-1);
            }
            game.pc.closing=0;game.automatic=0;game.pc.force=false;
        }
        if (line==90 || line==107 || line==120 || line==123 ||
            line==131 || line==138 || line==142 || line==143 || line==144 ||
            line==145 || line==147 || line==152 || line==155 || line==156 ||
            line==161 || line==162 || line>=174)
            phoneFrame(101400+line,-1);
    }
    for(int line=0;line<=6;++line) {
        game.previous=p.scene;stage.captured=false;
        assert(p.step() && p.script==25 && int(p.currentLine)==line);
        game.fade=p.scene.duration()?0:1;game.onPage();
        if(!line) {
            assert(p.transition.cover==32 && p.transition.resetScene);
            for(int t: {0,4,8,12,16,20,24,28,31}) {
                game.pc.cueTime=float(t);phoneFrame(101600+t,-1);
            }
        }
        game.finishLens();game.pc.revealed=true;
        phoneFrame(101650+line,-1);
    }
 }
 // Branch off at delivery and time out the reply. Phone(19) expires
 // the keyword choices, but the mail itself remains in the inbox.
 assert(p.restore(arc,"",Bookmark{1}));
 game.pc.reset();
 game.list(Game::Closed);
 game.atTitle=false;
 game.pc.settings.textSpeed=10;
 game.collection.wallpaper=1;
 while(p.menu!=Player::Menu::Letter) {
    assert(p.mark.page<1000 && p.step(p.choices.empty()?-1:0));
 }
 assert(p.target==388);
 game.onPage();
 game.deferIncoming(2,true);
 assert(p.menu==Player::Menu::None && p.available==388);
 auto timedFrame=[&](int shot,int tip=-1,float unreadTime=0) {
    game.pc.tipQueue.clear();game.pc.tipSeconds=game.pc.quickTick=0;
    game.pc.unreadTime=unreadTime;
    if(tip>=0)game.pc.enqueueNotice(tip);
    show(0);capture(shot);
 };
 auto line16=[&](int line){
    while(int(p.currentLine)<line) {game.previous=p.scene;assert(p.step());}
    assert(p.script==16 && int(p.currentLine)==line);
    stage.captured=false;
    game.onPage();
    if(game.entering()) game.finishLens();
    game.pc.clock=0;game.pc.revealed=true;game.elapsed=1000;game.fade=1;
 };
 line16(16);
 timedFrame(7850,47);
 game.automatic=0;game.pc.force=false;
 game.pc.smsAlert=0;
 line16(48);
 timedFrame(7851,142);
 timedFrame(7852,93,2);
 timedFrame(7853,93);
 timedFrame(7854,188);
 line16(74);
 assert(p.available==Phone::none && game.phoneUnseen());
 timedFrame(7855);
 game.action(Pc::Handset);
 assert(game.pc.phone==Pc::NewMail);
 game.pc.opening=1;
 timedFrame(7856,-1,2);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.tab==Game::Inbox && game.rows.size()==2);
 timedFrame(7857);
 game.action(OCHA_ACT_CONFIRM);
 assert(!game.phoneUnseen() && game.detail==388);
 timedFrame(7858);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.detail==-1);
 timedFrame(7860);
 game.action(OCHA_ACT_DOWN);
 assert(game.pc.mobileFocus==1);
 timedFrame(7861);
 game.action(OCHA_ACT_CONFIRM);
 // The worldline change replaced the video mail by its unreadable copy.
 assert(game.detail==1 && !p.phone.has(0,0));
 timedFrame(7862);
 game.action(OCHA_ACT_BACK);
 assert(game.tab==Game::Inbox && game.detail==-1);
 game.action(OCHA_ACT_BACK);
 assert(game.pc.phone==Pc::MailPage);
 timedFrame(7863);
 game.action(OCHA_ACT_BACK);
 assert(game.pc.phone==Pc::Home);
 timedFrame(7864);
 game.action(OCHA_ACT_BACK);
 assert(game.pc.phone==Pc::Standby);
 timedFrame(7865);
 game.action(OCHA_ACT_BACK);
 assert(game.pc.phone==Pc::Off);
 game.tickPhone(.2f,ink);
 timedFrame(7866);
 // The first two native QUICKLOAD entries are the prologue and the
 // Chapter 1 card. Loading the second one repeats the hold and cover.
 game.pc.reset();game.list(Game::Closed);
 game.pc.book=make_unique<ExtraSlots>();game.pc.history={};
 game.pc.settings.autoSave=1;
 game.pc.startPending=true;
 assert(p.restore(arc,"",Bookmark{1}));
 while (p.script<13) {
    if (!p.filmActive() && game.pc.startPending)game.onPage();
    assert(p.step(p.choices.empty()?-1:0));
 }
 game.onPage();
 assert(p.card.active() && game.pc.book->head==1);
 assert(int(game.pc.cueTicks)==352 && game.entering());
 game.pc.quickTick=game.pc.tipSeconds=0;
 game.pc.cueTime=64;show(0);capture(7870);
 game.pc.cueTime=128;show(0);capture(7871);
 game.pc.cueTime=288;show(0);capture(7872);
 game.finishLens();
 game.action(Pc::QuickList);
 assert(game.pc.quick && game.panel==Panel::Load);
 auto stampQuick=[&](int i,int seconds,int h,int m,int s){
     auto &cell=game.pc.history.cells[ExtraSlots::total+i];
     cell.date=20261223;cell.elapsed=seconds;cell.minute=(h*60+m)+(s<<16);
 };
 stampQuick(0,53,14,32,42);
 stampQuick(1,186,17,30,48);
 show(0);capture(7873);
 game.action(Pc::SaveCell);show(0);capture(7874);
 game.action(OCHA_ACT_LEFT);show(0);capture(7875);
 game.action(OCHA_ACT_CONFIRM);
 assert(game.panel==Panel::None && game.entering() && p.card.active());
 assert(game.pc.book->head==1 && game.pc.cueTicks==224 && p.card.rise==0);
 game.pc.cueTime=5;show(0);capture(7876);
 game.action(OCHA_ACT_CONFIRM);
 assert(!game.entering() && p.script==13 && p.currentLine==0);
 game.pc.revealed=true;game.pc.quickTick=game.pc.tipSeconds=0;
 show(0);capture(7877);
 cinema.stop(stage);
 game.releaseEffects();
 stage.clear();
 if(argc==5){auto &mix=game.sound;
auto &v=mix.lib;
auto dll=load(argv[4]);assert(dll);
#define VORBIS_SYMBOL(field,target) v.field=reinterpret_cast<decltype(v.field)>(symbol(dll,"stb_vorbis_" #target));assert(v.field)
VORBIS_SYMBOL(open,open_memory);
VORBIS_SYMBOL(info,get_info);
VORBIS_SYMBOL(rewind,seek_start);
VORBIS_SYMBOL(samples,get_samples_float_interleaved);
VORBIS_SYMBOL(close,close);
mix.playing=true;
game.collection.music.fill(1);game.list(Game::Music);
auto decode=[&](int bus,bool full){
 auto &track=mix.tracks[bus];
 assert(track && track->ogg);
 int blocks=0;double energy=0;
 while(track&&blocks<(full?30000:120)){
  float pcm[1920]{};
  if(!track->mix(pcm,960,1)) track.reset();
  ++blocks;
  for(auto k:pcm){assert(isfinite(k));energy+=k*k;}
 }
 if(full) assert(!track);
 return pair<double,double>{.020*blocks,energy};
};
double total=0;
assert(game.rows.size()==35);
for(int i=0;i<35;++i){
 game.playTrack(i);auto &track=mix.tracks[0];assert(track&&!track->loop);
 auto [seconds,energy]=decode(0,true);total+=seconds;
 cout<<i<<" "<<game.rows[i]<<" "<<arc.music[game.rows[i]]<<" "<<seconds<<" "<<energy<<endl;
 assert(seconds>1&&energy>0);
}
for(int mode=0;mode<4;mode++){
 game.pc.playMode=mode;game.playTrack(34);
 mix.tracks[0].reset();bool playing=false;game.tickMusic(.25f,playing);
 if(mode==0)assert(game.pc.nowPlaying==34&&playing);
 if(mode==1)assert(game.pc.nowPlaying==-1&&!playing);
 if(mode==2)assert(game.pc.nowPlaying==0&&playing);
 if(mode==3)assert(game.pc.nowPlaying>=0&&game.pc.nowPlaying<34&&playing);
}
game.stopMusic();
for(auto id:arc.tones){
 mix.play(arc,3,"se/"+to_string(id));
 auto [sec,sum]=decode(3,true);
 assert(sec>0&&sum>0);
}
mix.play(arc,1,"voice/4937");
auto [sec,sum]=decode(1,true);
assert(sec>0&&sum>0);
cout<<"music "<<total<<"s, "<<arc.tones.size()<<" tones, voice "<<sec<<"s, four modes passed"<<endl;
 mix.playing=false;
 }

 cout<<"render pass"<<endl;
}
