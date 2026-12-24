#pragma once
#include "canvas.hpp"

namespace supernekox {
// C7 references a little-endian array of words in a previously bound slot.
// Each four-word row gives the cell, signed offsets and duration in ticks.
struct Animation {
    struct Key {int cell,x,y;unsigned until;};
    int dest=0,x=0,y=0,source=0,timing=0,flags=0;
    unsigned start=0,cycle=0;
    bool active=false;
    vector<Key> keys;
    bool read(const Canvas &canvas,const Bytes &data) {
        auto it=canvas.pages.find(source);
        if(it==canvas.pages.end() || data.size()<20 || !canvas.view(dest) ||
            x< -65536 || x>65536 || y< -65536 || y>65536)return false;
        auto &page=it->second;
        auto word=[&](size_t i){return int(le16(data.data()+i*2));};
        if(page.tileWidth!=word(0) || page.tileHeight!=word(1) || page.cells<word(2))return false;
        cycle=0;
        keys.clear();
        for(size_t index=5;index+4<=data.size()/2;index+=4) {
            int cell=word(index);
            if(cell==65535 || (cell==word(2) && !word(index+3)))return !keys.empty() && cycle>0;
            auto duration=word(index+3);
            if(cell>=page.cells || keys.size()>=1024 || !duration)return false;
            cycle+=duration*10u;
            keys.push_back({cell,int16_t(word(index+1)),int16_t(word(index+2)),cycle});
        }
        return false;
    }
    const Key *at(unsigned now)const {
        if(!active || !cycle)return nullptr;
        unsigned elapsed=now-start;
        if(!flags && elapsed>=cycle)return nullptr;
        unsigned t=elapsed%cycle;
        for(auto &key:keys)if(t<key.until)return &key;
        return nullptr;
    }
};
} // namespace supernekox
