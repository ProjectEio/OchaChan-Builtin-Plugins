#pragma once
#include "profile.hpp"

namespace supernekox {
struct Letter {
    string glyph;
    int x=0,y=0,size=0;
    u32 color=0;
    int shadowX=0,shadowY=0;
    int anchorX=0,anchorY=0;
};
struct Lettering {
    struct Typeface {
        string face;
        int height=0,weight=0,style=0,size=0;
    };
    map<int,Typeface> fonts;
    map<int,vector<Letter>> layers;
    void clear(int page,int x,int y,int w,int h) {
        auto it=layers.find(page);
        if(it==layers.end())return;
        erase_if(it->second,[&](const Letter &l){
            return l.x>=x && l.y>=y && l.x<int64_t(x)+w && l.y<int64_t(y)+h;
        });
    }
    bool copyText(int src,int dest,int x,int y,int w,int h,int sx,int sy,int sw,int sh,bool blend,int opacity=-1) {
        if(!opacity)return true;
        if(!layers.contains(src) && !layers.contains(dest))return true;
        vector<Letter> added;
        if(auto it=layers.find(src);it!=layers.end()) {
            for(auto &g:it->second) {
                if(g.x<sx || g.x>=int64_t(sx)+sw || g.y<sy || g.y>=int64_t(sy)+sh)continue;
                auto next=g;
                if(opacity>=0)next.color=(g.color&0xffffff)|((((g.color>>24)*opacity+127)/255)<<24);
                next.x=x+int(int64_t(g.x-sx)*w/sw);
                next.y=y+int(int64_t(g.y-sy)*h/sh);
                next.anchorX=next.x;
                next.anchorY=next.y;
                next.size=clamp(g.size*min(w,h)/min(sw,sh),1,512);
                added.push_back(std::move(next));
            }
        }
        if(!blend || !added.empty())clear(dest,x,y,w,h);
        if(added.empty())return true;
        auto &out=layers[dest];
        if(out.size()+added.size()>16384)return false;
        out.insert(out.end(),make_move_iterator(added.begin()),make_move_iterator(added.end()));
        return true;
    }
    static int number(char ch) {
        if(ch>='0' && ch<='9')return ch-'0';
        if(ch>='a' && ch<='z')return ch-'a'+10;
        if(ch>='A' && ch<='Z')return ch-'A'+10;
        return -1;
    }
    bool print(string_view data,int dest,int x,int y,int spacing,int face,int color,
               int dx,int dy,int alpha,const map<int,u32>&palette,array<int,32>&params) {
        if(!fonts.contains(face) || u32(color)>255 || u32(spacing)>4096 ||
           alpha<-1 || alpha>255 || x< -65536 || x>65536 || y< -65536 || y>65536 ||
           dx< -512 || dx>512 || dy< -512 || dy>512) return false;
        auto &runs=layers[dest];
        int top=y;
        erase_if(runs,[&](const Letter &old){return old.anchorX==x && old.anchorY==y;});
        int left=x, base=y, ruby=0, storedFace=face;
        bool overlay=false;
        while(!data.empty()) {
            if(data.front()=='@') {
                if(data.size()<2)return false;
                char cmd=data[1];
                data.remove_prefix(2);
                auto digits=[&](int n,int &out){
                    if(data.size()<size_t(n))return false;
                    out=0;
                    while(n--) {
                        int d=number(data.front());
                        if(d<0)return false;
                        out=n?d:out*10+d;
                        data.remove_prefix(1);
                    }
                    return true;
                };
                switch(cmd) {
                case 'n':case 'N':x=left;y+=spacing;continue;
                case 'C':case 'c':if(!digits(1,color))return false;continue;
                case 'F':case 'f':if(!digits(1,face) || !fonts.contains(face))return false;continue;
                case 'P':case 'p':case 'x':case 'X':{
                    int style=0;
                    if(!digits(1,style))return false;
                    continue;
                }
                case 'L': case 'l': {int delta;if(!digits(2,delta))return false;y+=delta;continue;}
                case 'B':case 'b':{
                    int delta=0;
                    if(!digits(2,delta))return false;
                    x+=delta;continue;
                }
                case 'I':case 'i':overlay=true;base=y;storedFace=face;ruby=x;continue;
                case 'K':case 'k':{
                    int delta=0;
                    if(!digits(2,delta))return false;
                    y-=delta;continue;
                }
                case 'J':case 'j':if(!overlay)return false;
                    overlay=false;x=ruby;y=base;face=storedFace;continue;
                case '@':break;
                default:return false;
                }
                data=string_view(data.data()-1,data.size()+1);
            }
            size_t n=1;
            while(n<data.size() && (u8(data[n])&0xc0)==0x80)++n;
            auto glyph=data.substr(0,n);
            data.remove_prefix(n);
            int size=fonts.at(face).size;
            int step=(Profile::length(glyph)*size+1)/2;
            if(alpha!=0 && glyph!=" " && glyph!="\xe3\x80\x80") {
                if(runs.size()>=16384)return false;
                u32 argb=palette.contains(color)?palette.at(color):0xffffffff;
                runs.push_back({string(glyph),x,y,size,(argb&0xffffff)|(u32(alpha==-1?255:alpha)<<24),dx,dy,left,top});
            }
            x+=step;
        }
        params[1]=x;
        params[2]=y+spacing;
        return !overlay;
    }
};
} // namespace supernekox
