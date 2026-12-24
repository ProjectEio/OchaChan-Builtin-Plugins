#pragma once
#include "runtime/scene_state.hpp"

namespace gem {
// GEM's camera and lens move independently of individual sprites. Store both
// on the shot so a crossfade can still sample the outgoing camera position.
struct Axis {
    float start=0, target=0;
    double begin=0;
    int duration=0;
    float at(double now)const{
        if(!duration)return target;
        return start+(target-start)*float(clamp((now-begin)/duration,0.,1.));
    }
    void set(float value,double now,int ms){
        start=at(now);
        target=value;
        begin=now;
        duration=ms;
    }
    double end()const{return begin+duration;}
};
struct Shot : ocha::playback::Scene {
    Axis x,y,zoom{1,1};
    double since=0;
    int remaining(double now)const{
        return int(clamp(ceil(max({x.end(),y.end(),zoom.end()})-now),0.,60000.));
    }
    bool moving(double elapsed)const{return remaining(since+elapsed)>0;}
    ocha::playback::Scene project(double elapsed,float w,float h)const{
        double time=since+elapsed;
        float pan=x.at(time), tilt=y.at(time), scale=zoom.at(time);
        auto transform=[&](ocha::playback::Sprite &sprite){
            sprite.x=w/2+(sprite.x-w/2-pan)*scale;
            sprite.y=h/2+(sprite.y-h/2-tilt)*scale;
            sprite.offsetX*=scale;
            sprite.offsetY*=scale;
            sprite.scale*=scale;
        };
        ocha::playback::Scene projected=*this;
        for(auto &[id,sp]:projected.sprites)transform(sp);
        for(auto &[id,sp]:projected.entrances)transform(sp);
        for(auto &[id,track]:projected.tracks)
            for(auto &key:track)transform(key.sprite);
        return projected;
    }
};
} // namespace gem
