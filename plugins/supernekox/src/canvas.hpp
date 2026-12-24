#pragma once
#include "state.hpp"
#include "runtime/scene_state.hpp"

namespace supernekox {
struct Picture : Scene {
    Bitmap canvas;
};

// Destination buffers are copy-on-write. An image already being presented
// or used as a source retains its exact contents across further draws.
struct Canvas {
    struct Cell {
        Bitmap loaded;
        shared_ptr<Image> surface;
        int tileWidth=0,tileHeight=0,cells=1,columns=1,group=1;
        Bitmap view() const {return surface?surface:loaded;}
    };
    map<int,Cell> pages;
    size_t pixels=0;
    int width=800,height=600;
    Bitmap view(int slot) const {
        auto it=pages.find(slot);
        return it==pages.end()?nullptr:it->second.view();
    }
    bool replace(int slot,Cell cell) {
        if(slot<0 || slot>65535 || (!pages.contains(slot) && pages.size()>=512)) return false;
        auto img=cell.view(),prev=view(slot);
        if(!img || !validSize(img->w,img->h)) return false;
        auto next=pixels+img->rgba.size()-(prev?prev->rgba.size():0);
        if(next>48u<<20) return false;
        pixels=next;
        pages.insert_or_assign(slot,std::move(cell));
        return true;
    }
    void release(int slot) {
        if(auto image=view(slot)) {
            pixels-=image->rgba.size();
            pages.erase(slot);
        }
    }
    bool attach(int slot,Bitmap image) {
        return replace(slot,{std::move(image),{}});
    }
    bool create(int slot,int w,int h) {
        if(!validSize(w,h)) return false;
        auto p=make_shared<Image>();
        p->w=w; p->h=h;
        p->rgba.resize(size_t(w)*h);
        return replace(slot,{{},std::move(p)});
    }
    Image *edit(int slot) {
        if(!pages.contains(slot) && (slot<0 || slot>=32 || !create(slot,width,height)))
            return nullptr;
        auto &cell=pages.at(slot);
        if(!cell.surface || cell.surface.use_count()>1) {
            cell.surface=make_shared<Image>(*cell.view());
            cell.loaded.reset();
        }
        return cell.surface.get();
    }
    bool setCells(int slot,int w,int h,int count) {
        auto img=view(slot);
        // A sheet may be vertical or horizontal. The last operand is
        // the group size, e.g. two cells per state in a button atlas.
        if(!img || !validSize(w,h) || count<1)return false;
        int columns=max(1,int(img->w)/w),rows=max(1,int(img->h)/h);
        if(count>columns*rows)return false;
        auto &cell=pages.at(slot);
        cell.tileWidth=w;
        cell.tileHeight=h;
        cell.group=count;
        cell.columns=columns;
        cell.cells=columns*rows;
        return true;
    }
    static u32 withAlpha(u32 src,u32 a) {
        return (a<<24)|(((src&255)*a+127)/255)|(((((src>>8)&255)*a+127)/255)<<8)|
            (((((src>>16)&255)*a+127)/255)<<16);
    }
    bool tile(int dest,int src) {
        auto pattern=view(src);
        if(!pattern || !view(dest))return false;
        auto target=edit(dest);
        if(!target)return false;
        for(u32 y=0;y<target->h;++y) {
            auto row=&pattern->rgba[y%pattern->h*pattern->w];
            for(u32 x=0;x<target->w;++x)target->rgba[y*target->w+x]=row[x%pattern->w];
        }
        return true;
    }
    bool applyMask(int dest,int src,bool invert) {
        auto mask=view(src);
        if(!mask || !view(dest))return false;
        auto target=edit(dest);
        if(!target || target->w!=mask->w || target->h!=mask->h)return false;
        for(size_t i=0;i<target->rgba.size();i++) {
            u32 a=mask->rgba[i]&255;
            target->rgba[i]=withAlpha(target->rgba[i],invert?255-a:a);
        }
        return true;
    }
    bool cell(int source,int index,int dest,int x,int y,bool blend,int opacity=-1) {
        auto it=pages.find(source);
        if(it==pages.end() || index<0 || index>=it->second.cells) return false;
        auto &s=it->second;
        auto img=s.view();
        int w=s.tileWidth?s.tileWidth:int(img->w);
        int h=s.tileHeight?s.tileHeight:int(img->h);
        int across=s.columns;
        return across>0 && blit(img,dest,x,y,w,h,index%across*w,index/across*h,w,h,blend,opacity);
    }
    // The editor calls 36 twice on the same vertical span to blink the
    // caret. Selection images use the alternate, stippled outline mode.
    bool focus(int slot,int x,int y,int x1,int y1,int mode) {
        if(x< -65536 || x>65536 || y< -65536 || y>65536 || x1< -65536 ||
           x1>65536 || y1< -65536 || y1>65536 || u32(mode)>1)return false;
        auto target=edit(slot);
        if(!target)return false;
        if(x>x1)swap(x,x1);
        if(y>y1)swap(y,y1);
        auto toggle=[&](int u,int v){
            if(u32(u)>=target->w || u32(v)>=target->h || (mode && ((u+v)&1)))return;
            auto &c=target->rgba[v*target->w+u];
            u32 a=c>>24;
            c=(a<<24)|((a*0x10101u)-(c&0xffffff));
        };
        for(int u=max(0,x);u<=min(int(target->w)-1,x1);++u){
            toggle(u,y);
            if(y1!=y)toggle(u,y1);
        }
        for(int v=max(0,y+1);v<=min(int(target->h)-1,y1-1);++v){
            toggle(x,v);
            if(x1!=x)toggle(x1,v);
        }
        return true;
    }
    bool fill(int slot,int left,int top,int right,int bottom,u32 color) {
        if(right<left || bottom<top) return false;
        auto p=edit(slot);
        if (!p) return false;
        left=max(0,left);top=max(0,top);
        right=min(int(p->w)-1,right); bottom=min(int(p->h)-1,bottom);
        if (right>=left) for(int y=top;y<=bottom;++y)
            fill_n(&p->rgba[size_t(y)*p->w+left],right-left+1,color);
        return true;
    }
    static u32 over(u32 fg,u32 bg) {
        u32 remain=255-(fg>>24);
        if (!remain) return fg;
        if (remain==255) return bg;
        u32 v=0;
        for (unsigned i=0;i<32;i+=8)
            v |= min(255u, ((fg>>i)&255)+(((bg>>i)&255)*remain+127)/255)<<i;
        return v;
    }
    // Both memory and texture pixels are premultiplied. A constant opacity
    // multiplies all four components, including an existing alpha mask.
    static u32 modulate(u32 color,unsigned opacity){
        u32 pixel=0;
        for(unsigned bit=0;bit<32;bit+=8)
            pixel|=((((color>>bit)&255)*opacity+127)/255)<<bit;
        return pixel;
    }
    bool blit(Bitmap source,int dest,int x,int y,int w,int h,int sx,int sy,int sw,int sh,bool blend,
              int opacity=-1) {
        if(!source || opacity< -1 || opacity>255 || !validSize(w,h) || !validSize(sw,sh) ||
            x < -65536 || y < -65536 || x>65536 || y>65536 ||
            sx < -65536 || sy < -65536 || sx>65536 || sy>65536) return false;
        if(!opacity && view(dest))return true;
        auto p=edit(dest);
        if (!p) return false;
        int l=max(0,-x),r=min(w,int(p->w)-x);
        int t=max(0,-y),b=min(h,int(p->h)-y);
        if(w==sw){l=max(l,-sx);r=min(r,int(source->w)-sx);}
        if(h==sh){t=max(t,-sy);b=min(b,int(source->h)-sy);}
        if(r<=l || b<=t || !opacity)return true;
        if(opacity>0)blend=true;
        for(int j=t;j<b;++j) {
            int v=sy+j*sh/h;
            if (u32(v)>=source->h) continue;
            auto src=&source->rgba[v*source->w];
            auto row=&p->rgba[(y+j)*p->w];
            if(w==sw && !blend){
                copy_n(src+(sx+l),r-l,row+(x+l));
                continue;
            }
            for (int i=l;i<r;++i) {
                int u=sx+(w==sw?i:i*sw/w);
                if (u32(u)>=source->w) continue;
                auto c=src[u];
                if(opacity>=0 && opacity<255)c=modulate(c,opacity);
                auto &pixel=row[x+i];
                pixel=blend?over(c,pixel):c;
            }
        }
        return true;
    }
    bool copy(Bitmap source,int dest,int x,int y,bool blend,int opacity=-1) {
        return source && blit(source,dest,x,y,source->w,source->h,0,0,source->w,source->h,blend,opacity);
    }
    // D4 uses a strip of square monochrome tiles. Each black texel
    // selects the corresponding source pixels in that pass of the wipe.
    bool wipe(int pattern,int src,int dest,int x,int y,int pass,bool inverse) {
        auto mask=view(pattern),image=view(src);
        if(!mask || !image || !mask->w || mask->h%mask->w ||
           u32(pass)>=mask->h/mask->w || x< -65536 || x>65536 ||
           y< -65536 || y>65536)return false;
        auto p=edit(dest);
        if(!p)return false;
        int tile=mask->w;
        int lastX=min(int(image->w),int(p->w)-x);
        int lastY=min(int(image->h),int(p->h)-y);
        for(int j=max(0,-y);j<lastY;++j) {
            auto row=&mask->rgba[(pass*tile+j%tile)*tile];
            for(int i=max(0,-x);i<lastX;++i)
                if(((row[i%tile]&255)<128)!=inverse)
                    p->rgba[(j+y)*p->w+x+i]=image->rgba[j*image->w+i];
        }
        return true;
    }
    bool capture(int dest,int src,int x,int y,int w,int h) {
        auto image=view(src);
        return image && create(dest,w,h) && blit(std::move(image),dest,0,0,w,h,x,y,w,h,false);
    }
};
} // namespace supernekox
