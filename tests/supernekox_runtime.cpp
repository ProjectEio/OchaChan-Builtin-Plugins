// Deterministic unit tests using only authored pixel and script data.
#include "formats.hpp"
#include "../plugins/supernekox/src/player.hpp"
#include <cassert>
#include <iostream>

using namespace supernekox;

static void put16(Bytes &out,int v){
    out.push_back(u8(v));out.push_back(u8(u32(v)>>8));
}
static Bytes unit(Bytes instructions){
    Bytes in{'S','N','X',6,0,'X'};
    put16(in,int(instructions.size()+9));
    in.insert(in.end(),instructions.begin(),instructions.end());
    in.push_back(255);
    return in;
}
static void canvasChecks(){
    Canvas c;
    assert(c.create(0,4,3) && c.create(1,2,2));
    assert(!c.create(1,8192,8192) && !c.create(4096,0,12));
    assert(c.fill(0,-8,-10,9,3,0xff0000ffu));
    c.edit(1)->rgba={0x80008000u,0xffff0000u,0xff303030u,0};
    auto prev=c.view(0);
    assert(c.copy(c.view(1),0,1,1,true,128));
    auto after=c.view(0);
    assert(prev!=after && prev->rgba[5]==0xff0000ffu);
    assert(after->rgba[5]==0xff0040bfu && after->rgba[6]==0xff80007fu &&
           after->rgba[9]==0xff181897u && after->rgba[10]==0xff0000ffu);
    assert(c.copy(c.view(1),0,1,1,true,0) && c.view(0)==after);
    assert(!c.copy(c.view(1),0,0,0,true,256));
    assert(!c.blit(c.view(1),0,0,0,4,3,0,0,0,3,true));
    assert(c.blit(c.view(1),0,0,0,4,3,0,0,2,2,false));
    assert(c.view(0)->rgba[0]==0x80008000u && c.view(0)->rgba[10]==0);
    assert(c.copy(c.view(0),0,-1,0,false));
    assert(c.view(0)->rgba[1]==0xffff0000u);
    assert(c.capture(2,0,0,0,2,2));
    assert(c.focus(2,0,0,1,1,1));
    assert(c.view(2)->rgba.front()==0x80800080u);
    assert(c.focus(2,0,0,1,1,1));
    assert(c.view(2)->rgba.front()==0x80008000u);
    assert(c.create(3,2,2) && c.fill(3,0,0,1,1,0xffffffff));
    assert(c.create(4,2,2));c.edit(4)->rgba={0,0x1010101,0x80808080u,0xffffffffu};
    assert(c.applyMask(3,4,false));
    assert(c.view(3)->rgba==c.view(4)->rgba);
    assert(c.create(5,2,4));
    c.edit(5)->rgba={0,255,255,0,255,0,0,255};
    auto before=c.view(0);
    assert(c.wipe(5,1,0,0,0,0,false));
    assert(c.view(0)->rgba[0]==c.view(1)->rgba[0] && c.view(0)->rgba[1]==before->rgba[1]);
    assert(c.wipe(5,1,0,0,0,1,false));
    assert(c.view(0)->rgba[1]==c.view(1)->rgba[1] && c.view(0)->rgba[4]==c.view(1)->rgba[2]);
    assert(!c.wipe(5,1,0,0,0,2,false));
    assert(c.setCells(1,1,1,2));
    assert(c.cell(1,3,0,1,1,false) && c.view(0)->rgba[5]==0);
    assert(!c.cell(1,4,0,0,0,false));
    Animation a;
    a.source=1;a.dest=0;
    Bytes track;
    for(int i:{1,1,4,0,0, 2,-3,8,4, 3,7,-9,5, 65535,0,0,0})put16(track,i);
    assert(a.read(c,track) && a.cycle==90 && !a.at(0));
    a.start=11;a.active=true;
    assert(a.at(50)->cell==2 && a.at(50)->x==-3);
    assert(a.at(51)->cell==3 && a.at(51)->y==-9 && !a.at(101));
    a.flags=1;
    assert(a.at(101)->cell==2);
    track.pop_back();
    assert(!a.read(c,track));
    Bytes tga(18);
    tga[2]=10;tga[12]=2;tga[14]=2;tga[16]=32;tga[17]=0x38;
    tga.insert(tga.end(),{0x81,0,0,255,128,1,255,0,0,255,0,255,0,255});
    auto img=bitmap(tga);
    assert(img && img->rgba[0]==0x80000080 && img->rgba[2]==0xff00ff00 &&
           img->rgba[3]==0xffff0000);
    tga.pop_back();assert(!bitmap(tga));
}
static void storageChecks(){
    SlotBank slots;
    const Bytes payload{0,1,2,3,4};
    SlotBank::Stamp stamp{2024,2,29,1,2,3};
    assert(slots.put("saves/001.bin",payload.data(),payload.size(),stamp));
    assert(!slots.put("../outside",payload.data(),1,stamp));
    assert(!slots.put("saves/empty",payload.data(),0,stamp));
    assert(!slots.put("big",payload.data(),SlotBank::maxFile+1,stamp));
    assert(!slots.put("bad.date",payload.data(),1,{2023,2,29,1,2,3}));
    assert(!slots.put("bad.time",payload.data(),1,{2023,3,1,24,0,0}));
    SlotBank before=slots;
    assert(slots.store("saves/001.bin",payload,2));
    assert(slots.dirty && slots.used+3==before.used);
    assert(*before.files.begin()->second.bytes==payload);
    auto original=before.pack(42);
    assert(slots.unpack(original,42) && !slots.dirty && slots.pack(42)==original);
    assert(!slots.unpack(original,41));
    for(size_t i=0;i<original.size();i++){
        auto corrupt=original;
        corrupt[i]^=1;
        assert(!slots.unpack(corrupt,42));
        assert(!slots.unpack(Bytes(original.begin(),original.begin()+i),42));
    }
    auto corrupt=original;
    auto resign=[&](){
        u32 sum=ocha::runtime::fnv1a(corrupt.data()+24,u32(corrupt.size()-24));
        for(int i=0;i<4;i++)corrupt[20+i]=u8(sum>>(i*8));
    };
    for(size_t offset:{24,28,36,40,44,48,52,56}){
        corrupt=original;
        corrupt[offset]=offset==56?'/':255;
        resign();
        assert(!slots.unpack(corrupt,42));
    }
    assert(slots.pack(42)==original);
}
static void inputChecks(){
    Program p;
    assert(p.parse(unit({0x51,0,1,127,0,12,127,0,0,127,255,255,12,0,0,127})));
    Program::Key key{"handler.gpc",0};
    assert(p.scripts[key].parse(unit({0x97,0,4,127,0x0c,0,0,127})));
    Player v;
    v.begin(p);
    v.bindings[12]=key;
    auto &w=v.windows[4];
    w.attributes={{1,5},{2,9},{3,100},{4,40},{11,2},{12,19},{13,2}};
    v.regions[19][2]={35,10,8,50,20,-1,15,false};
    v.regions[19][3]={37,60,8,20,20,2,101,true};
    assert(v.step() && v.inputWait && !v.hit(25,25).window);
    assert(v.pointer(25,25) && v.hit(25,25).control==35 && v.inputWait);
    assert(!v.hit(81,25).control && !v.hit(14,25).control && v.frames.size()==1);
    assert(v.signal(4,35) && !v.signal(4,35));
    v.click();
    assert(v.frames.back().params[1]==4 && v.frames.back().params[2]==35);
    assert(v.mark.events[0].routed && v.mark.events[0].x==25);
    assert(Runtime::editCode("KeyS",false)=='s' && Runtime::editCode("KeyQ",true)=='Q');
    assert(Runtime::editCode("Digit7",false)=='7' && Runtime::editCode("Digit7",true)=='&');
    assert(Runtime::editCode("ArrowLeft",false)==29 && Runtime::editCode("ArrowRight",false)==28);
    assert(Runtime::editCode("Escape",false)==27 && Runtime::editCode("Enter",false)==13);
    assert(Runtime::editCode("Tab",true)==0 && Runtime::editCode("Backspace",false)==8);
    assert(Runtime::editCode("Quote",true)=='"' && Runtime::editCode("Backslash",false)=='\\');
    assert(Runtime::editCode("Delete",false)==2 && !Runtime::editCode("KeyXYZ",false));
}
static void bookmarkChecks(){
    Progress saves;
    saves.fingerprint=231;
    assert(saves.pack().size()==120);
    Player player;
    player.inputWait=true;
    player.mark.page=12000;
    player.mark.origin=3;
    player.mark.originSum=72819;
    player.mark.count=2;
    player.mark.answers[0]=3;
    player.mark.answers[1]=4;
    for(unsigned i=1;i<=4096;i++){
        player.inputSequence=i;
        assert(player.signal(0,int(i)));
        assert(!player.signal(0,int(i)));
    }
    saves.quick=player.mark;
    auto bytes=saves.pack();
    Progress next;
    assert(bytes.size()==122+13*4096 && next.unpack(bytes,231));
    assert(next.quick.same(saves.quick) && next.pack()==bytes);
    assert(!next.unpack(bytes,232));
    for(auto index:{0u,7u,9u,13u,26u,73u,30000u,53249u}){
        auto copy=bytes;
        copy[index]^=1;
        assert(!next.unpack(copy,231));
        copy.resize(index);
        assert(!next.unpack(copy,231));
    }
    assert(next.quick.same(saves.quick));
    auto patch=[](Bytes &b,size_t p,u32 x){
        for(int i=0;i<4;++i)b.at(p+i)=u8(x>>(8*i));
    };
    for(auto index:{16u,20u,24u,28u,32u,36u,40u,44u,48u,58u}){
        auto copy=bytes;
        patch(copy,index,0x7fffffff);
        patch(copy,copy.size()-4,ocha::runtime::fnv1a(copy.data(),u32(copy.size()-4)));
        assert(!next.unpack(copy,231));
    }
    saves.quick.events[1].wait=1;
    assert(saves.pack().empty());
    for(unsigned stride:{264,4356,4364}){
        Bytes old(24+stride*5,0);
        patch(old,0,2);
        patch(old,4,231);
        patch(old,8+stride,5);
        patch(old,12+stride,1);
        old[16+stride]=2;
        if(stride>264){
            auto at=8+stride+264;
            patch(old,at,1);
            patch(old,at+4,537);
            old[at+8]=7;
            old[at+10]=9;
        }
        patch(old,old.size()-4,3);
        assert(next.unpack(old,231) && next.speed==3 && next.quick.page==5);
        assert(next.quick.count==1 && next.quick.answers[0]==2);
        if(stride>264)assert(next.quick.events.size()==1 && next.quick.events[0].control==9);
        Progress migrated;
        assert(migrated.unpack(next.pack(),231) && migrated.quick.same(next.quick));
        old.push_back(0);
        assert(!next.unpack(old,231));
    }
}
int main(){
    bookmarkChecks();
    canvasChecks();
    storageChecks();
    inputChecks();
    std::cout<<"PASS Super NekoX premultiplied pixels, mask, wipe, motion, storage and input\n";
}
