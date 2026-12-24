#pragma once
#include "gpc.hpp"
#include "runtime/image.hpp"
#include <memory>

namespace supernekox {
using Bitmap=shared_ptr<const Image>;
inline bool validSize(int w,int h) {
    return w>0 && h>0 && w<=8192 && h<=8192 && u64(w)*h<=8u<<20;
}
inline u32 pixel(const u8 *s,bool alpha=false) {
    u32 a=alpha?s[3]:255;
    return (a<<24) | ((a*s[0]/255)<<16) | ((a*s[1]/255)<<8) | (a*s[2]/255);
}
inline Bitmap bitmap(const Bytes &bytes) {
    if (bytes.size()<18) return nullptr;
    auto p=bytes.data();
    auto image=make_shared<Image>();
    if(p[0]=='B' && p[1]=='M') {
        if(bytes.size()<54 || le(p+14)<40 || le(p+14)>bytes.size()-14 ||
           le16(p+26)!=1 || le(p+30)) return nullptr;
        size_t start=le(p+10),palette=14+le(p+14);
        int width=int(le(p+18)),height=int(le(p+22)),bits=le16(p+28);
        if ((bits!=1 && bits!=4 && bits!=8 && bits!=24 && bits!=32) || height==INT32_MIN ||
            !validSize(width,abs(height)) || start<palette || start>bytes.size()) return nullptr;
        image->w=width;
        image->h=abs(height);
        size_t stride=((size_t(width)*bits+31)/32)*4;
        u32 colors=bits<=8 ? (le(p+46)?le(p+46):1u<<bits) : 0;
        if (stride*image->h>bytes.size()-start ||
          (bits<=8 && (colors>(1u<<bits) || colors*4>start-palette))) return nullptr;
        image->rgba.resize(size_t(width)*image->h);
        for(unsigned y=0;y<image->h;++y) {
            auto src=p+start+stride*(height>0?image->h-y-1:y);
            for(int x=0;x<width;++x) {
                auto sample=src+size_t(x)*bits/8;
                if (bits<=8) {
                    unsigned index=(*sample>>(8-bits-((x*bits)&7)))&((1u<<bits)-1);
                    if (index>=colors) return nullptr;
                    sample=p+palette+index*4;
                }
                image->rgba[y*width+x]=pixel(sample);
            }
        }
        return image;
    }
    // Targa true-colour members carry their own origin flags. Convert the
    // alpha channel to the premultiplied representation used by GLES.
    if (p[1] || (p[2]!=2 && p[2]!=10) || (p[16]!=24 && p[16]!=32) ||
        (p[17]&0xc0) || ((p[17]&15)!=0 && (p[17]&15)!=8)) return nullptr;
    image->w=le16(p+12);
    image->h=le16(p+14);
    size_t start=18+p[0],stride=p[16]/8;
    if (!validSize(image->w,image->h) || start>=bytes.size()) return nullptr;
    size_t size=image->w*image->h;
    if(p[2]==2 && size*stride>bytes.size()-start) return nullptr;
    image->rgba.resize(size);
    for (size_t i=0;i<size;) {
        bool repeat=false;
        size_t count=size-i;
        if(p[2]==10) {
            if(start==bytes.size()) return nullptr;
            auto tag=bytes[start++];
            count=(tag&127)+1;
            repeat=tag&128;
        }
        size_t used=(repeat?1:count)*stride;
        if(count>size-i || used>bytes.size()-start) return nullptr;
        for(size_t j=0;j<count;++j,++i) {
            unsigned x=i%image->w,y=i/image->w;
            if(p[17]&16) x=image->w-1-x;
            if(!(p[17]&32)) y=image->h-1-y;
            image->rgba[y*image->w+x]=pixel(p+start+(repeat?0:j*stride),stride==4);
        }
        start+=used;
    }
    return image;
}
} // namespace supernekox
