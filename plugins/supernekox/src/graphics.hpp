#pragma once
#include "animation.hpp"
#include "lettering.hpp"
#include <chrono>
#include <ctime>

namespace supernekox {
struct Graphics : State, Lettering {
    Canvas canvas;
    Picture scene;
    int width=800,height=600;
    unsigned clock=0,timer=0;
    array<int,8> keys{};
    int delay=0, elapsed=0;
    bool inputWait=false;
    int mouseX=0,mouseY=0,buttons=0,lastKey=0;
    int inputTable=-1;
    bool pollWait=false,keyboardWait=false;
    const Module *keyModule=nullptr;
    size_t keyPC=0;
    bool waitingLoop=false;
    const Module *lastPoll=nullptr;
    size_t lastPollPC=0;
    bool waiting() const {return delay>0 || inputWait;}
    map<int,array<int,8>> glyphSets;
    struct Region {
        int id,x,y,w,h,kind,graphic;
        bool disabled=false;
    };
    struct Window {
        int mode=0;
        bool visible=false;
        unsigned z=0;
        int attr(int index,int defaultValue=0)const {
            auto i=attributes.find(index);
            return i==attributes.end()?defaultValue:i->second;
        }
        map<int,int> attributes;
        array<int,7> textBox{};
    };
    map<int,Window> windows;
    map<int,map<int,Region>> regions;
    map<int,int> capacities;
    map<int,Bytes> cursors;
    map<int,Animation> animations;
    unsigned z=0;
    void raise(int id) {
        auto &w=windows.at(id);
        w.visible=true;w.z=++z;
    }
    vector<int> stack()const {
        vector<int> order;
        for(auto &[id,w]:windows)if(w.visible)order.push_back(id);
        sort(order.begin(),order.end(),[&](int a,int b){return windows.at(a).z<windows.at(b).z;});
        return order;
    }
    struct Hit {
        int window=0,control=0;
    };
    Hit hit(int x,int y)const {
        auto order=stack();
        for(auto key=order.rbegin();key!=order.rend();++key) {
            auto &w=windows.at(*key);
            auto set=regions.find(w.attr(12,-1));
            int64_t u=int64_t(x)-w.attr(1),v=int64_t(y)-w.attr(2);
            auto image=canvas.view(*key);
            int width=image?int(image->w):w.attr(3);
            int height=image?int(image->h):w.attr(4);
            if(set==regions.end() || u<0 || v<0 || u>=width || v>=height)continue;
            const int first=w.attr(13),count=w.attr(11);
            if(first<0 || count<=0)continue;
            for(auto it=set->second.lower_bound(first);it!=set->second.end() &&
                it->first-first<count;++it){
                auto &r=it->second;
                // A negative drawing mode is a text-only hit rectangle.
                // The separate 9F switch controls availability.
                if(!r.disabled && r.id>0 && u>=r.x && v>=r.y &&
                   u-r.x<r.w && v-r.y<r.h)return {*key,r.id};
            }
            return {*key,0};
        }
        return {};
    }
    float scale()const {return min(1280.f/width,720.f/height);}
    float originX()const {return (1280.f-width*scale())*.5f;}
    float originY()const {return (720.f-height*scale())*.5f;}
    int cursor=-1;
    string extension;
    int moduleSlot=0;
    bool frozen=false;
    u32 ink(int i) const {
        auto it=palette.find(i);
        if (it==palette.end()) return 0xff000000;
        u32 c=it->second;
        return (c&0xff00ff00u)|((c&255)<<16)|((c>>16)&255);
    }
    bool args(Cursor &r,auto &...values) {return (expr(r,values)&&...);}
    bool arrayArgs(Cursor &r,auto &values) {
        for(int &v:values) if (!expr(r,v)) return false;
        return true;
    }
    bool display(int duration) {
        if(duration<0 || duration>60000) return false;
        if(!frozen && duration) {
            delay=duration;
            scene.fadeMs=duration;
        }
        return true;
    }
    bool draw(const Program &program, Cursor &r, unsigned op) {
        int a=0,b=0,c=0,d=0,e=0,f=0,g=0,h=0;
        string name;
        auto &params=frames.back().params;
        switch(op) {
        case 0x24: {
            tm cal{};
            if(!SlotBank::now(cal))return false;
            params[1]=cal.tm_year+1900;
            params[2]=cal.tm_mon+1;
            params[3]=cal.tm_mday;
            params[4]=cal.tm_wday;
            params[5]=cal.tm_hour;
            params[6]=cal.tm_min;
            params[7]=cal.tm_sec;
            break;
        }
        case 0x31: {
            if(!expr(r,a) || u32(a)>255)return false;
            u32 c=ink(a);
            params[1]=c&255;
            params[2]=(c>>8)&255;
            params[3]=(c>>16)&255;
            break;
        }
        case 0x79: {
            if(!args(r,a,b) || !canvas.attach(b,canvas.view(a)))return false;
            if(layers.contains(a))layers[b]=layers.at(a);
            else layers.erase(b);
            break;
        }
        case 0x32: {
            Typeface font;
            if (!expr(r,a) || u32(a)>255 || !literal(r,font.face) || font.face.size()>1024 ||
                !args(r,font.height,font.weight,font.style,font.size) ||
                font.height<-512 || font.height>512 || font.size<=0 || font.size>512)
                return false;
            fonts[a]=std::move(font);
            break;
        }
        case 0x33: {
            array<int,8> spec{};
            if(!expr(r,a) || u32(a)>255 || !arrayArgs(r,spec) || !canvas.view(spec[0]) ||
               spec[1]<=0 || spec[2]<=0 || spec[6]<spec[5]) return false;
            glyphSets[a]=spec;
            break;
        }
        case 0x34: {
            Program::Key key;
            int flags;
            if (!literal(r,name) || !args(r,a,b,c,d,e,f,g,h,flags) || !resource(name,a,f,key))
                return false;
            auto bitmap=program.picture(key);
            if(!bitmap || !canvas.copy(bitmap,b,c,d,true,g)) return false;
            if(g<0 || g==255)clear(b,c,d,bitmap->w,bitmap->h);
            return display(e);
        }
        case 0x35: {
            array<int,12> v{};
            string expanded;
            if(!literal(r,name) || !arrayArgs(r,v) || !canvas.view(v[0]) ||
               !format(name,expanded,false) ||
               !print(expanded,v[0],v[1],v[2],v[3],v[4],v[5],v[8],v[9],v[11],palette,params))
                return false;
            break;
        }
        case 0x36:
            if(!args(r,a,b,c,d,e,f) || !canvas.focus(a,b,c,d,e,f))return false;
            break;
        case 0x37:
            if(!args(r,a,b,c,d,e,f,g,h) || u32(f)>255 || u32(g)>1 || h< -1 || h>255 ||
               b< -65536 || b>65536 || c< -65536 || c>65536 ||
               d< -65536 || d>65536 || e< -65536 || e>65536)return false;
            if(g){d+=b;e+=c;}
            if(!canvas.fill(a,b,c,d,e,Canvas::withAlpha(ink(f),h==-1?255:h)))return false;
            clear(a,b,c,d-b+1,e-c+1);
            break;
        case 0x40:
            if(!args(r,a,b,c) || u32(c)>1 || !canvas.applyMask(a,b,c!=0))return false;
            break;
        case 0x38:
            if(!args(r,a,b,c,d,e,f) || !canvas.capture(a,b,c,d,e,f) ||
               !copyText(b,a,0,0,e,f,c,d,e,f,false)) return false;
            break;
        case 0x39: {
            if(!args(r,a,b,c,d,e,f,g,h))return false;
            auto img=canvas.view(a);
            if(!canvas.copy(img,b,c,d,true,f) ||
               !copyText(a,b,c,d,img->w,img->h,0,0,img->w,img->h,f>=0 && f<255,f))return false;
            return display(e);
        }
        case 0x3a:
            if(!args(r,a,b,c,d) || !canvas.setCells(a,b,c,d)) return false;
            break;
        case 0x3b:
            if(!args(r,a,b,c,d,e,f,g,h) || !canvas.cell(a,b,c,d,e,true,f)) return false;
            break;
        case 0x3d: {
            array<int,15> v{};
            if(!arrayArgs(r,v) || v[0]<0 || v[0]>3) return false;
            auto image=canvas.view(v[1]);
            if(!image || !canvas.blit(image,v[2],v[3],v[4],v[5],v[6],
                                v[7],v[8],v[9],v[10],v[0]!=2,v[12])) return false;
            if(!copyText(v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],
                         v[0]!=2 || v[12]>=0,v[12]))return false;
            return display(v[11]);
        }
        case 0x3e: {
            if(!args(r,a,b,c) || u32(b)>255) return false;
            auto page=canvas.edit(a);
            if(!page) return false;
            layers.erase(a);
            fill(page->rgba.begin(),page->rgba.end(),c?0:ink(b));
            break;
        }
        case 0x41:
            if(!expr(r,a) || !canvas.attach(0,canvas.view(a))) return false;
            break;
        case 0x42:
            if(!args(r,a,b,c) || !canvas.create(a,b,c)) return false;
            layers.erase(a);
            break;
        case 0x50:
            if(!args(r,a,b) || a<0 || a>600000) return false;
            delay=a;
            break;
        case 0x51:
            if(!args(r,a,b,c) || r.word()!=0xffff) return false;
            inputTable=b;
            lastPoll=nullptr;
            params[1]=params[2]=params[3]=0;
            inputWait=true;
            break;
        case 0x52:
            lastPoll=nullptr;
            params[1]=int(clock-timer);
            break;
        case 0x53:
            timer=clock;
            break;
        case 0x54:
            if(!args(r,a,b) || u32(a)>600000) return false;
            if(clock-timer<u32(a))delay=a-int(clock-timer);
            break;
        case 0x72:
            if(!args(r,a,b) || u32(a)>65535 || b<=0 || b>4096) return false;
            capacities[a]=b;
            regions[a].clear();
            break;
        case 0x81:
            if(!expr(r,a) || !cursors.contains(a)) return false;
            cursor=a;
            break;
        case 0x84:
            fill_n(params.begin()+1,7,0);
            params[1]=mouseX;params[2]=mouseY;
            params[3]=buttons&1;params[4]=(buttons>>1)&1;
            if(auto button=hit(mouseX,mouseY);button.window) {
                params[6]=button.window;params[7]=button.control;
            }
            // A repeated mouse read with no intervening clock sample is
            // an input loop. Return to the host until a real click arrives.
            if(!buttons && lastPoll==&r.module && lastPollPC==frames.back().pc) {
                pollWait=inputWait=true;
                inputTable=-1;
                lastPoll=nullptr;
            } else {
                lastPoll=&r.module;
                lastPollPC=frames.back().pc;
                delay=16;
            }
            buttons=0;
            break;
        case 0x90:
            if(!expr(r,a) || u32(a)>255) return false;
            if(windows.contains(a))windows[a].visible=false;
            break;
        case 0x91:
            if(!args(r,a,b) || u32(a)>255) return false;
            windows[a].mode=b;
            raise(a);
            break;
        case 0x92:
            if(!expr(r,a) || u32(a)>255)return false;
            if(!windows.contains(a)) {
                fill_n(params.begin()+1,4,0);
                params[5]=2;
            } else {
                for(int k=1;k<=4;k++)params[k]=windows.at(a).attr(k);
                params[5]=windows.at(a).visible;
            }
            break;
        case 0x93:
            if(!args(r,a,b,c) || !windows.contains(a))return false;
            windows.at(a).attributes[1]=b;
            windows.at(a).attributes[2]=c;
            break;
        case 0x94: {
            if(!args(r,a,b) || u32(a)>255) return false;
            auto &window=windows[a];
            window.mode=b;
            for(unsigned i=0;i<128;i++) {
                auto key=r.byte();
                if(!r.valid) return false;
                if(key==127) {
                    auto &attr=window.attributes;
                    if(!attr.contains(3) || !attr.contains(4))return false;
                    layers.erase(a);
                    return canvas.create(a,attr[3],attr[4]);
                }
                if(key>=127 || !expr(r,c))return false;
                window.attributes[key]=c;
            }
            return false;
        }
        case 0x95:
            if(!expr(r,a) || !windows.erase(a)) return false;
            layers.erase(a);
            canvas.release(a);
            break;
        case 0x96: {
            Region item{};
            if(!args(r,a,b,item.id,item.x,item.y,item.w,item.h,item.kind,item.graphic) ||
               !capacities.contains(a) || b<0 || b>=capacities.at(a) ||
               item.w<=0 || item.h<=0 || item.w>65536 || item.h>65536) return false;
            regions[a][b]=item;
            break;
        }
        case 0xa1:
            if(!args(r,a,b) || !canvas.tile(a,b))return false;
            layers.erase(a);
            break;
        case 0x9f:
            if(!args(r,a,b,c) || !regions.contains(a) || !regions[a].contains(b) ||
               u32(c)>1) return false;
            regions[a][b].disabled=c!=0;
            break;
        case 0x97:
        case 0x9e:
        case 0x9d:
            if(!expr(r,a) || !windows.contains(a))return false;
            if(op!=0x9d)raise(a);
            else windows[a].visible=false;
            break;
        case 0xcb:
            // The text editor polls for a key and mouse release. A loop
            // that reaches the same key query again waits for real input.
            if(waitingLoop && keyModule==&r.module && keyPC==frames.back().pc && !lastKey){
                keyboardWait=inputWait=true;
                inputTable=-1;
            }
            keyModule=&r.module;
            keyPC=frames.back().pc;
            waitingLoop=false;
            params[1]=lastKey;
            lastKey=0;
            break;
        case 0xcc:
            keyModule=nullptr;
            waitingLoop=false;
            lastKey=0;
            buttons=0;
            break;
        case 0x98:
            if(!args(r,a,b,c) || !windows.contains(a))return false;
            windows.at(a).attributes[12]=c;
            windows.at(a).attributes[13]=b;
            break;
        case 0x99:
            if(!args(r,a,b) || !windows.contains(a) || u32(b)>4096)return false;
            windows[a].attributes[11]=b;
            break;
        case 0x9b:
            if(!expr(r,a) || !windows.contains(a) || !arrayArgs(r,windows[a].textBox)) return false;
            break;
        case 0xd4:
            if(!args(r,a,b,c,d,e,f,g) || u32(g)>1 || !canvas.wipe(a,b,c,d,e,f,g!=0))
                return false;
            break;
        case 0xc4:
            copy(keys.begin(),keys.end(),params.begin()+1);
            break;
        case 0xc7: {
            Animation anim;
            if (!args(r,a,anim.dest,anim.x,anim.y,anim.source,anim.timing,anim.flags) ||
                u32(a)>65535 || (!animations.contains(a) && animations.size()>=128) ||
                !buffers.storage.contains(anim.timing) ||
                !anim.read(canvas,buffers.storage.at(anim.timing)))return false;
            animations[a]=std::move(anim);
            break;
        }
        case 0xc8:
            if(!expr(r,a) || !animations.contains(a)) return false;
            animations.at(a).start=clock;
            animations.at(a).active=true;
            break;
        case 0xc9:
            if(!expr(r,a))return false;
            if(animations.contains(a))animations.at(a).active=false;
            break;
        case 0xc5:
            // Never load code from an imported game. Keep its declared module
            // identity for supported native operations. Other operations fail.
            if(!literal(r,name) || !args(r,a,b) || !ocha_valid_path(name.c_str()) ||
               !lower(name).ends_with(".dll")) return false;
            extension=lower(name);
            moduleSlot=a;
            break;
        default:return false;
        }
        return true;
    }
};
} // namespace supernekox
