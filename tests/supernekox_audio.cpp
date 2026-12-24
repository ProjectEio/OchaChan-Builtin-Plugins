// Verify the original trial's Ogg streams without writing extracted media.
#include "formats.hpp"
#include "plugins/supernekox/src/mixer.hpp"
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

 Mixer sound;
 auto &lib=sound.lib;
 lib.open=stb_vorbis_open_memory;
 lib.close=stb_vorbis_close;
 lib.samples=stb_vorbis_get_samples_float_interleaved;
 lib.info=stb_vorbis_get_info;
 lib.rewind=stb_vorbis_seek_start;
 sound.playing=true;
 unsigned tracks=0,mismatch=0, bad=0;
 uint64_t samples=0;
 AudioState state;
 for(auto &[name,pack]:game.archives) {
    for(size_t i=0;i<pack.entries.size();++i){
        Bytes data;
        assert(readMember(pack,i,data));
        if(data.size()<4 || memcmp(data.data(),"OggS",4))continue;
        if(!state.load(game,{name,int(i)},1)){
           if(++bad<6)cerr<<"rejected "<<name<<" member "<<i+1<<endl;
           continue;
        }
        ++tracks;
        auto &clip=*state.bank.at(1);
        assert(state.play(1,1,0,0,1000,0,100));
        auto &bus=state.buses.front();
        assert(bus.active(99+clip.duration));
        assert(!bus.active(100+clip.duration));
        Stream t(lib);
        assert(t.bind(bus,1,0));
        unsigned decoded=0;
        while(t.refill()) {
           for(unsigned j=0;j<t.frames*t.channels;++j)assert(isfinite(t.pcm[j]));
           decoded+=t.frames;
           assert(decoded<=3600u*t.rate);
           t.cursor=t.frames;
        }
        if(decoded!=clip.frames && ++mismatch<6)cerr<<"length "<<name<<"/"<<i+1<<" "<<decoded<<" vs "<<clip.frames<<endl;
        samples+=decoded;
    }
 }
 cout<<"Vorbis streams "<<tracks<<" samples "<<samples<<" rejected "<<bad<<" length mismatch "<<mismatch<<endl;
 assert(tracks==1768 && samples==164045608 && !bad && !mismatch);
 array<int,32> status{};
 assert(state.play(1,1,1,0,800,0,0));
 auto &music=state.buses[0];
 music.volume(0,0,1200);
 assert(music.level(0)==800 && music.level(600)==400 && music.level(1200)==0);
 state.query(600,status);
 assert(status[1]==1 && status[2]==1 && status[9]==0);
 auto saved=music.clip;
 assert(state.load(game,{"sound/scmsc.gpc",15},1));
 assert(music.clip==saved && state.bank.at(1)!=saved);
 assert(state.play(5,1,0,0,1000,-1000,600));
 state.query(600,status);
 assert(status[9]==1 && status[10]==0 && status[2]==1);
 array<array<int,2>,2> levels{{{1000,1000},{1000,1000}}};
 music.stop();
 assert(sound.apply(state,600,levels));
 assert(!sound.tracks[0] && sound.tracks[4]);
 float stereo[512]{};
 bool audible=false;
 for(int n=0;n<500 && !audible;n++){
    sound.mix(stereo,256);
    for(unsigned i=0;i<512;i+=2) {
        assert(stereo[i+1]==0 && isfinite(stereo[i]));
        audible|=abs(stereo[i])>0.0001f;
    }
 }
 assert(audible);
 auto first=state.buses[4].serial;
 assert(state.play(5,1,0,1,1000,0,1200));
 assert(first!=state.buses[4].serial && sound.apply(state,1200,levels));
 fill(begin(stereo),end(stereo),0.f);
 sound.mix(stereo,256);
 assert(all_of(begin(stereo),end(stereo),[](float v){return !v;}));
 state.query(1200+state.bank.at(1)->duration,status);
 assert(status[9]==0 && sound.apply(state,1200+state.bank.at(1)->duration,levels));
 assert(!sound.tracks[4]);
 SoundFile truncated=*state.bank.at(1);
 truncated.bytes.pop_back();
 assert(!truncated.parse());
 cout<<"PASS bank replacement, loop flags, gain, fade, pan, replay and end-of-stream"<<endl;
}
