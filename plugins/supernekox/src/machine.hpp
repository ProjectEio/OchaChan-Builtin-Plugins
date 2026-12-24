#pragma once
#include "graphics.hpp"
#include "audio.hpp"
#include "profile.hpp"
#include "runtime/scene_state.hpp"

namespace supernekox {
// Input edges from native windows are stored separately from branch
// selections. Replaying a name change or a page turn must reach the same
// wait instruction, including when it occurs before the first dialogue.
struct Position:Bookmark {
    struct Action {
        u32 wait=0;
        uint16_t window=0,control=0;
        uint8_t button=0,routed=0;
        int16_t x=0,y=0;
        bool operator==(const Action &)const=default;
    };
    static constexpr size_t maxEvents=131072;
    vector<Action> events;
    static constexpr u32 current=UINT32_MAX;
    u32 origin=current,originSum=0;
    Position(u32 index=0){page=index;}
    bool same(const Position &other)const {
        return page==other.page && count==other.count && events==other.events &&
               origin==other.origin && originSum==other.originSum && count<=answers.size() &&
               equal(answers.begin(),answers.begin()+count,other.answers.begin());
    }
};
struct Player : Graphics {
    const Program *program = nullptr;
    Profile profile;
    AudioState sound;
    static constexpr int dialect=2001;
    array<array<int,2>,2> levels{{{1000,1000},{1000,1000}}};
    Position mark;
    u32 inputSequence=0;
    string text;
    vector<Choice> choices;
    bool ended = false;
    // Ocha owns the player's snapshots. No binary from an installed game
    // or foreign system save is loaded into the native storage service.
    int stagedSlot=-1;
    Bytes staged;
    bool storageCommand(Cursor &r) {
        int module,function;
        if(!args(r,module,function) || module!=moduleSlot || extension.empty() || function!=5)
            return false;
        array<int,5> values{};
        for(auto &v:values)
            if(r.byte()!=0 || !expr(r,v)) return false;
        if(r.byte()!=127)return false;
        auto [slot,offset,high,low,context]=values;
        if(!buffers.storage.contains(slot) || !buffers.storage.contains(context) ||
           u32(high)>65535 || u32(low)>65535 || offset<0)return false;
        const auto &live=buffers.storage.at(slot);
        size_t length=(u32(high)<<16)|u32(low);
        if(size_t(offset)>live.size() || !length || live.size()-offset!=length)return false;
        // The VM owns both buffers. Keep the prefix and payload together
        // so partial-slot snapshots retain their timestamp and page header.
        stagedSlot=slot;
        staged=live;
        return true;
    }
    u32 cycles = 0;
    size_t fault = 0;
    unsigned opcode = 0;
    struct Interaction {
        size_t before = 0, after = 0;
        int window=0,total=0;
        unsigned cancel=0xffff;
        array<int, 4> args{};
        string source;
        vector<Choice> items;
        vector<int> itemNumbers;
        bool hooks(Cursor &r) {
            before = r.word();
            after = r.word();
            return r.valid && r.module.address(before) && r.module.address(after);
        }
    };
    size_t onAdvance = 0,onSelect=0;
    vector<int> itemNumbers;
    int selection=0;
    int currentWindow=0;
    int promptParent=-1;
    unsigned savedCancel=0xffff;
    unsigned cancel=0xffff;
    array<int, 4> advanceArgs{};
    bool inHook = false;
    void begin(const Program &p) {
        if(program || !frames.empty())*this=Player{};
        program = &p;
        saves=p.slots;
        width = p.boot.width;
        height = p.boot.height;
        canvas.width=width;
        canvas.height=height;
        scene.clearColor = 0xff000000;
        frames.emplace_back(p.boot);
    }
    bool message(Cursor &r, Interaction &event) {
        int mode, x;
        if (!expr(r, mode) || u32(mode)>255 || (mode!=3 && !windows.contains(mode)) ||
            !expr(r, x) || x || !literal(r, event.source) ||
            !event.hooks(r))
            return false;
        event.window=mode;
        for (auto &arg : event.args)
            if (!expr(r, arg))
                return false;
        return true;
    }
    bool menu(Cursor &r, Interaction &event) {
        int mode, key, id, flags;
        if(!expr(r,mode) || u32(mode)>255 || (mode!=4 && !windows.contains(mode)))return false;
        event.window=mode;
        event.cancel=r.word();
        if ((event.cancel!=0xffff && !r.module.address(event.cancel)) || !expr(r,key) ||
            (key!=0 && key!=128))return false;
        event.before=r.word();
        event.after=r.word();
        if(!r.valid || !r.module.address(event.before) ||
            (event.after==0xffff ? key!=128 : !r.module.address(event.after)) ||
            !expr(r,id) || id< (key==128?-1:0) || !expr(r,flags) || flags)return false;
        if(event.after==0xffff)event.after=0;
        event.args = {id, flags, 0, 0};
        // Each item carries its own pool reference, destination and guard.
        // Disabled items still occupy bytes and must have valid jump targets.
        for (int count = 0; count <= 32; ++count) {
            auto token = r.byte();
            if (token == 0x80)
                return r.valid && !event.items.empty();
            event.total=count+1;
            if (token || count == 32 || (id>=0 && count>=12))
                return false;
            string source;
            int enabled;
            if (!literal(r, source))
                return false;
            auto dest = r.word();
            if (!r.module.address(dest) || !expr(r, enabled))
                return false;
            if (!enabled)
                continue;
            event.itemNumbers.push_back(count+1);
            event.items.push_back({std::move(source), int(dest)});
        }
        return false;
    }
    bool prompt(int id,const string &question,size_t yes,size_t no) {
        if(promptParent!=-1 || !windows.contains(id) || !choices.empty())return false;
        auto &w=windows.at(id);
        auto group=regions.find(w.attr(12,-1));
        int start=w.attr(13,-1);
        int count=yes==no?1:2;
        if(group==regions.end() || start<0 || start>4094 || w.attr(11)<count)return false;
        if(!w.attributes.contains(1))w.attributes[1]=(width-w.attr(3))/2;
        if(!w.attributes.contains(2))w.attributes[2]=(height-w.attr(4))/2;
        string phrase;
        if(!format(question,phrase,false))return false;
        layers.erase(id);
        if(!print(phrase,id,w.attr(14),w.attr(15),w.attr(18),w.attr(21),w.attr(19),
                  w.attr(25),w.attr(26),w.attr(27,255),palette,frames.back().params))return false;
        for(int i=0;i<count;i++) {
            auto it=group->second.find(start+i);
            if(it==group->second.end())return false;
            auto &button=it->second;
            choices.push_back({i?"取消":"确定",int(i?no:yes),
                originX()+(float(w.attr(1))+button.x)*scale(),
                originY()+(float(w.attr(2))+button.y)*scale(),
                button.w*scale(),button.h*scale()});
        }
        promptParent=currentWindow;
        savedCancel=cancel;
        currentWindow=id;
        cancel=unsigned(no);
        raise(id);
        return true;
    }
    bool render(const Interaction &event) {
        if (event.items.empty())
            return format(event.source, text, true) &&
                   text.find_first_not_of(" \t\n") != string::npos;
        for (auto &item : event.items) {
            string label;
            if (!format(item.label, label, true) || label.empty() || label.size() > 512)
                return false;
            choices.push_back({std::move(label), item.result});
        }
        return true;
    }
    // A hook is a real call frame. Its script is allowed to animate, wait for
    // a timer and read controls before it returns to the calling module.
    struct Hook {
        size_t depth=0,level=0,pc=0;
        array<int,32> params{};
        Interaction event;
        bool before=false;
    } hook;
    string heading;
    bool dialog=false,displayed=false,repeated=false;
    bool callback(size_t target,const array<int,4> &args) {
        if(inHook || frames.empty()) return false;
        auto &caller=frames.back();
        if(caller.returns.size()>=64 || !caller.module->address(target))return false;
        hook.depth=frames.size();hook.level=caller.returns.size();hook.pc=caller.pc;
        hook.params=caller.params;
        copy(args.begin(),args.end(),caller.params.begin()+1);
        caller.returns.push_back(caller.pc);
        caller.pc=target;
        inHook=true;
        return true;
    }
    int menuTable=-1;
    bool dispatchWindow(int slot,const array<int,32> &params){
        if(!program || frames.empty() || frames.size()>=32 ||
           !bindings.contains(slot))return false;
        auto *handler=program->script(bindings.at(slot));
        if(!handler)return false;
        auto depth=frames.size();
        auto caller=frames.back().params;
        auto pc=fault;
        auto op=opcode;
        auto count=choices.size();
        Frame event(*handler);
        event.params=params;
        frames.push_back(std::move(event));
        bool resume=inputWait;
        inputWait=false;
        for(unsigned i=0;i<16384 && frames.size()>depth;++i){
            ++cycles;
            auto &sub=frames.back();
            if(sub.pc>=sub.module->bytes.size())return false;
            switch(sub.module->bytes[sub.pc]){
            case 0x09:case 0x0a:case 0x0b:case 0x51:case 0x9a:return false;
            }
            if(!execute() || ended || waiting() || choices.size()!=count)return false;
        }
        if(frames.size()!=depth || frames.back().params[1]!=0)return false;
        frames.back().params=caller;
        inputWait=resume;
        fault=pc;
        opcode=op;
        scene.canvas=canvas.view(0);
        return true;
    }
    const Region *optionRegion(size_t i)const {
        if(!windows.contains(currentWindow) || i>=choices.size())return nullptr;
        const auto &w=windows.at(currentWindow);
        auto group=regions.find(w.attr(12,-1));
        int start=w.attr(13,-1);
        if(group==regions.end() || start<0 || start>=4096 || i>=size_t(max(0,w.attr(11))))return nullptr;
        auto it=group->second.find(start+int(i));
        if(it==group->second.end() || it->second.disabled)return nullptr;
        auto &r=it->second;
        if(promptParent<0 && r.kind!=4)return nullptr;
        return &r;
    }
    bool prepareMenu(const Interaction &event) {
        auto &w=windows.at(event.window);
        int width=w.textBox[1]>0?w.textBox[1]:w.attr(3);
        int stride=w.textBox[0]>0?w.textBox[0]:w.attr(18);
        int pad=w.attr(15);
        int top=w.textBox[2];
        if(width<=0 || width>8192 || stride<=0 || stride>8192 ||
           pad<0 || pad>8192 || top<0 || top>8192)return false;
        int height=(w.attr(5)==256?pad*2:top)+int(event.items.size())*stride;
        if(!validSize(width,height) || !canvas.create(event.window,width,height))return false;
        layers.erase(event.window);
        // Window services use the original, unfiltered item numbering.
        // The handler may compose its own two-state bitmaps and hit boxes.
        menuTable=event.args[0];
        if(menuTable>=0){
            array<int,32> params{};
            params[2]=event.window;
            params[3]=w.attr(1);
            params[4]=w.attr(2);
            params[5]=width;
            params[6]=height;
            params[7]=event.total;
            params[14]=int(event.items.size());
            for(int number:event.itemNumbers){
                if(number<1 || number>12)return false;
                params[19+number]=1;
            }
            if(!dispatchWindow(menuTable,params))return false;
        }
        return true;
    }
    bool showEvent(Interaction event) {
        currentWindow=event.window;
        cancel=event.cancel;
        auto found=windows.find(currentWindow);
        if(found!=windows.end())raise(currentWindow);
        if(found!=windows.end() && event.items.empty()) {
            auto &attrs=found->second.attributes;
            string caption;
            heading.clear();
            if(!format(event.source,heading,true) || !format(event.source,caption,false))return false;
            layers.erase(currentWindow);
            if(!caption.empty() && !print(caption,currentWindow,attrs[14],attrs[15],attrs[18],
                    attrs[21],attrs[19],attrs[25],attrs[26],attrs[27],palette,
                    frames.back().params))return false;
            dialog=true;
            displayed=false;
            return callback(event.after,event.args);
        }
        if(!event.items.empty() && found!=windows.end()) {
            itemNumbers=event.itemNumbers;
            onSelect=event.before;
            if(!prepareMenu(event))return false;
        }
        onAdvance=event.after;
        advanceArgs=event.args;
        if(!render(event))return false;
        if(found!=windows.end() && !choices.empty()){
            const auto &w=found->second;
            int width=w.textBox[1]>0?w.textBox[1]:w.attr(3);
            int stride=w.textBox[0]>0?w.textBox[0]:w.attr(18);
            if(width<=0 || width>8192 || stride<=0 || stride>8192)return false;
            int pad=w.attr(15);
            if(pad<0 || pad>8192)return false;
            for(size_t i=0;i<choices.size();++i) {
                auto &item=choices[i];
                if(auto r=optionRegion(i)){
                    item.x=originX()+(float(w.attr(1))+r->x)*scale();
                    item.y=originY()+(float(w.attr(2))+r->y)*scale();
                    item.w=r->w*scale();item.h=r->h*scale();
                    continue;
                }
                item.x=originX()+float(w.attr(1))*scale();
                item.y=originY()+(float(w.attr(2))+float(pad)+float(stride*i))*scale();
                item.w=width*scale();
                item.h=stride*scale();
            }
        }
        return true;
    }
    bool page() {
        if(!dialog || frames.size()>hook.depth+1 ||
           !windows.contains(currentWindow) || !windows.at(currentWindow).visible)return true;
        auto it=layers.find(currentWindow);
        if(it==layers.end())return true;
        int y=0;
        for(auto &g:it->second) {
            if(!text.empty() && g.y>y+g.size/2)text+='\n';
            text+=g.glyph;
            y=g.y;
        }
        if(!text.empty()) {
            repeated=displayed;
            displayed=true;
        }
        return text.size()<=8192;
    }
    bool run() {
        if(frames.empty() || !execute())return false;
        if(!inHook)return true;
        if(ended || frames.size()<hook.depth)return false;
        if(inputWait && !pollWait && !keyboardWait && !page())return false;
        if(frames.size()>hook.depth || frames.back().returns.size()>hook.level)return true;
        auto &frame=frames.back();
        if(frame.returns.size()!=hook.level || frame.pc!=hook.pc)return false;
        frame.params=hook.params;
        inHook=false;
        bool before=hook.before;
        hook.before=false;
        if(before)return showEvent(std::move(hook.event));
        if(selection) {
            selection=0;
            auto sub=onAdvance;
            onAdvance=0;
            return !sub || callback(sub,{currentWindow,0,0,0});
        }
        // A message hook in auto mode can finish without ever requesting
        // a click. Publish its last frame, then resume on the next tick.
        if(dialog && !displayed) {
            if(!page())return false;
            if(!text.empty())delay=1;
        }
        dialog=false;
        return true;
    }
    bool execute() {
        auto &frame = frames.back();
        const auto &unit = *frame.module;
        fault = frame.pc;
        Cursor r{unit, fault};
        opcode = r.byte();
        if (!r.valid)
            return false;
        size_t target = 0;
        int a = 0, b = 0, c = 0, d = 0;
        string name;
        auto commit = [&]() {
            if (!r.valid || !unit.boundary(fault, r.pos))
                return false;
            frame.pc = r.pos;
            return true;
        };
        auto destination = [&](size_t offset) {
            return unit.address(offset) && (offset <= fault || offset >= r.pos);
        };
        switch (opcode) {
        case 0x00:
            if (!expr(r, a, true))
                return false;
            break;
        case 0x01:
        case 0x02:
        case 0x04: {
            if (opcode == 0x02 && !expr(r, a))
                return false;
            auto dest = r.word();
            if (!destination(dest))
                return false;
            if (opcode == 0x04) {
                if (frame.returns.size() >= 64)
                    return false;
                frame.returns.push_back(r.pos);
            }
            if (opcode != 0x02 || a)
                target = dest;
            break;
        }
        case 0x03:
        case 0x05: {
            a=1;
            if(opcode==3 && !expr(r,a)) return false;
            unsigned pc=opcode==3?r.word():0;
            array<int,4> args{};
            if(!arrayArgs(r,args))return false;
            if(opcode==5)pc=r.word();
            if(!destination(pc)) return false;
            if (a) {
                if(frame.returns.size()>=64)return false;
                frame.returns.push_back(r.pos);
                frame.parameterStack[frame.returns.size()]=frame.params;
                copy(args.begin(),args.end(),frame.params.begin()+1);
                target=pc;
            }
            break;
        }
        case 0x06: {
            if (!expr(r, a) || !bindings.contains(a) || frames.size() >= 32)
                return false;
            const auto *module = program->script(bindings.at(a));
            if (!module)
                return false;
            Frame callee(*module);
            copy(frame.params.begin()+5,frame.params.end(),callee.params.begin()+5);
            for (size_t i = 1; i <= 4; ++i)
                if (!expr(r, callee.params[i]))
                    return false;
            if (!commit())
                return false;
            frames.push_back(std::move(callee));
            return true;
        }
        case 0x07:
            if (!expr(r, a) || frame.returns.empty())
                return false;
            if(auto it=frame.parameterStack.find(frame.returns.size());it!=frame.parameterStack.end()){
                frame.params=it->second;
                frame.parameterStack.erase(it);
            }
            target = frame.returns.back();
            frame.returns.pop_back();
            frame.params[1] = a;
            break;
        case 0x08: {
            Program::Key key;
            if(!literal(r,name) || !args(r,a,b) || !resource(name,a,b,key) ||
               frames.size()>=32)return false;
            auto *module=program->script(key);
            if(!module || !commit())return false;
            Frame sub(*module);
            sub.params=frame.params;
            frames.push_back(std::move(sub));
            return true;
        }
        case 0x09: {
            Program::Key key;
            if (!literal(r, name) || !expr(r, a) || !expr(r, b) || !resource(name,a,b,key) ||
                !frame.returns.empty())
                return false;
            auto *module = program->script(key);
            if (!module || !commit())
                return false;
            // 09 transfers the entire interpreter, including from a load
            // dialog opened inside another module's message handler.
            frames.clear();
            frames.emplace_back(*module);
            inHook=dialog=displayed=false;
            hook={};
            selection=0;
            onAdvance=onSelect=0;
            currentWindow=0;
            itemNumbers.clear();
            cancel=0xffff;
            lastPoll=keyModule=nullptr;
            waitingLoop=false;
            return true;
        }
        case 0x0a: {
            if(!literal(r,name))return false;
            auto yes=r.word(),no=r.word();
            if(!expr(r,a) || !destination(yes) || !destination(no) || !commit())return false;
            return prompt(a,name,yes,no);
        }
        case 0x0b:
        case 0x9a: {
            Interaction event;
            if (inHook || !(opcode == 0x0b ? menu(r, event) : message(r, event)) ||
                !destination(event.before) || (event.after && !destination(event.after)) ||
                (!event.after && !windows.contains(event.window)) || !commit())
                return false;
            for (auto &item : event.items)
                if (!destination(size_t(item.result)))
                    return false;
            if(event.cancel!=0xffff && !destination(event.cancel))return false;
            if(!event.items.empty() && windows.contains(event.window))
                return showEvent(std::move(event));
            if(!callback(event.before,event.args))return false;
            hook.before=true;
            hook.event=std::move(event);
            return true;
        }
        case 0x0c:
            if (!expr(r, a) || !frame.returns.empty() || !commit())
                return false;
            frames.pop_back();
            if (frames.empty())
                ended = true;
            else
                frames.back().params[1] = a;
            return true;
        case 0x0d: {
            if (!expr(r, a) || !expr(r, b) || a < 0 || b < 0 || a < b)
                return false;
            int idx = 0;
            while (r.valid) {
                auto dest = r.word();
                if (dest == 0xffff)
                    break;
                if (!unit.address(dest))
                    return false;
                if (idx++ == a - b)
                    target = dest;
            }
            if (!r.valid || !target || !destination(target))
                return false;
            break;
        }
        case 0x10:
            if(!literal(r,name) || !expr(r,a) || u32(a)>=paths.size() ||
               !ocha_valid_path(name.c_str()))return false;
            name=paths[a]+lower(name);
            if(auto it=saves.files.find(name);it!=saves.files.end()){
                auto &date=it->second.written;
                copy(date.begin(),date.end(),frame.params.begin()+1);
            } else frame.params[1]=program->archives.contains(name)?
                int(program->archives.at(name).entries.size()):-1;
            break;
        case 0x11:
            if(!literal(r,name) || !args(r,a,b,c,d) || u32(c)>=paths.size() || d ||
               !ocha_valid_path(name.c_str()) || !buffers.storage.contains(a) || b<=0 ||
               size_t(b)>buffers.storage.at(a).size())return false;
            name=paths[c]+lower(name);
            if(a==stagedSlot && staged==buffers.storage.at(a)) {
                if(!saves.store(name,staged,b))return false;
                stagedSlot=-1;
                staged.clear();
            } else if(!saves.store(name,buffers.storage.at(a),b))return false;
            break;
        case 0x13:
            if (!expr(r,a) || !literal(r,name) || !setPath(a,std::move(name))) return false;
            break;
        case 0x14:
            if (!putString(0,"")) return false;
            break;
        case 0x20:
            if (!literal(r,name) || !profile.open(*program,name))
                return false;
            break;
        case 0x21:
        case 0x22: {
            string key,value;
            if (!literal(r,name) || !literal(r,key)) return false;
            if (opcode==0x21) {
                if (!profile.get(name,key,value) || !putString(0,std::move(value))) return false;
            } else if (!literal(r,value) || !profile.set(name,key,std::move(value)))
                return false;
            break;
        }
        case 0x23: // display information and SNX interpreter revision
            frame.params[5]=32;
            frame.params[6]=dialect;
            frame.params[7]=frame.params[9]=width;
            frame.params[8]=frame.params[10]=height;
            break;
        case 0x27:
        case 0x28:
            if (!expr(r, a) || (a != 0 && a != 1)) return false;
            break;
        case 0x25:
            if(!literal(r,name) || !expr(r,a) || !r.module.address(r.pos) || !commit())
                return false;
            return prompt(a,name,r.pos,r.pos);
        case 0x26:
            if (inHook || !literal(r, name) || !format(name, text, true) || text.empty())
                return false;
            break;
        case 0x30:
            if (!expr(r, a) || !expr(r, b) || !expr(r, c) || !expr(r, d) || u32(a) > 255 ||
                u32(b) > 255 || u32(c) > 255 || u32(d) > 255)
                return false;
            palette[a] = 0xff000000u | (u32(b) << 16) | (u32(c) << 8) | u32(d);
            break;
        case 0x60:
            if (!expr(r, a) || !literal(r, name) || !putString(a, std::move(name)))
                return false;
            break;
        case 0x61:
            if (!expr(r,a) || !literal(r,name) || !strings.contains(a) ||
                !putString(a,strings.at(a)+name)) return false;
            break;
        case 0x62: {
            string rhs;
            if(!literal(r,name) || !literal(r,rhs))return false;
            frame.params[1]=(name>rhs)-(name<rhs);
            break;
        }
        case 0x66: {
            string search;
            if(!literal(r,name) || !literal(r,search))return false;
            auto pos=name.find(search);
            frame.params[1]=pos==string::npos?-1:Profile::length(string_view(name).substr(0,pos));
            break;
        }
        case 0x75:
            if(!expr(r,a) || u32(a)>65535)return false;
            frame.params[1]=buffers.storage.contains(a)?3:canvas.view(a)?4:
                sound.bank.contains(a)?6:bindings.contains(a)?1:0;
            frame.params[2]=frame.params[3]=frame.params[4]=0;
            if(auto image=canvas.view(a)){
                frame.params[2]=int(image->rgba.size()*sizeof(u32));
                frame.params[3]=int(image->w);
                frame.params[4]=int(image->h);
            } else if(buffers.storage.contains(a))frame.params[2]=int(buffers.storage.at(a).size());
            else if(sound.bank.contains(a))frame.params[2]=int(sound.bank.at(a)->bytes.size());
            break;
        case 0x77:
            if(!expr(r,a) || a<4 || a>10)return false;
            frame.params[1]=buffers.views[a].slot;
            frame.params[2]=int(buffers.views[a].offset);
            break;
        case 0x76:
            if(!expr(r,a) || !putString(a,{}))return false;
            break;
        case 0x67: {
            string part;
            if(!literal(r,name) || !args(r,a,b) || !Profile::slice(name,a,b,part) ||
               !putString(0,std::move(part))) return false;
            break;
        }
        case 0x63:
            if (!expr(r,a) || a<0 || a>=65536) return false;
            frame.params[1]=strings.contains(a)?Profile::length(strings.at(a)):0;
            break;
        case 0x65:
            if (!literal(r,name) || !Profile::number(name,frame.params[1])) return false;
            break;
        case 0x64: {
            string value;
            if (!literal(r, name) || !expr(r, a) || !format(name, value, false) ||
                !putString(a, std::move(value)))
                return false;
            break;
        }
        case 0x69: {
            Bytes data;
            if(!literal(r,name) || !args(r,a,b) || !buffers.storage.contains(a) ||
                b<0 || !Profile::encode(name,data) ||
                size_t(b)+data.size()>=buffers.storage.at(a).size())return false;
            data.push_back(0);
            copy(data.begin(),data.end(),buffers.storage.at(a).begin()+b);
            break;
        }
        case 0x70: {
            if (!literal(r, name) || !expr(r, a) || !expr(r, b) || !expr(r, c) || !expr(r, d) ||
                a < 0 || b < 0 || b > 65535 ||
                name.find_first_of("/\\:") != string::npos)
                return false;
            Program::Key key;
            if (!c && !a && u32(d)<paths.size() && ocha_valid_path(name.c_str())) {
                auto file=saves.files.find(paths[d]+lower(name));
                if(file==saves.files.end() || !buffers.make(b,int(file->second.bytes->size()))) return false;
                buffers.storage.at(b)=*file->second.bytes;
                break;
            }
            if (!resource(name,a,d,key)) return false;
            auto pack = program->archives.find(key.first);
            if (pack == program->archives.end() || size_t(key.second)>=pack->second.entries.size()) {
                program->error="SNX "+to_string(fault)+" missing "+key.first+" #"+to_string(a);
                return false;
            }
            if (c == 1 && (d == 0 || d == 1)) {
                if (!program->script(key))
                    return false;
            } else if (!c && d==4) {
                if(!sound.load(*program,key,b,true))return false;
                break;
            } else if ((c==0 || c==1) && d == 6) {
                if (!program->table(key)) return false;
            } else if(!c && (d==2 || d==-1)) {
                auto image=program->picture(key);
                // The Gpc7 catalogue keeps deleted members as a two-space
                // record. Binding reserves their number. It cannot draw them.
                if(image) {
                    if(!canvas.attach(b,std::move(image))) return false;
                } else {
                    Bytes marker;
                    if(!readMember(pack->second,key.second,marker,2) || marker!=Bytes{32,32})
                        return false;
                    canvas.release(b);
                }
            } else if(!c && d==0) {
                Bytes data;
                if(!readMember(pack->second,key.second,data,1<<20) || data.size()<16 ||
                    memcmp(data.data(),"aptr",4))return false;
                cursors[b]=std::move(data);
            } else return false;
            bindings.insert_or_assign(b, std::move(key));
            break;
        }
        case 0x7a: {
            int length;
            if(!args(r,a,b,c,d,length) || !buffers.transfer(a,b,c,d,length))return false;
            break;
        }
        case 0x7b: {
            Program::Key key;
            if(!literal(r,name) || !args(r,a,b,c) || !resource(name,a,c,key) ||
               !sound.load(*program,key,b)) return false;
            break;
        }
        case 0x71:
            // Releasing a slot is idempotent. Consecutive unvoiced lines
            // release the same voice slot even if nothing was bound.
            if (!expr(r,a) || u32(a)>65535)return false;
            sound.bank.erase(a);
            bindings.erase(a);
            buffers.release(a);
            layers.erase(a);
            canvas.release(a);
            cursors.erase(a);
            regions.erase(a);
            capacities.erase(a);
            break;
        case 0x73:
            if(!args(r,a,b) || !buffers.make(a,b)) return false;
            break;
        case 0x74: {
            if(!args(r,a,b,c) || c<0) return false;
            if(b==-1 && a>=4 && a<=10 && c==0){
                buffers.views[a]={};
                break;
            }
            if(buffers.storage.contains(b)) {
                if(!buffers.bind(a,b,c))return false;
                if(a==4){
                    auto &data=buffers.storage.at(b);
                    auto first=data.begin();
                    while(c-->0) {
                        first=find(first,data.end(),u8(0));
                        if(first==data.end())return false;
                        ++first;
                    }
                    auto last=find(first,data.end(),u8(0));
                    if(last==data.end() || !putString(0,utf8(string(first,last))))return false;
                }
                break;
            }
            if(a!=4 || !bindings.contains(b)) return false;
            auto rows = program->table(bindings.at(b));
            if (!rows || size_t(c) >= rows->size() || !putString(0, (*rows)[c]))
                return false;
            break;
        }
        case 0xc6:
            if(!storageCommand(r))return false;
            break;
        case 0xb4:
            if (!expr(r,a) || u32(a)>=levels.size()) return false;
            frame.params[1]=levels[a][0];
            frame.params[2]=levels[a][1];
            break;
        case 0xb5:
            if(!args(r,a,b,c) || u32(a)>=levels.size() || u32(b)>1000 || u32(c)>1000) return false;
            levels[a]={b,c};
            break;
        case 0xe1:
            for(auto &channel:sound.buses)channel.stop();
            break;
        case 0xe2: {
            int level,pan;
            if(!args(r,a,b,c,d,level,pan) || !sound.play(a,b,c,d,level,pan,clock)) return false;
            break;
        }
        case 0xe3:
            if(!args(r,a,b,c,d) || !sound.valid(a) ||
               !sound.play(a,sound.buses[a-1].last,b,0,c,d,clock))return false;
            break;
        case 0xe4:
        case 0xe5:
        case 0xe7:
        case 0xe8: {
            if(!expr(r,a) || !sound.valid(a))return false;
            auto &bus=sound.buses[a-1];
            if(opcode==0xe4)bus.stop();
            else if(opcode==0xe8)bus.volume(bus.level(clock),clock);
            else {
                if(!expr(r,b) || (opcode==0xe7 && !expr(r,c)) || u32(c)>600000)return false;
                bus.volume(b,clock,c);
            }
            break;
        }
        case 0xe9:
            sound.query(clock,frame.params);
            break;
        case 0xe0:
            if (!expr(r, a) || !expr(r, b) || (b != 8 && b != 16)) return false;
            if (a != 11 && a != 22 && a != 44 && a != 48) return false;
            break;
        default:
            if (!draw(*program,r,opcode)) return false;
            break;
        }
        if (!commit())
            return false;
        if (target) {
            // Display-time polling loops use 52 as their only clock read.
            // Yield before the next sample so the host can present this pass.
            if(target<=fault && unit.bytes[target]==0x52 && !waiting())delay=16;
            if(opcode==1 && keyModule==&unit && target<=keyPC && lastPoll==&unit &&
               lastPollPC>keyPC && lastPollPC<fault)waitingLoop=true;
            frame.pc = target;
        }
        return true;
    }
    bool choose(int answer) {
        bool back=answer==255 && cancel!=0xffff && !choices.empty();
        if((!back && size_t(answer)>=choices.size()) || mark.count>=mark.answers.size())return false;
        mark.answers[mark.count++]=u8(answer);
        frames.back().pc=back?cancel:size_t(choices[answer].result);
        choices.clear();
        menuTable=-1;
        if(windows.contains(currentWindow))windows[currentWindow].visible=false;
        if(promptParent!=-1) {
            currentWindow=promptParent;
            promptParent=-1;
            cancel=savedCancel;
            return true;
        }
        if(onSelect) {
            auto target=onSelect;
            onSelect=0;
            if(!back) {
                if(size_t(answer)>=itemNumbers.size())return false;
                selection=itemNumbers[answer];
                if(!callback(target,advanceArgs))return false;
                frames.back().params[6]=selection;
                return true;
            }
        }
        if(onAdvance) {
            auto sub=onAdvance;
            onAdvance=0;
            return callback(sub,advanceArgs);
        }
        return true;
    }
    bool transient()const {return text.empty() && choices.empty();}
    bool visibleWindow()const {
        return currentWindow && windows.contains(currentWindow);
    }
    bool advance(unsigned ms) {
        if(delay<0 || ms>u32(delay))return false;
        clock+=ms;
        delay-=int(ms);
        return true;
    }
    // 51 optionally supplies a bound SNX module as its event handler.
    // It receives the hit before the move. The handler can show, hide or
    // reorder windows, so the release must hit-test the resulting stack.
    u32 pointerSequence=0;
    bool pointer(int x,int y) {
        if(x< -1 || y< -1 || x>width || y>height)return false;
        bool changed=x!=mouseX || y!=mouseY || pointerSequence!=inputSequence;
        mouseX=x;mouseY=y;
        if(!changed || pollWait || keyboardWait)return true;
        bool menu=!choices.empty() && promptParent<0;
        if(menu?menuTable<0:(!inputWait || inputTable<0))return true;
        auto previous=hit(x,y);
        array<int,32> params{};
        params[1]=1;
        if(menu) {
            params[2]=currentWindow;
            params[7]=int(choices.size());
            params[8]=x;
            params[9]=y;
            params[10]=previous.window;
            params[11]=previous.control;
        } else {
            params[2]=previous.window;
            params[3]=previous.control;
            params[4]=x;
            params[5]=y;
        }
        if(!dispatchWindow(menu?menuTable:inputTable,params))return false;
        pointerSequence=inputSequence;
        return true;
    }
    bool signal(int window,int control,int button=0) {
        if(!inputWait || pollWait || mark.events.size()>=Position::maxEvents ||
            u32(window)>255 || u32(control)>65535 || u32(button)>255 ||
            (window && (!windows.contains(window) || !windows.at(window).visible)) ||
            (!mark.events.empty() && mark.events.back().wait>=inputSequence))return false;
        bool routed=inputTable>=0 && pointerSequence==inputSequence;
        mark.events.push_back({inputSequence,uint16_t(window),uint16_t(control),u8(button),
            u8(routed),int16_t(routed?mouseX:0),int16_t(routed?mouseY:0)});
        return true;
    }
    void click() {
        if(!inputWait)return;
        inputWait=false;
        auto &params=frames.back().params;
        if(keyboardWait) {
            keyboardWait=false;
            params[1]=13;
            if(!mark.events.empty() && mark.events.back().wait==inputSequence) {
                auto &ev=mark.events.back();
                params[1]=ev.control?ev.control:ev.button==255?27:13;
            }
        } else if(pollWait) {
            params[4]=1;
            pollWait=false;
        } else if(!mark.events.empty() && mark.events.back().wait==inputSequence) {
            auto &ev=mark.events.back();
            params[1]=ev.window;params[2]=ev.control;params[3]=ev.button;
        } else {
            params[1]=params[2]=params[3]=0;
        }
    }
    bool step(int answer = -1) {
        if(!program || ended || mark.page>=131072 || frames.empty())return false;
        if(!choices.empty()) {
            if(!choose(answer))return false;
        } else {
            if(answer!=-1)return false;
            if(onAdvance) {
                auto sub=onAdvance;
                onAdvance=0;
                if(!callback(sub,advanceArgs))return false;
            }
        }
        if(delay && !advance(unsigned(delay)))return false;
        click();
        text.clear();
        repeated=false;
        scene.fadeMs=0;
        for(unsigned budget=0;budget<262144;budget++) {
            ++cycles;
            if(!run() || ended)return false;
            if(waiting() || !transient()) {
                if(inputWait && !pollWait)++inputSequence;
                if(!transient())++mark.page;
                scene.canvas=canvas.view(0);
                return true;
            }
        }
        return false;
    }
    bool restore(const Program &p,const string &,const Position &save) {
        if(!save.valid(131072) || save.events.size()>Position::maxEvents)return false;
        if(p.checkpoint && p.checkpoint->program==&p && p.checkpoint->mark.same(save)){
            *this=*p.checkpoint;
            saves=p.slots;
            return true;
        }
        begin(p);
        mark.origin=save.origin;
        mark.originSum=save.originSum;
        if(save.origin!=Position::current){
            if(!save.origin)saves={};
            else if(!p.output ||
                    !saves.load(ocha_save_dir(p.output),p.fingerprint,save.origin,save.originSum))
                return false;
        }
        for(unsigned yields=0;mark.page<save.page;++yields) {
            if(yields>=2000000 || cycles>64000000)return false;
            int pick=-1;
            if(!choices.empty()){
                if(mark.count>=save.count)return false;
                pick=save.answers[mark.count];
            }
            if(inputWait && !pollWait && mark.events.size()<save.events.size()){
                const auto &ev=save.events[mark.events.size()];
                if(ev.wait<inputSequence || ev.routed>1)return false;
                if(ev.wait==inputSequence){
                    if(ev.routed && (inputTable<0 || !pointer(ev.x,ev.y)))return false;
                    if(!signal(ev.window,ev.control,ev.button))return false;
                }
            }
            if(!step(pick))return false;
        }
        if(mark.count!=save.count || mark.events!=save.events)return false;
        // A bookmark restores execution, never a previous slot directory.
        saves=p.slots;
        return true;
    }
    static bool validate(Program &p) {
        p.error.clear();
        Player start;
        start.begin(p);
        vector<pair<Player, int>> pending;
        pending.emplace_back(std::move(start), -1);
        u32 cost = 0, branches = 0;
        while (!pending.empty()) {
            auto [state, answer] = std::move(pending.back());
            pending.pop_back();
            auto before = state.cycles;
            for (;;) {
                bool ok = state.step(answer);
                answer = -1;
                if (cost + state.cycles - before > 1048576)
                    return false;
                if (!ok) {
                    if (!state.ended || !state.mark.page) {
                        char msg[128];
                        snprintf(msg, sizeof msg,
                                 "SNX 偏移 0x%zX 的指令 0x%02X、参数或资源暂不支持", state.fault,
                                 state.opcode);
                        if (p.error.empty()) p.error = msg;
                        return false;
                    }
                    break;
                }
                // A windowed program owns a long-running event loop. Validate
                // through its first populated interactive window. Every later
                // dispatch performs the same operand and resource checks.
                if(state.visibleWindow() && !state.transient() && state.scene.canvas) {
                    p.interactive=true;
                    p.finishFingerprint();
                    return true;
                }
                if (!state.choices.empty()) {
                    if (++branches > 1024 || pending.size() + state.choices.size() > 64)
                        return false;
                    for (int i = 0; i < int(state.choices.size()); ++i)
                        pending.emplace_back(state, i);
                    break;
                }
            }
            cost += state.cycles - before;
        }
        p.finishFingerprint();
        return true;
    }
};
} // namespace supernekox
