// Exercise the 25 fps fixture with and without B pictures. In --trial mode
// compare the original program stream with FFprobe's decoded frame counts.
#include "../plugins/gem/src/movie.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace gem;
    bool trial=argc==3 && string_view(argv[2])=="--trial";
    assert(argc==2 || trial);
    Movie movie;
    assert(movie.open(Entry{argv[1],0,u32(fileSize(argv[1]))}));
    int ms=movie.duration();
    unsigned frames=trial ? 1225 : 50;
    assert(ms==(trial ? 40875 : 2000) && movie.audio);
    assert(movie.current+1==int(frames));
    assert(movie.image.w==(trial ? 640u : 160u) && movie.image.h==(trial ? 480u : 112u));
    vector<u32> first, last;
    unsigned changes=0;
    for (unsigned i=0;i<frames;++i){
        assert(movie.frame(i,true));
        if(!i)first=movie.image.rgba;
        else changes+=movie.image.rgba!=last;
        last=movie.image.rgba;
    }
    assert(changes>10 && !movie.frame(frames,true));
    assert(movie.frame(0,true) && movie.image.rgba==first);
    assert(movie.frame(frames-1,true) && movie.image.rgba==last);
    Vorbis none;
    Track t(none);
    assert(movie.pcm(t) && t.rate==44100 && t.channels==2);
    unsigned samples=t.wavSize/4;
    if(trial)assert(samples==1565u*1152u);
    else assert(samples>=88200 && samples<90000);
    bool heard=false;
    for(unsigned i=0;i<samples/4096;i++){
        float out[8192]{};
        assert(t.mix(out,4096,.5f));
        for(float value:out){
            assert(isfinite(value));
            heard|=abs(value)>.001f;
        }
    }
    assert(heard);
    cout<<"PASS GEM MPEG "<<frames<<" frames, "<<ms<<" ms, rewind and MP2 "
        <<samples<<" stereo sample frames"<<endl;
}
