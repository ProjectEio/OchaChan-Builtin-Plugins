#pragma once
#include "image64.hpp"
#include "machine64.hpp"
#include <array>
#include <vector>
namespace fusion64 {

// GameAssembly uses x64 PE UNWIND_INFO and MSVC's compressed FH4 tables.
// Process the managed wrapper thrown by this build. The game executes its
// own cleanup/catch funclets and continuations under the guest ABI.
class ManagedUnwind {
    const Image &image;
    Machine &cpu;
    HostCall &call;
    HostCall::Transfer &resume;
    uint64_t &rsp;
    bool valid=true;
    uintptr_t base;
    uint32_t pc;
    struct Function { uint32_t begin,end,info; };
    struct Reader {
        ManagedUnwind &self;
        size_t at;
        template<class T> T get() {
            T v{};
            if(at>self.image.size() || sizeof(T)>self.image.size()-at) self.valid=false;
            else std::memcpy(&v,reinterpret_cast<const void *>(self.base+at),sizeof(T));
            at+=sizeof(T);
            return v;
        }
        uint8_t byte(){ return get<uint8_t>(); }
        uint32_t word(){return get<uint32_t>();}
        uint32_t var() {
            uint32_t b=byte();
            if ((b&15)==15) return word();
            unsigned n=1;
            while(b&(1u<<(n-1))) { b|=uint32_t(byte())<<(8*n); ++n; }
            return b>>n;
        }
    };
    template<class T=uintptr_t> T stack(uintptr_t at) {
        T result{};
        if(at<cpu.stackLow() || at>cpu.stackHigh()-sizeof(T)) valid=false;
        else std::memcpy(&result,reinterpret_cast<const void *>(at),sizeof(T));
        return result;
    }
    Function lookup() const {
        size_t lo=0,hi=image.exceptions.size()/12;
        while(lo<hi) {
            auto mid=(lo+hi)/2;
            Function fn{};
            std::memcpy(&fn,image.exceptions.data()+mid*12,12);
            if(pc<fn.begin) hi=mid;
            else if(pc>=fn.end) lo=mid+1;
            else return fn;
        }
        return {};
    }
    struct Catch {
        uint32_t handler=0, object=0, flags=0;
        std::array<uint32_t,2> cont{};
        uint8_t count=0;
    };
    static bool executable(uint32_t rva) { return rva>=0x1000 && rva<0x2bfc000; }
    bool match(Reader &handlers, Catch &found, uint32_t start) {
        auto n=handlers.var();
        if(n>1024) { valid=false; return false; }
        for(uint32_t i=0;valid && i<n;++i) {
            Catch c;
            auto flags=handlers.byte();
            c.flags=flags&1?handlers.var():0;
            uint32_t type=flags&2?handlers.word():0;
            if(flags&4) c.object=handlers.var();
            c.handler=handlers.word();
            c.count=(flags>>4)&3;
            if(c.count>2) { valid=false; return false; }
            for(unsigned j=0;j<c.count;++j)
                c.cont[j]=(flags&8)?handlers.word():start+handlers.var();
            if(type==0x38b97b0 || !type) { found=c;return valid; }
        }
        return false;
    }
    bool cleanup(uint32_t table,int state,int stop) {
        if(state<stop || !table) return true;
        Reader data{*this,table};
        if(uint32_t(state)>=data.var() || state>8192) return false;
        struct Action { size_t pos,prev; uint32_t rva,offset,kind; };
        std::vector<Action> actions;
        for(int i=0;i<=state && valid;++i) {
            const auto pos=data.at;
            const auto code=data.var();
            const auto kind=code&3;
            actions.push_back({pos,pos-(code>>2),kind?data.word():0,
                               kind==1 || kind==2?data.var():0,kind});
        }
        if(!valid || actions.empty()) return false;
        for(int i=state;i>=stop;) {
            const auto &a=actions[size_t(i)];
            if(a.kind) {
                if(!executable(a.rva)) return false;
                auto arg=a.kind==3?0:rsp+a.offset;
                if(a.kind==2) arg=stack(arg);
                if(!valid || !cpu.call(base+a.rva,{arg,rsp})) return false;
            }
            if(a.prev>=a.pos) return false;
            while(i>=0 && actions[size_t(i)].pos>a.prev) --i;
        }
        return true;
    }
    bool handle(uint32_t start,uint32_t descriptor,uintptr_t wrapper) {
        Reader info{*this,descriptor};
        const auto flags=info.byte();
        if(flags&4) info.var();
        const auto unw=flags&8?info.word():0;
        const auto tries=flags&16?info.word():0;
        auto ip=info.word();
        if(flags&3) { valid=false; return false; }
        if(!ip) return false;
        Reader states{*this,ip};
        uint32_t addr=start;
        int state=-1;
        for(auto n=states.var();valid && n>0;--n) {
            addr+=states.var();
            if(addr>pc) break;
            state=int(states.var())-1;
        }
        if(!valid || state<0) return false;
        int stop=0;
        Catch chosen;
        if(tries) {
            Reader blocks{*this,tries};
            for(auto n=blocks.var();n>0 && valid;--n) {
                int low=int(blocks.var()),high=int(blocks.var());
                blocks.var();
                Reader handlers{*this,blocks.word()};
                if(state>=low && state<=high && match(handlers,chosen,start)) {
                    stop=low;
                    break;
                }
            }
        }
        if(!valid || !cleanup(unw,state,stop)) { valid=false; return false; }
        if(!chosen.handler) return false;
        if(!executable(chosen.handler)) { valid=false; return false; }
        if(chosen.object) {
            auto addr=rsp+chosen.object;
            auto value=(chosen.flags&8)?wrapper:stack(wrapper);
            if(!valid || addr<rsp || addr>cpu.stackHigh()-8) { valid=false; return false; }
            std::memcpy(reinterpret_cast<void *>(addr),&value,8);
        }
        if(!cpu.call(base+chosen.handler,{0,rsp})) { valid=false;return false; }
        const auto result=cpu.rax;
        auto target=chosen.count && result<chosen.count ? base+chosen.cont[result] : result;
        if(target<base+0x1000 || target>=base+0x2bfc000) { valid=false;return false; }
        resume.rip=target;
        resume.registers[0]=result;
        return true;
    }
    bool pop(Function fn,bool primary=false) {
        if(!fn.info) return true;
        Reader code{*this,fn.info};
        auto flags=code.byte();
        code.byte();
        const auto count=code.byte();
        auto frame=code.byte();
        if((flags&7)!=1) return false;
        auto &regs=resume.registers;
        const auto end=code.at+count*2;
        while(valid && code.at<end) {
            auto offset=code.byte();
            if(!primary && (pc<fn.begin || offset>pc-fn.begin)) return false;
            const auto value=code.byte();
            unsigned slot=value>>4;
            switch(value&15) {
            case 0: regs[slot]=stack(rsp);rsp+=8;break;
            case 1: rsp+=slot?code.word():8u*code.get<uint16_t>();break;
            case 2: rsp+=8u*(slot+1);break;
            case 3: rsp=regs[frame&15]-(frame&0xf0);break;
            case 4: regs[slot]=stack(rsp+8u*code.get<uint16_t>()); break;
            case 5: regs[slot]=stack(rsp+code.word()); break;
            case 8: call.vectors[slot]=stack<__uint128_t>(rsp+16u*code.get<uint16_t>()); break;
            case 9: call.vectors[slot]=stack<__uint128_t>(rsp+code.word()); break;
            default:return false;
            }
        }
        return valid && code.at==end;
    }
public:
    ManagedUnwind(const Image &img,Machine &m,HostCall &h)
      :image(img),cpu(m),call(h),resume(*h.resume),rsp(resume.registers[4]),base(img.base()),pc(0){}
    bool run(uintptr_t wrapper) {
        std::memcpy(resume.registers,cpu.state()->gregs,sizeof(resume.registers));
        if(!stack(wrapper)) return false;
        for(size_t depth=1;valid && depth<=256;++depth) {
            auto address=stack(rsp);
            if(!valid || address<=base+0x1000 || address>=base+0x2bfc000) break;
            rsp+=8;
            pc=uint32_t(address-base)-1;
            auto fn=lookup();
            // MSVC may split a single frame into multiple ranges when
            // callee-saved registers are spilled only on the slow path.
            // UNW_FLAG_CHAININFO follows the padded unwind code array.
            for(unsigned chain=0;fn.info;++chain) {
                if(chain>=32) return false;
                Reader header{*this,fn.info};
                const auto version=header.byte();
                header.byte();
                auto count=header.byte();
                if(!valid || (version&7)!=1) return false;
                Reader data{*this,size_t(fn.info)+4u+2u*((count+1u)&~1u)};
                if(version&32) {
                    if((version&24) || !pop(fn,chain!=0)) return false;
                    fn=data.get<Function>();
                    if(!valid || !executable(fn.begin) || fn.begin>=fn.end || !fn.info) return false;
                    continue;
                }
                if(version&24) {
                    auto handler=data.word();
                    if(handler==0x3c58c0 && handle(fn.begin,data.word(),wrapper)) {
                        resume.discarded=depth;
                        return true;
                    }
                }
                if(!valid || !pop(fn,chain!=0)) return false;
                break;
            }
        }
        return false;
    }
};
} // namespace fusion64
