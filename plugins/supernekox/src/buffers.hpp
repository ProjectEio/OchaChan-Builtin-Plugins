#pragma once
#include "snx.hpp"

namespace supernekox {
// The byte, word and long views can point into the same allocation. Views
// retain the slot number and base offset, never a pointer across a VM copy.
struct Buffers {
    struct View { int slot=-1; size_t offset=0; };
    struct Address { int slot=-1; size_t offset=0; unsigned width=0; };
    array<View,11> views{};
    map<int,Bytes> storage;
    size_t used=0;
    bool make(int id,int size) {
        if (id<0 || id>65535 || size<1 || size>4<<20 ||
            (storage.size()>=256 && !storage.contains(id))) return false;
        auto old=storage.find(id);
        size_t next=used+size-(old==storage.end()?0:old->second.size());
        if(next>16<<20) return false;
        release(id);
        used=next;
        storage[id].resize(size);
        return true;
    }
    bool release(int id) {
        auto it=storage.find(id);
        if(it==storage.end()) return false;
        used-=it->second.size();
        storage.erase(it);
        for(auto &v:views) if(v.slot==id)v={};
        return true;
    }
    bool bind(int type,int id,int offset) {
        if(type<4 || type>=int(views.size()) || offset<0 || !storage.contains(id) ||
            size_t(offset)>=storage.at(id).size()) return false;
        views[type]={id,size_t(offset)};
        return true;
    }
    bool read(int type,int index,int &value,Address &address) const {
        if (type<5 || type>10 || index<0) return false;
        auto &v=views[type];
        auto it=storage.find(v.slot);
        if(it==storage.end()) return false;
        unsigned width=type==5 || type==8 || type==9 ? 2 : type==7 || type==10 ? 4 : 1;
        size_t pos=v.offset+size_t(index)*width;
        if (pos+width>it->second.size()) return false;
        auto p=it->second.data()+pos;
        value=width==4 ? int32_t(le(p)) : width==2 ? int(le16(p)) : int(*p);
        address={v.slot,pos,width};
        return true;
    }
    bool transfer(int from,int to,int destOffset,int sourceOffset,int length) {
        if(!storage.contains(from) || !storage.contains(to) || length<0 ||
           sourceOffset<0 || destOffset<0)return false;
        auto &src=storage.at(from);
        auto &dest=storage.at(to);
        if(size_t(sourceOffset)+length>src.size() || size_t(destOffset)+length>dest.size())
            return false;
        if(length)memmove(dest.data()+destOffset,src.data()+sourceOffset,length);
        return true;
    }
    bool write(Address address,int value) {
        auto it=storage.find(address.slot);
        if(it==storage.end() || address.offset+address.width>it->second.size()) return false;
        for(unsigned i=0;i<address.width;++i)
            it->second[address.offset+i]=u8(u32(value)>>(8*i));
        return true;
    }
};
} // namespace supernekox
