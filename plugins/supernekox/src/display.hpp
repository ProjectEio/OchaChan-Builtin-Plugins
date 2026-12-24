#pragma once
#include "machine.hpp"
#include "runtime/stage.hpp"

namespace supernekox {
struct Display: Stage {
    struct Sheet {
        weak_ptr<const Image> image;
        u32 texture=0;
        unsigned used=0;
    };
    using Tile=tuple<const Image*,int,int,int>;
    map<Tile,Sheet> sheets;
    unsigned serial=0;
    void clear() {
        if(makeCurrent())for(auto &[k,v]:sheets)deleteTexture(v.texture);
        sheets.clear();
        Stage::clear();
    }
    void collect() {
        ++serial;
        for(auto it=sheets.begin();it!=sheets.end();) {
            auto &v=it->second;
            if(v.image.expired() || serial-v.used>2) {
                deleteTexture(v.texture);
                it=sheets.erase(it);
            } else ++it;
        }
    }
    u32 sheet(const Bitmap &image,int w,int h,int cell) {
        if(!image || w<=0 || h<=0 || cell<0 || u32(w)>image->w || u32(h)>image->h ||
            u32(cell)>=(image->w/w)*(image->h/h))return 0;
        auto &s=sheets[{image.get(),w,h,cell}];
        s.used=serial;
        if(s.texture && s.image.lock()==image)return s.texture;
        if(s.texture)deleteTexture(s.texture);
        s.image=image;
        if(u32(w)==image->w && u32(h)==image->h)
            s.texture=uploadTexture(image->rgba.data(),image->w,image->h);
        else {
            vector<u32> part(size_t(w)*h);
            int columns=image->w/w;
            u32 sx=(cell%columns)*w,sy=(cell/columns)*h;
            for(int y=0;y<h;y++)
                copy_n(&image->rgba[(sy+y)*image->w+sx],w,&part[size_t(y)*w]);
            s.texture=uploadTexture(part.data(),w,h);
        }
        return s.texture;
    }
    void paint(const Player &p,const Bitmap &img,float x,float y,float w,float h,u32 alpha=255,
               int cell=0,int tw=0,int th=0) {
        if(!ready || !img || !alpha)return;
        auto texture=sheet(img,tw?tw:int(img->w),th?th:int(img->h),cell);
        float s=p.scale();
        drawQuad(texture,p.originX()+x*s,p.originY()+y*s,w*s,h*s,(alpha<<24)|0xffffff,false);
    }
    void skin(const Player &p,const Bitmap &image,float x,float y,float w,float h){
        if(!image || !image->w || !image->h || image->w%3 || image->h%3)return;
        int tw=image->w/3,th=image->h/3;
        float borderX=min(w*.5f,float(tw)),borderY=min(h*.5f,float(th));
        float xs[]={x,x+borderX,x+w-borderX,x+w};
        float ys[]={y,y+borderY,y+h-borderY,y+h};
        for(int row=0;row<3;row++)for(int column=0;column<3;column++)
            paint(p,image,xs[column],ys[row],xs[column+1]-xs[column],ys[row+1]-ys[row],
                  255,row*3+column,tw,th);
    }
    void letters(const Program &arc,const Player &p,int id,float x,float y,
                 int startRow=INT32_MIN,int endRow=INT32_MAX) {
        auto it=p.layers.find(id);
        if(!arc.output || it==p.layers.end())return;
        auto &list=it->second;
        float s=p.scale();
        for(size_t i=0;i<list.size();) {
            auto &a=list[i++];
            if(a.y<startRow || a.y>=endRow)continue;
            int end=a.x+a.size*Profile::length(a.glyph)/2;
            string run=a.glyph;
            // Preserve absolute character positions for ruby and spacing,
            // batching only contiguous full-width runs in one typeface.
            if(Profile::length(a.glyph)==2)while(i<list.size()) {
                auto &b=list[i];
                if(b.x!=end || b.y!=a.y || b.color!=a.color || b.size!=a.size ||
                    b.shadowX!=a.shadowX || b.shadowY!=a.shadowY ||
                    Profile::length(b.glyph)!=2)break;
                run+=b.glyph;
                end+=b.size;
                ++i;
            }
            float left=x+a.x,top=y+a.y;
            if(left>=p.width || top>=p.height || end+x<=0 || top+a.size<=0)continue;
            float width=min(p.width-left,float(end-a.x+a.size));
            auto label=[&](int dx,int dy,u32 color){
                ocha_draw_text(arc.output,0,p.originX()+(left+dx)*s,p.originY()+(top+dy)*s,
                               a.size*s,width*s,color,run.c_str());
            };
            if(a.shadowX || a.shadowY)label(a.shadowX,a.shadowY,a.color&0xff000000);
            label(0,0,a.color);
        }
    }
    bool button(const Program &arc,const Player &p,const Graphics::Region &r,float x,float y,
                bool selected) {
        if(r.w<=0 || r.h<=0 || r.graphic<=0)return false;
        auto icon=p.canvas.view(r.graphic);
        if(!icon || (r.kind!=2 && r.kind!=4 && r.kind!=6) || icon->w!=u32(r.w) ||
           (icon->h!=u32(r.h) && icon->h!=u32(2*r.h)))return false;
        int row=selected && icon->h==u32(2*r.h)?1:0;
        paint(p,icon,x+r.x,y+r.y,r.w,r.h,255,row,r.w,r.h);
        if(p.layers.contains(r.graphic))
            letters(arc,p,r.graphic,x+r.x,y+r.y-row*r.h,row*r.h,(row+1)*r.h);
        return true;
    }
    void controls(const Program &arc,const Player &p,int id,float x,float y,Graphics::Hit hit) {
        auto &w=p.windows.at(id);
        int first=w.attr(13),count=w.attr(11);
        auto group=p.regions.find(w.attr(12,-1));
        if(group==p.regions.end() || first<0 || count<=0 ||
           (!p.choices.empty() && id==p.currentWindow))return;
        for(auto it=group->second.lower_bound(first);it!=group->second.end() &&
            it->first-first<count;++it) {
            const auto &r=it->second;
            if(r.disabled || r.id<=0)continue;
            bool active=hit.window==id && hit.control==r.id;
            if(!button(arc,p,r,x,y,active) && active && (r.kind==1 || r.kind==-1)) {
                auto color=p.palette.contains(r.graphic)?p.palette.at(r.graphic):0xffffff;
                auto s=p.scale();
                drawColorRect(p.originX()+(x+r.x)*s,p.originY()+(y+r.y)*s,r.w*s,r.h*s,
                              (color&0xffffff)|0x57000000);
            }
        }
    }
    void motion(const Player &p,int id,float x,float y) {
        for(auto &[slot,a]:p.animations) {
            if(a.dest!=id)continue;
            auto key=a.at(p.clock);
            if(!key)continue;
            auto found=p.canvas.pages.find(a.source);
            if(found==p.canvas.pages.end())continue;
            auto &cell=found->second;
            int w=cell.tileWidth,h=cell.tileHeight;
            paint(p,cell.view(),x+a.x+key->x,y+a.y+key->y,w,h,255,key->cell,w,h);
        }
    }
    void scene(const Program &arc,const Player &p,const Picture &before,float progress,
               u64=0,u64=0,bool hidden=false) {
        collect();
        drawColorRect(0,0,1280,720,0xff000000);
        paint(p,p.scene.canvas,0,0,p.width,p.height);
        if(p.scene.fadeMs>0 && progress<1) {
            u32 alpha=u32(255*(1-clamp(progress,0.f,1.f)));
            if(before.canvas)paint(p,before.canvas,0,0,p.width,p.height,alpha);
            else drawColorRect(p.originX(),p.originY(),p.width*p.scale(),p.height*p.scale(),alpha<<24);
        }
        motion(p,0,0,0);
        if(hidden)return;
        letters(arc,p,0,0,0);
        auto hit=p.hit(p.mouseX,p.mouseY);
        for(auto id:p.stack()) {
            auto &w=p.windows.at(id);
            float x=w.attr(1),y=w.attr(2);
            auto page=p.canvas.view(id);
            float width=page?float(page->w):float(w.attr(3));
            float height=page?float(page->h):float(w.attr(4));
            if(w.attr(5)==512)paint(p,p.canvas.view(w.attr(6,-1)),x,y,width,height);
            if(w.attr(5)==256)skin(p,p.canvas.view(w.attr(6,-1)),x,y,width,height);
            paint(p,page,x,y,width,height);
            controls(arc,p,id,x,y,hit);
            motion(p,id,x,y);
            letters(arc,p,id,x,y);
        }
    }
    void choice(const Program &arc,const Player &p,const Choice &item,bool selected) {
        if(!arc.output || !p.windows.contains(p.currentWindow))return;
        auto &w=p.windows.at(p.currentWindow);
        size_t index=size_t(&item-p.choices.data());
        if(auto r=p.optionRegion(index);r && button(arc,p,*r,w.attr(1),w.attr(2),selected))return;
        float scale=p.scale(),fontSize=20;
        if(auto it=p.fonts.find(w.attr(21));it!=p.fonts.end())fontSize=it->second.size;
        float size=min(item.h*.8f,fontSize*scale);
        if(w.attr(5)!=256)drawColorRect(item.x,item.y,item.w,item.h,0xca17182a);
        if(selected)drawColorRect(item.x,item.y,item.w,item.h,0x6786b4fe);
        float py=item.y+(item.h-size*1.1f)*.5f;
        ocha_draw_text(arc.output,1,item.x+scale,py+scale,size,item.w,0xee000000,item.label.c_str());
        ocha_draw_text(arc.output,1,item.x,py,size,item.w,selected?0xfffff1a2:0xffffffff,item.label.c_str());
    }
};
} // namespace supernekox
