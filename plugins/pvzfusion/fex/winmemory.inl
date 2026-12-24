inline bool WinRuntime::memory(std::string_view name, HostCall &a) {
    const auto x=a[0], y=a[1], z=a[2], w=a[3];
    auto &r=a.result;
    std::lock_guard<std::mutex> guard(lock);
    if (name=="VirtualAlloc") {
        size_t size=(y+4095)&~size_t(4095);
        if(!size || size<y || size>size_t(1)<<33) { current->error(8); return true; }
        if (x) {
            for (auto &reg:regions) if (reg.own && reg.contains(x) && size<=reg.size-(x-reg.addr)) {
                reg.protection=uint32_t(w);
                reg.state=0x1000;
                r=x;
                return true;
            }
            current->error(487);
            return true;
        }
        auto *p=static_cast<uint8_t *>(mmap(nullptr,size+65536,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
        if(p==MAP_FAILED) { current->error(8); return true; }
        size_t prefix=(-uintptr_t(p))&65535;
        if(prefix) munmap(p,prefix);
        munmap(p+prefix+size,65536-prefix);
        r=uintptr_t(p)+prefix;
        regions.push_back({r,size,uint32_t(w),(z&0x1000)?0x1000u:0x2000u,0x20000,true});
    }
    else if (name=="VirtualFree" || name=="UnmapViewOfFile") {
        for (auto it=regions.begin();it!=regions.end();++it) {
            if(!it->own || !it->contains(x)) continue;
            if (name=="VirtualFree" && (z&0x4000)) {
                size_t size=y?y:it->size;
                if(size<=it->size-(x-it->addr)) r=!madvise(reinterpret_cast<void *>(x),size,MADV_DONTNEED);
            } else if(x==it->addr) {
                r=!munmap(reinterpret_cast<void *>(x),it->size);
                if(r) regions.erase(it);
            }
            break;
        }
        if(!r) current->error(487);
    }
    else if (name=="VirtualQuery") {
        // Android may tag native heap pointers. VirtualQuery compares page
        // addresses, while allocator callbacks must keep the original tag.
        const uintptr_t query = x & 0x00ff'ffff'ffff'ffffULL;
        struct Info {
            uintptr_t address,allocation;
            uint32_t initial,pad;
            size_t size;
            uint32_t state,protection,type,pad2;
        };
        static_assert(sizeof(Info)==48);
        if(z<sizeof(Info) || query>0x7ffffffeffff) { current->error(87); return true; }
        auto &m=current->machine;
        const auto address=query&~uintptr_t(4095);
        Region result{address,0,1,0x10000,0,false};
        uintptr_t next=0x7fffffff0000;
        if(query>=m.stackLow() && query<m.stackHigh()) result={m.stackLow(),m.stackHigh()-m.stackLow(),4,0x1000,0x20000,false};
        else {
            for(auto &[id,h]:handles) {
                if(query>=h->low && query<h->high) {
                    result={h->low,h->high-h->low,4,0x1000,0x20000,false};
                    break;
                }
            }
            for(auto &reg:regions) {
                if (reg.contains(query)) { result=reg; break; }
                if (reg.addr>query) next=std::min(next,reg.addr);
            }
        }
        if (!result.size) result.size=next-result.addr;
        auto base=result.state==0x10000?0:result.addr;
        *a.ptr<Info>(1)={address,base,result.protection,0,result.size-(address-result.addr),result.state,result.protection,result.type,0};
        r=sizeof(Info);
    }
    else return false;
    return true;
}
