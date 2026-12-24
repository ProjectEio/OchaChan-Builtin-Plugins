#pragma once
#include "images.hpp"
#include "runtime/reader.hpp"
#include <bit>
#include <random>

namespace ocha::mages {
// Record indices into the original script. Replaying these events restores
// the phone, branches, visual state and log from the same data set.
struct StoryMark {
    u32 page = 0, count = 0;
    array<u8, 2048> answers{};
    u32 chapterId = 0, line = 0;
    // The high bit is outside the 8192-line SC3 limit. Old saves have no
    // version bit and must replay their original sequence of phone prompts.
    static constexpr u32 currentMail = 1u << 31;
    // Keep pre-existing v3 bookmarks byte-compatible. Only automatic
    // chapter saves replay their card. Saving on the first spoken line
    // resumes that line, without replaying the entrance.
    static constexpr u32 chapterOpening = 1u << 30, alternateTitle = 1u << 29;
    // SC3 has at most 8192 messages per script. Reserve bits 14..28
    // for the random mail schedule without changing the v3 save size.
    // A zero seed preserves the last-possible-line rule in existing saves.
    static constexpr u32 lineMask = (1u<<14)-1;
    static constexpr u32 seedMask = (alternateTitle-1)&~lineMask;
    static StoryMark start(u32 seed) {
        StoryMark m{1};
        m.line=(seed<<14)&seedMask;
        return m;
    }
};
struct HistoryLine {
    u32 script, line, voice, page, count;
};
struct Player {
    static constexpr int width = 1280, height = 720;
    static constexpr u32 empty = UINT32_MAX;
    struct Actor {
        u32 id = empty, face = 1;
        int x = 640, y = 360;
        float scaleX = 1, scaleY = 1;
        bool visible = false;
        u32 opacity = 256;
        int order = -1;
    };
    struct Plane {
        u32 id = empty;
        bool visible = false;
        int x = 640, y = 360, offsetX = 0, offsetY = 0;
        unsigned scale = 1000, sourceW = width, sourceH = height;
        u32 mode = 0, priority = 0, opacity = 256, effect = 0, mask = empty, softness = 32;
        void set(u32 field, u32 value) {
            // SC3 short immediates also carry negative offsets (13-bit).
            auto coord = [](u32 n) {
                if (n >= 6144 && n < 8192) return int(n) - 8192;
                return clamp(int(n), -4096, 4096);
            };
            switch (field) {
            case 0: x = coord(value); break;
            case 1: y = coord(value); break;
            case 2: offsetX = coord(value); break;
            case 3: offsetY = coord(value); break;
            case 4: scale = value && value <= 8000 ? value : 1000; break;
            case 5: sourceW = value && value <= 4096 ? value : width; break;
            case 6: sourceH = value && value <= 4096 ? value : height; break;
            case 8: priority = min(value, 100u); break;
            case 9: mode = value; break;
            case 10: opacity = min(value, 512u); break;
            case 11: effect = value; break;
            case 14: mask = value; break;
            case 15: softness = clamp(value, 1u, 256u); break;
            }
        }
    };
    struct ColorPanel {
        u32 color = 0, opacity = 0, priority = 100;
    };
    array<ColorPanel, 3> filters{};
    array<int, 4> priority{9,7,5,3};
    u32 actorTint = 0xffffff;
    // SC3 01 05 writes offsets, then commits the new camera rectangle.
    // Interpolate on the original 1280x720 coordinate grid. Moving the
    // vertices of the enlarged image would produce a different zoom.
    template <class Pose> struct Movement {
        Pose from{};
        u32 ticks=0;
        bool easeOut=false;
        void start(const Pose &pose,u32 curve) {
            if (ticks) return;
            from=pose;
            ticks=curve&65535;
            easeOut=(curve&65536)!=0;
        }
        float portion(u32 i) const {
            float t=float(i)/ticks;
            return easeOut?t*(2-t):t;
        }
    };
    struct Transition {
        array<Movement<Plane>,8> cameras{};
        array<Movement<Actor>,4> actors{};
        u32 oldPlanes=0, moveTicks=0, calendarAt=0;
        bool group=false, resetScene=false, closeWindow=false, memoryZoom=false;
        u32 openBoard=0, closeBoard=0;
        u32 focusTicks=0, focusMask=empty, focusSoftness=0, focusCut=0;
        bool clearingFocus=false;
        bool foldPhone=false;
        u32 foldAt=0, mailStride=0;
        u32 color=0, cover=0, reveal=0, flash=0, flashColor=0;
        u32 mask=empty, softness=32, ticks=0, quake=0, amplitude=0;
        bool inverse=false;
        int actorMs=-1;
        u32 total() const { return cover + reveal + flash; }
    } transition;
    const Book *book = nullptr;
    const Chapter *chapter = nullptr;
    u32 script = 0, pc = 0, next = 0, date = 0;
    int fadeDuration = -1;
    u32 lensTicks = 0;
    // TIT001..TIT012 precede the dialogue scene within the same SC3
    // page. Chapter 10 chooses one of two plates through a mail flag.
    struct ChapterCard {
        u32 image=empty, start=0, rise=0, end=0;
        bool active() const {return image!=empty && end>start;}
    } card;
    u32 chapterPlate=empty;
    // MACROSYS 95..98 set work 4363. The selected message window
    // can span several lines and is restored by replaying the same cues.
    enum class MessageWindow { Dialogue, Full, Phone } window=MessageWindow::Dialogue;
    bool restoredPage=false;
    array<Actor, 4> actors{};
    array<Plane, 8> planes{};
    u32 depthBlur=0,depthCut=1;
    Scene scene;
    StoryMark mark;
    deque<HistoryLine> backlog;
    string text;
    vector<Choice> choices;
    bool ended = false;
    bool legacyMail = false, unreadLost = false;
    std::minstd_rand mailRandom{1};
    // Sound variation must not alter delivery or branch selection.
    std::minstd_rand keyRandom{1};
    array<u8, 110> illustrations{};
    set<u32> inspected;
    enum class Menu { None, Phone, Letter, Reply, Timer, Forum } menu{};
    Phone phone;
    // SC3 keeps the four entered symbols visible through the result line.
    // The two recognised codes still use one byte in the v3 answer stream.
    static constexpr u8 timerMarker = 252;
    static constexpr string_view timerKeys = "0123456789*#";
    string timerInput;
    static int timerAnswer(string_view code) {
        return code=="120#" ? 0 : code=="#120" ? 1 : 2;
    }
    static u32 encodeTimer(string_view code) {
        if (code.size()!=4) return empty;
        u32 value=0;
        for (char symbol : code) {
            auto n=timerKeys.find(symbol);
            if (n==string_view::npos) return empty;
            value=value*12+u32(n);
        }
        return value;
    }
    bool decodeTimer(u32 value) {
        if (value>=12*12*12*12) return false;
        timerInput.resize(4);
        for (int pos=3;pos>=0;--pos) {
            timerInput[pos]=timerKeys[value%12];
            value/=12;
        }
        return timerAnswer(timerInput)==2;
    }
    // The script can hold an open phone in front of the scene even when
    // its screen is dark and the player has no input focus.
    struct Handset {
        bool raised = false, blocked = true, enabled = false, scripted = false;
        bool incoming = false, closeup = false;
        u32 screen = 99, placement = 39, model=0;
        u32 menu=0, mailbox=0, entry=0, person=Phone::none;
        // Work[6807] is the selection in the mailbox. Work[1422]
        // addresses scripted seeks, and phone.last is delivery order.
        u32 letter=Phone::none, draft=Phone::none, row=0, photo=Phone::none;
    } handset;
    u32 mailVisits=0;
    u32 shownLetter() const {
        return handset.letter==Phone::none ? phone.last : handset.letter;
    }
    // Captured at SC3 wait instructions, before intervening phone macros
    // change the visible screen or consume the unread indicator.
    struct Hold {
        u32 until;
        Handset pose;
        bool unread, hideWindow;
        u32 gate=0, letter=empty;
        int photoFade=0;
        bool typing=false;
    };
    vector<Hold> holds;
    u32 waitTicks() const { return holds.empty()?0:holds.back().until; }
    u32 target = 0, flag = 0, voice = empty, film = empty, currentLine = 0;
    bool mailArrived = false;
    u32 videoLayer = empty, legacyMovies = 0;
    u32 replySlot = Phone::none, available = Phone::none, mistakes = 0, latestTip = empty;
    u64 awards = 0;
    vector<u32> replies, pageTips;
    string speaker;
    array<string, 4> loops{}, effects{};
    array<bool, 4> changed{};
    // Sound changes belong to the preceding SC3 wait, even when several
    // commands on the same SE channel lead to just one line of dialogue.
    struct EffectCue {
        u32 tick, bus, sample;
        bool repeat;
    };
    vector<EffectCue> effectCues;
    set<u32> unlocked, boards;
    bool filmActive() const { return film != empty; }

    bool enter(u32 id) {
        if (chapter) {
            awards |= chapter->completion;
            phone.registered=(phone.registered|chapter->addContacts)&~chapter->removeContacts;
        }
        if (!id) {
            ended = true;
            return false;
        }
        auto part = book->story.find(id);
        if (part == book->story.end())
            return false;
        script = id;
        videoLayer = empty;
        chapter = &part->second;
        pc = 0;
        if (auto seed = book->seeds.find(id); seed != book->seeds.end()) {
            phone.pending = seed->second;
            if (id == 84 || (id >= 126 && id <= 168)) {
                static const map<u32, pair<u32, u32>> carry = {{84, {334, 335}},
                                                               {126, {340, 341}},
                                                               {142, {371, 377}},
                                                               {156, {380, 381}},
                                                               {168, {385, 386}}};
                if (auto it = carry.find(id); it != carry.end() && phone.has(it->second.first, 1))
                    phone.pending[0] = it->second.second;
                // MAIN00 labels 0 and 3 have opposite conditions. After
                // flag 334 only Kurisu's chain is scheduled, otherwise Mayuri's.
                if (id < 168 && phone.has(334, 1) == legacyMail)
                    phone.pending[1] = id == 84 ? 443 : id == 126 ? 448 : id == 142 ? 460 : 468;
            }
        }
        phone.contact = Phone::none;
        phone.numbers.fill(UINT32_MAX);
        dialRetries=0;
        available = Phone::none;
        next = chapter->next;
        actors = {};
        planes = {};
        filters = {};
        actorTint = 0xffffff;
        depthBlur=0;
        depthCut=1;
        priority = {9,7,5,3};
        handset = {};
        mailVisits=0;
        scene = {};
        return true;
    }
    static int slot(u32 mask) {
        return has_single_bit(mask) && mask <= 128 ? countr_zero(mask) : -1;
    }
    void visual(u32 macro,u32 ticks) {
        if (macro>=6 && macro<14) {
            // MACROSYS 6..13 reset a layer's work rectangle, opacity
            // and effects. Its bitmap stays resident until Load/Swap.
            // A subsequent +2400 can reuse it at a new source rectangle.
            auto &plane=planes[macro-6];
            plane={plane.id,false};
        }
        else if (macro==29) {
            // MACROSYS clears the staging slots as well as the front layers.
            window=MessageWindow::Dialogue;
            transition.resetScene=true;
            depthCut=1;depthBlur=0;
            actors={};
            planes={};
            filters={};
            actorTint = 0xffffff;
            priority={9,7,5,3};
        } else if (macro>=63 && macro<=70)
            actors[(macro-63)%4]={};
        else if (macro>=95 && macro<=98)
            window=macro==97 ? MessageWindow::Phone : macro==95 ? MessageWindow::Full : MessageWindow::Dialogue;
        else if (macro == 116)
            actorTint = book->visuals.actorTint(ticks);
        else if (macro >= 127 && macro <= 134)
            actorTint = book->visuals.actorTint(planes[macro-127].id);
        else if (macro>=147 && macro<=158)
            priority=book->visuals.order[macro-147];
        else if (macro==373 || macro==374) {
            depthCut=1;
            depthBlur=macro==373?8:0;
        } else if (macro==800) {
            // MACROSYS 800..803 capture the scene, raise Work[4750]
            // by four and Work[4401] by eight on each step. The next
            // scene is revealed under the opaque white layer.
            transition.memoryZoom=true;
            transition.closeWindow=true;
            transition.cover=32;
            transition.color=0xffffff;
            filters[0]={0xffffff,256,100};
        } else if (macro>=159 && macro<=236)
            transition.actorMs = (macro - 159) % 6 == 2 ? 0 :
                ticks == empty ? 16 * 1000 / 60 : int(min(ticks,256u)*1000/60);
        else if (macro<book->visuals.table.size()) {
            using Fx = VisualMacros::Preset;
            auto p=book->visuals.table[macro];
            if (p.kind==Fx::Cover) {
                if (p.ticks || !transition.cover) {
                    transition.color=p.value;
                    transition.cover=p.ticks;
                }
                filters[0]={p.value,256,100};
            } else if (p.kind==Fx::Reveal) {
                transition.reveal=p.ticks;
                if (!transition.cover) transition.color=filters[0].color;
                filters[0]={};
            } else if (p.kind==Fx::Flash) {
                transition.flash=p.ticks;
                transition.flashColor=p.value;
            } else if (p.kind==Fx::Shake) {
                transition.quake=p.ticks;
                transition.amplitude=min(p.value,48u);
            }
        }
    }
    void colorField(u32 a,u32 b) {
        if (a/10>=filters.size()) return;
        auto &f=filters[a/10];
        if (a%10==0) f.color=b&0xffffff;
        if (a%10==1) f.opacity=min(b,256u);
        if (a%10==2) f.priority=min(b,100u);
    }
    void changePlane(u32 macro,u32 frames) {
        if ((macro>=495&&macro<503)||(macro>=517&&macro<525)) frames=60;
        u32 duration = frames==empty ? 16 : min(frames,256u);
        fadeDuration=int(duration*1000/60);
        auto wipe = [&](const Plane &plane, bool inverse) {
            if ((plane.effect==15||plane.effect==16) && plane.mask<256) {
                transition.mask=plane.mask;
                transition.ticks=duration;
                transition.softness=plane.softness;
                transition.inverse=inverse;
            }
        };
        if (macro>=495 && macro<=510) {
            auto &plane=planes[(macro-495)%8];
            wipe(plane,false);
            plane.visible=true;
        } else if (macro>=517 && macro<=532) {
            auto &plane=planes[(macro-517)%8];
            wipe(plane,true);
            plane.visible=false;
        } else if (macro==431 || macro==436) {
            wipe(planes[1],macro==436);
            planes[1].visible=macro==431;
        } else if (macro==420 || macro==425 || macro==441) {
            u32 index=macro==441?2:1;
            wipe(planes[index],false);
            if (macro==425)
                for(auto &actor:actors) actor.visible=false;
            // The closing macro swaps the bitmaps. The hidden slot
            // can be swapped back without another load (e.g. SG03_02).
            auto oldId=planes[index-1].id;
            planes[index-1]=planes[index];
            auto &target=planes[index-1];
            target.visible=true;
            target.effect=0;
            target.priority=index==1?0:20;
            planes[index]={oldId,false};
        }
    }
    void groupSwap(u32 selection,u32 frames) {
        // MACROSYS 1142 remembers the active slots. 1144 dissolves the
        // composited group and moves the selected staging plane into
        // the first active slot (1160..1163). Later pans use that slot.
        u32 mask=selection&255;
        if (!mask || !transition.oldPlanes) return;
        int from=countr_zero(mask),to=countr_zero(transition.oldPlanes);
        if (from==to || planes[from].id==empty) return;
        auto order=planes[to].priority;
        auto oldId=planes[to].id;
        planes[to]=planes[from];
        planes[to].priority=order;
        planes[to].visible=true;
        planes[to].effect=0;
        planes[from]={oldId,false};
        transition.group=true;
        transition.cameras[to]={};
        transition.cameras[from]={};
        u32 length=frames==empty ? 16 : min(256u,frames);
        fadeDuration=transition.actorMs=int(length*1000/60);
    }
    static void cameraRect(Sprite &target,const Plane &plane,float w,float h) {
        target.width=w;
        target.height=h;
        if (plane.mode==2 || plane.scale!=1000) {
            float scale=plane.scale*.001f;
            target.width*=scale;
            target.height*=scale;
            // The authored camera center may extend outside the plate.
            target.x=width*.5f-plane.x*scale;
            target.y=height*.5f-plane.y*scale;
        } else if (plane.mode==1) {
            target.width*=float(width)/plane.sourceW;
            target.height*=float(height)/plane.sourceH;
            target.x=-plane.offsetX*float(width)/plane.sourceW;
            target.y=-plane.offsetY*float(height)/plane.sourceH;
        } else {
            target.x=-float(plane.x==640?0:plane.x);
            target.y=-float(plane.y==360?0:plane.y);
        }
    }
    // SC3 rounds the signed offset before adding it to the old value.
    static int moveValue(int start,int end,float t) {
        return t>=1 ? end : start+int((end-start)*t+.5f);
    }
    template<class Move, class Sample>
    void interpolate(int slot,const Move &move,const Sprite &target,Sample sample) {
        unsigned steps=min(move.ticks,128u);
        transition.moveTicks=max(transition.moveTicks,move.ticks);
        scene.sprites[slot]=sample(0);
        unsigned last=0;
        for (unsigned n=1;n<=steps;++n) {
            unsigned tick=n*move.ticks/steps;
            unsigned time=(tick*1000+30)/60;
            scene.animate(slot,n==steps ? target : sample(move.portion(tick)),time-last,true);
            last=time;
        }
    }
    bool moveCamera(int i,int slot,const Plane &to,const Sprite &target) {
        const auto &move=transition.cameras[i];
        const auto &from=move.from;
        if (!move.ticks || from.id!=to.id || (to.id>>24)==255) return false;
        auto [nw,nh]=book->plateSize(to.id);
        interpolate(slot,move,target,[&](float t) {
            auto pose=to;
            pose.x=moveValue(from.x,to.x,t);
            pose.y=moveValue(from.y,to.y,t);
            pose.offsetX=moveValue(from.offsetX,to.offsetX,t);
            pose.offsetY=moveValue(from.offsetY,to.offsetY,t);
            pose.sourceW=max(1,moveValue(from.sourceW,to.sourceW,t));
            pose.sourceH=max(1,moveValue(from.sourceH,to.sourceH,t));
            pose.scale=max(1,moveValue(from.scale,to.scale,t));
            auto s=target;
            cameraRect(s,pose,nw*(width/1920.f),nh*(height/1080.f));
            return s;
        });
        return true;
    }
    static void placeActor(Sprite &s, const Book::ActorBox &box, int x, int y) {
        s.width=box.w/3*2;
        s.height=box.h/3*2;
        s.x=x+box.x/3*2*s.scaleX;
        s.y=y+box.y/3*2*s.scaleY;
    }
    bool moveActor(int i,const Actor &to,const Sprite &target, const Book::ActorBox &box) {
        const auto &move=transition.actors[i];
        const auto &from=move.from;
        if (!move.ticks || from.id!=to.id) return false;
        interpolate(i,move,target,[&](float t) {
            auto s=target;
            s.scaleX=from.scaleX+(to.scaleX-from.scaleX)*t;
            s.scaleY=from.scaleY+(to.scaleY-from.scaleY)*t;
            placeActor(s,box,moveValue(from.x,to.x,t),moveValue(from.y,to.y,t));
            return s;
        });
        return true;
    }
    bool outOfFocus(int z) const { return depthBlur && z<int(depthCut*16); }
    // The blur kernel is measured on the composite, not in source
    // texels. A plate enlarged twofold needs half the kernel width.
    u32 focusRadius(float zoom) const {
        float taps=2*((depthBlur*5+4)/8)+1;
        return u32(clamp(floorf(taps*.5f/max(zoom,.125f)),1.f,16.f));
    }
    string actorImage(const Actor &a,int z) const {
        string file="actor/"+to_string(a.id)+"/"+to_string(a.face);
        if (outOfFocus(z)) file+="/f"+to_string(focusRadius(a.scaleX));
        return file;
    }
    void compose() {
        auto previous = std::move(scene.sprites);
        string oldBackground = std::move(scene.background);
        u32 oldColor=scene.clearColor;
        scene.clearColor = 0xff000000;
        scene.setBackground({});
        scene.motionMs=scene.fadeMs=0;
        scene.shakeMs=int(transition.quake*1000/60);
        scene.shakeX=scene.shakeY=float(transition.amplitude);
        int duration = fadeDuration < 0 ? 230 : fadeDuration;
        fadeDuration = -1;
        bool replaceLayer=false;
        auto matte = [](u32 color,u32 mask,u32 cut,u32 softness) {
            return "matte/"+to_string(color&0xffffff)+"/"+to_string(mask)+"/"+
                   to_string(cut)+"/"+to_string(softness);
        };
        // Low priorities are painted first. Keep the base plate even when a
        // transparent event plane, zoomed inset or solid-color mask covers it.
        for (int i=0;i<8;++i) {
            const auto &plane=planes[i];
            if (!plane.visible || plane.id==empty) continue;
            Sprite target;
            target.z=int(plane.priority)*16+i;
            target.width=width;
            target.height=height;
            if ((plane.id>>24)==255) {
                bool mask=(plane.effect==15 || plane.effect==16) && plane.mask<256 &&
                          book->find("mask/"+to_string(plane.mask));
                bool translucent=plane.effect==1 || mask;
                if (!i && !translucent && !plane.priority) {
                    scene.clearColor=plane.id;
                    continue;
                }
                target.file=matte(plane.id,mask?plane.mask:empty,mask?plane.opacity:256,
                                  mask?plane.softness:256);
                if (plane.effect==1)
                    target.alpha=min(1.f,plane.opacity/256.f);
            } else {
                target.file="bg/"+to_string(plane.id);
                if (!book->find(target.file)) continue;
                const auto [nativeW,nativeH]=book->plateSize(plane.id);
                cameraRect(target,plane,nativeW*(width/1920.f),nativeH*(height/1080.f));
                if (plane.effect==22)
                    target.file="negative/"+to_string(plane.id);
                else if (outOfFocus(target.z) && nativeW) {
                    auto radius=focusRadius(target.width/(nativeW*(width/1920.f)));
                    target.file="depth/"+to_string(radius)+"/"+to_string(plane.id);
                }
                if (plane.effect==1)
                    target.alpha=min(1.f,plane.opacity/256.f);
                if (!i && !plane.priority && !transition.cameras[i].ticks && !target.x && !target.y &&
                    target.width==width && target.height==height && target.alpha==1) {
                    scene.background=target.file;
                    continue;
                }
            }
            int slot=-1-i;
            if (moveCamera(i,slot,plane,target)) continue;
            auto old=previous.find(slot);
            if (!transition.group && old!=previous.end() && old->second.file==target.file &&
                (old->second.x!=target.x||old->second.y!=target.y||
                 old->second.width!=target.width||old->second.height!=target.height)) {
                scene.sprites[slot]=old->second;
                scene.animate(slot,target,duration,false);
            } else {
                scene.sprites[slot]=target;
                replaceLayer |= old==previous.end()||old->second.file!=target.file;
            }
        }
        for (int i=0;i<3;++i) {
            auto &filter=filters[i];
            if (!filter.opacity) continue;
            auto &shade=scene.sprites[-10-i];
            shade.z=int(filter.priority)*16+12+i;
            shade.file=matte(filter.color,empty,256,256);
            shade.width=width;
            shade.height=height;
            shade.alpha=filter.opacity/256.f;
        }
        for (const auto &[layer,sprite]:previous)
            if (layer<0 && !scene.sprites.contains(layer)) replaceLayer=true;
        if (transition.group || replaceLayer || (oldBackground!=scene.background && !transition.cameras[0].ticks) || oldColor!=scene.clearColor)
            scene.fadeMs=duration;
        if (transition.total() || lensTicks)
            scene.fadeMs=0;
        int actorMs=transition.actorMs<0?130:transition.actorMs;
        for (int i = 0; i < 4; ++i) {
            auto &a = actors[i];
            if (!a.visible || a.id == empty) {
                if (previous.contains(i)) scene.fadeMs=max(scene.fadeMs,actorMs);
                continue;
            }
            Sprite sprite;
            const auto box=book->actorBox(a.id);
            sprite.z = (a.order < 0 ? priority[i] : a.order) * 16 + 8 + i;
            sprite.file = actorImage(a,sprite.z);
            sprite.alpha = a.opacity / 256.f;
            sprite.tint = actorTint;
            sprite.scaleX = a.scaleX;
            sprite.scaleY = a.scaleY;
            placeActor(sprite,box,a.x,a.y);
            if (moveActor(i,a,sprite,box)) continue;
            auto old = previous.find(i);
            // A talking mouth is a transient overlay, not a costume change.
            if (old != previous.end() && old->second.file.size()==sprite.file.size()+2 &&
                old->second.file.starts_with(sprite.file + "/"))
                old->second.file = sprite.file;
            if (!transition.group && old != previous.end() && old->second.file == sprite.file &&
                (old->second.x != sprite.x || old->second.y != sprite.y ||
                 old->second.scaleX != sprite.scaleX || old->second.scaleY != sprite.scaleY)) {
                scene.sprites[i] = old->second;
                scene.animate(i, sprite, 200, false);
            } else {
                scene.sprites[i] = sprite;
                if (old == previous.end() || old->second.file != sprite.file)
                    scene.fadeMs = max(scene.fadeMs, actorMs);
            }
        }
    }
    void apply(Cue cue) {
        const auto [op, a, b] = cue;
        int i = slot(a);
        switch (op) {
        case Op::Wait:
            if (holds.size()<64 && waitTicks()<7200) {
                if (b==1 && card.image!=empty && !card.active()) {
                    card.start=waitTicks();
                    card.rise=exchange(transition.reveal,0u);
                    card.end=card.start+min(a,1800u);
                    transition.cover=0;
                }
                bool pending=phone.last<book->mail.size()&&!phone.has(phone.last,1);
                holds.push_back({waitTicks()+min(a,1800u),handset,pending,
                                 b!=0 || handset.photo!=Phone::none || transition.mailStride!=0,
                                 0,shownLetter()});
            }
            break;
        case Op::LensFade:
            lensTicks = a;
            break;
        case Op::BoardFade: {
            u32 ticks=b==empty ? 16 : min(b,256u);
            if (a==145) transition.openBoard=ticks;
            else {
                transition.closeBoard=ticks;
                handset.screen=0;
            }
            break;
        }
        case Op::Handset:
            if (a==2600) {
                if (!b && handset.raised) {
                    transition.foldPhone=true;
                    transition.foldAt=waitTicks();
                }
                handset.raised=b;
            }
            if (a == 2612) handset.blocked = b;
            if (a == 2616) {
                // A +2616 after a scripted fade only restores the
                // upper-left indicator once that fade has finished.
                if (b) transition.calendarAt=transition.total()+waitTicks()+transition.closeBoard;
                handset.enabled = b;
                handset.scripted = true;
            }
            if (a == 6802) handset.screen = b;
            if (a == 6803) handset.menu=b;
            if (a == 6812) handset.mailbox=b;
            if (a==6813 && shownLetter()<book->mail.size()) {
                auto count=layoutMail(book->mail[shownLetter()]).size();
                u32 last=count>9?u32(min<size_t>(count-9,64)):0;
                transition.mailStride=b;
                handset.screen=5;
                handset.incoming=false;
                // The three headers move out of the viewport first.
                // The final row stays visible under the attachment menu.
                while (handset.row<last) {
                    if (++handset.row<last) apply({Op::Wait,b,2});
                }
            }
            if (a == 6815 || a==6821) handset.entry=b;
            if (a == 6851) handset.closeup = b!=0;
            if (a == 6856 && b<=4) handset.model = b;
            if (a == 6842) handset.placement = b;
            break;
        case Op::CloseWindow:
            transition.closeWindow=true;
            break;
        case Op::EntryBackground:
            // MACROSYS 29 explicitly cleared both banks before the
            // caller jumped past the next chapter's stand-alone setup.
            // SG01's browser exit, for instance, stays black until the
            // next masked swap, six dialogue lines later.
            if (transition.resetScene) {
                if (i>=0 && planes[i].id==empty) planes[i]={0xff000000u,true};
                break;
            }
            [[fallthrough]];
        case Op::Background:
            if (i >= 0) {
                planes[i] = {b, true};
                if (b>=487 && b<=498)
                    chapterPlate=card.image=b;
            }
            break;
        case Op::CopyBackground:
            if (i >= 0 && b < planes.size())
                planes[i] = {planes[b].id, true};
            break;
        case Op::FocusActor:
            if (a<priority.size())
                depthCut=actors[a].order<0 ? priority[a] : actors[a].order;
            break;
        case Op::FocusRamp: {
            const auto &mat=planes[1];
            if (mat.id==0xff000000 && mat.mask<256 &&
                (mat.effect==15 || mat.effect==16) && mat.softness) {
                transition.focusTicks=a;
                transition.focusCut=b&65535;
                transition.clearingFocus=(b&65536)!=0;
                transition.focusMask=mat.mask;
                transition.focusSoftness=mat.softness;
            }
            break;
        }
        case Op::Defocus:
            if(a==6302) depthBlur=min(b,16u);
            if(a==6303) depthCut=min(b,100u);
            break;
        case Op::ColorField:
            colorField(a,b);
            break;
        case Op::VisualMacro:
            visual(a,b);
            break;
        case Op::Move:
            if (a>=2400 && a<2480)
                transition.cameras[(a-2400)/10].start(planes[(a-2400)/10],b);
            if (a>=2500 && a<2580)
                transition.actors[(a-2500)/10%4].start(actors[(a-2500)/10%4],b);
            break;
        case Op::BeginGroup:
            transition.oldPlanes=0;
            for (unsigned k=0;k<planes.size();++k)
                if (planes[k].visible && planes[k].id!=empty) transition.oldPlanes|=1u<<k;
            break;
        case Op::EndGroup:
            groupSwap(a,b);
            break;
        case Op::Camera:
            if (a / 40 < planes.size())
                planes[a/40].set(a%40,b);
            break;
        case Op::Transition:
            changePlane(a,b);
            break;
        case Op::Swap:
            if (i >= 0 && slot(b) >= 0) {
                swap(planes[i], planes[slot(b)]);
                swap(planes[i].visible, planes[slot(b)].visible);
            }
            break;
        case Op::Visibility:
            if (a < planes.size())
                planes[a].visible = b;
            if (a >= 10 && a < 14)
                actors[a - 10].visible = b;
            break;
        case Op::LoadActor:
            if (i >= 0 && b < 32768) {
                auto &actor = actors[i % 4];
                // 10 05 changes the drawing in one actor slot. The
                // position and scale live in its Work row and survive
                // costume and pose changes until MACROSYS 63..70.
                actor.visible = true;
                actor.id = b;
                actor.face = 1;
            }
            break;
        case Op::ActorField: {
            auto &actor = actors[a / 40 % 4];
            if (a % 40 == 0 && int(b)>=-4096 && int(b)<=1920)
                actor.x = int(b);
            if (a % 40 == 1 && int(b)>=-4096 && int(b)<=1440)
                actor.y = int(b);
            if ((a % 40 == 5 || a % 40 == 6) && b >= 100 && b <= 4000)
                (a % 40 == 5 ? actor.scaleX : actor.scaleY) = b / 1000.f;
            if (a % 40 == 7 && b <= 256)
                actor.opacity = b;
            if (a % 40 == 10 && b <= 100)
                actor.order = int(b);
            if (a % 40 == 12 && b && b < 256)
                actor.face = b;
            break;
        }
        case Op::HideActors:
            transition.actorMs=int(min(b,256u)*1000/60);
            for (int j = 0; j < 4; ++j)
                if (a & (1u << j))
                    actors[j].visible = false;
            break;
        case Op::Music:
            scene.music = a == empty ? "" : "bgm/" + to_string(a);
            break;
        case Op::Effect:
            effectCues.push_back({waitTicks(), b&3, a, (b&4)!=0});
            effects[b & 3] = "se/" + to_string(a);
            loops[b & 3] = b & 4 ? effects[b & 3] : "";
            changed[b & 3] = true;
            break;
        case Op::StopEffect:
            effectCues.push_back({waitTicks(), a&3, empty, false});
            loops[a & 3].clear();
            effects[a & 3].clear();
            changed[a & 3] = true;
            break;
        default:
            break;
        }
    }
    bool animateMouth(u32 tick, bool speaking=true) {
        if (voice == empty || speaker.empty() || tick >= 600 || book->lip.size() < 4 ||
            voice >= (book->lip.size() - 4) / 4)
            return false;
        u32 value = speaking?book->mouth(voice, tick):0;
        bool active = false;
        for (auto &[i, sprite] : scene.sprites) {
            if (i < 0 || i >= 4)
                continue;
            auto &actor = actors[i];
            auto it = book->cast.find(actor.id);
            if (it == book->cast.end() || it->second != speaker)
                continue;
            sprite.file = actorImage(actor,sprite.z);
            if (value)
                sprite.file += "/" + to_string(value);
            active = speaking && tick < le16(&book->lip[6 + voice * 4]);
        }
        return active;
    }
    bool movie(u32 id) {
        if (book->film(id).empty())
            return false;
        film = id;
        videoLayer = empty;
        checkpoint();
        return true;
    }
    void checkpoint() {
        ++mark.page;
        mark.chapterId = script;
        mark.line =
            (!text.empty() ? currentLine + 1 : 0) | (legacyMail ? 0 : StoryMark::currentMail) |
            (chapterPlate==497 ? StoryMark::alternateTitle : 0) | (mark.line & StoryMark::seedMask);
    }
    bool ask(Menu type, u32 dest, u32 which = 0) {
        target = dest;
        flag = which;
        menu = type;
        if (type == Menu::Forum) {
            choices = {{"返回剧情", 0}};
        } else if (type == Menu::Timer) {
            timerInput.clear();
            choices = {{"120#", 0}, {"#120", 1}, {"重试", 2}};
        } else if (type == Menu::Letter) {
            choices = {{"打开来信", 0}, {"暂不回复", 1}};
        } else if (type == Menu::Reply) {
            const auto &mail = book->mail[dest];
            replies.clear();
            for (auto id : mail.links) {
                if (book->mail[id].kind != 3 || replies.size() >= mail.keywords.size())
                    continue;
                replies.push_back(id);
                choices.push_back({"回复 " + to_string(replies.size()), int(replies.size()) - 1});
            }
            choices.push_back({"关闭", int(replies.size())});
        } else if (which == 47) {
            choices = {{"接听电话", 0}, {"不接听", 1}};
        } else if (which == 54 || which == 55) {
            u32 numbers = phone.numbers[which - 54];
            for (int i = 0; i < 4; ++i, numbers >>= 8) {
                u32 id = numbers & 255;
                if (id >= book->contacts.size())
                    continue;
                choices.push_back({(which == 54 ? "拨打 " : "发送 ") + to_string(i + 1), int(id)});
            }
            if (choices.empty())
                choices.push_back({which == 54 ? "拨打电话" : "发送 D-Mail", 999});
            choices.push_back({which == 54 ? "不拨打" : "不发送", -1});
        } else
            choices = {{"查看来信", 0}, {"暂不查看", 1}};
        float w = min(232.f, 1100.f / choices.size());
        for (size_t i = 0; i < choices.size(); ++i) {
            auto &c = choices[i];
            c.x = 640 + (float(i) - choices.size() * .5f) * w;
            c.y = 583;
            c.w = w - 8;
            c.h = 58;
        }
        if (!browsing) checkpoint();
        return true;
    }
    bool deliver() {
        if (phone.contact >= phone.pending.size())
            return false;
        u32 contact = phone.contact;
        phone.contact = Phone::none;
        u32 id = phone.pending[contact];
        if (id >= book->mail.size() || phone.has(id, 0))
            return false;
        phone.pending[contact] = Phone::none;
        phone.receive(id);
        replySlot = contact;
        available = id;
        scene.effect = book->find("se/162.ogg") ? "se/162" : "";
        return ask(Menu::Letter, id);
    }
    void inspectMail(u32 id) {
        phone.read(id);
        if (id < book->mail.size() && book->mail[id].incoming()) {
            inspected.insert(id);
            awards |= u64(1) << 25;
        }
    }
    void shift(const Timeline &rule) {
        // The mailbox is local to this worldline. Separate the presence bit
        // from the flags that MAIN00 reads to decide the next chapter.
        if (rule.inspectUnread && !unreadLost)
            unreadLost = any_of(book->unreadCheck.begin(), book->unreadCheck.end(),
                                [&](u32 id) { return phone.has(id, 0) && !phone.has(id, 1); });
        auto discard = [&](u32 id) {
            if (id >= phone.state.size())
                return;
            phone.state[id] &= u8(~1u);
            if (available == id)
                available = Phone::none;
            if (phone.last == id)
                phone.last = Phone::none;
        };
        for (u32 id : phone.log)
            if (id >= rule.clearFrom && id < 645)
                discard(id);
        erase_if(phone.log, [&](u32 id) { return !phone.has(id, 0); });
        for (auto [id, mode] : rule.actions) {
            if (mode == 8) {
                discard(id);
                erase(phone.log, id);
            } else if (!mode)
                phone.receive(id);
            else
                phone.set(id, mode & 7, !(mode & 8));
        }
    }
    bool macro(u32 id) {
        if (id==30 && window==MessageWindow::Phone)
            window=MessageWindow::Dialogue;
        if (id >= 241 && id <= 286) {
            // MACROSYS2 265 initializes the original World Line address book.
            // Both 282 and 283 invoke 291, which deletes those four numbers.
            if (id==265) phone.registered=Phone::originalContacts;
            if (id==282||id==283) phone.registered&=~((1u<<5)|(1u<<7)|(1u<<8)|(1u<<12));
            if (!legacyMail) {
                if (auto it = book->timelines.find(id); it != book->timelines.end())
                    shift(it->second);
            }
            return false;
        }
        if (id==392 || id==403) {
            // Work[6852] fades the photo and PHONE2 together by 16/256.
            // The small handset underneath retains the previous mail row.
            if (id==392 && shownLetter()<book->mail.size()) {
                auto file=book->mail[shownLetter()].attachment;
                if (file<book->attachments.size() && !book->attachments[file].images.empty())
                    handset.photo=book->attachments[file].images.front();
            }
            if (handset.photo!=Phone::none && holds.size()<64) {
                holds.push_back({waitTicks()+16,handset,false,true,0,shownLetter(),id==392?1:-1});
            }
            if (id==403) handset.photo=Phone::none;
            return false;
        }
        if (id==33 || id==34 || id==31) {
            // SC3 has its own scroll/confirm loop for an automatic read or
            // a prepared draft. It is part of the next line, not a branch.
            // Keep that line's bookmark and the preceding phone image.
            u32 message=id==34 ? handset.draft : shownLetter();
            if (message<book->mail.size() && holds.size()<64) {
                holds.push_back({waitTicks()+1,handset,false,id!=34,id,message});
            }
            return false;
        }
        // MACROSYS2 uses SE channel 2 for call progress, switching
        // from looping dial tone 158 to one-shot 157 at connection.
        if (id==9 || id==212) apply({Op::Effect,158,2|4});
        else if (id==12 || id==13 || id==125) apply({Op::Effect,157,2});
        else if (id==14 || id==63 || id==127 || (id==117 && handset.screen!=0))
            apply({Op::Effect,156,2});
        else if (id==210) apply({Op::Effect,162,2});
        else if (id==121 || id==62) apply({Op::StopEffect,2,0});
        // Screen work performed by MACROSYS2. A scripted read uses the
        // current message without inserting an interactive bookmark page.
        if (id == 18) {
            filters[1] = filters[2] = {};
        } else if (id == 51) {
            handset.raised = true;
            handset.screen = 0;
        } else if (id == 117) {
            transition.foldPhone=handset.raised;
            transition.foldAt=waitTicks();
            handset.raised = false;
            handset.incoming = false;
        } else if (id == 9 || id == 12 || id==13 || (id >= 14 && id <= 17) || id == 109 || id == 212) {
            handset.screen = id == 14 ? 0 : id == 12 ? 11 : id == 13 ? 12 : id == 109 ? 22 :
                             id == 9 || id == 212 ? 10 : 39;
            handset.incoming = false;
            if (id==109) handset.row=0;
        } else if (id == 110) {
            // MACROSYS2 110..115 waits up to 120 ticks between authored
            // fragments. Only the final draft is committed at SEND (210).
            if (phone.current < book->mail.size() && phone.draft < phone.current &&
                phone.current - phone.draft <= 64) {
                while (phone.draft < phone.current) {
                    // Macro 111 indexes the three key sequences stored
                    // in MACROSYS2 label 116. Stop channel 2 at 113,
                    // even when the next fragment is accepted early.
                    apply({Op::Effect,172u+u32((keyRandom()-keyRandom.min())%3),2});
                    auto before=holds.size();
                    apply({Op::Wait,120,0});
                    apply({Op::StopEffect,2,0});
                    if (holds.size()!=before) holds.back().typing=true;
                    handset.draft=++phone.draft;
                }
            }
        } else if (id == 121) {
            handset.person = phone.caller;
            handset.screen = 0;
            handset.incoming = false;
        } else if (id == 123 || id == 124) {
            handset.screen = id == 123 ? 11 : 12;
            handset.incoming = false;
        } else if (id==213) {
            handset.screen=9;
            handset.incoming=false;
        } else if (id==62) {
            handset.screen=handset.mailbox ? 3 : 4;
        } else if (id==75 || id==87) {
            if (phone.current<book->mail.size()) handset.letter=phone.current;
        } else if (id==65 || id==66) {
            handset.screen=6;
            handset.person=id==66?phone.caller:Phone::none;
            handset.entry=0;
        } else if (id == 61) {
            handset.incoming = false;
            handset.screen = 4;
            handset.letter=phone.last;
        } else if (id >= 57 && id <= 59) {
            if (id==57 && phone.current<book->mail.size()) handset.letter=phone.current;
            if (shownLetter() < book->mail.size()) {
                handset.screen = 5;
                handset.row = 0;
                handset.incoming = false;
                inspectMail(shownLetter());
            }
        } else if (id == 55 || id == 56 || id == 210) {
            u32 letter = id == 210 ? phone.draft : phone.current;
            if (letter < book->mail.size()) {
                if (id==210) {
                    handset.screen=24;
                    apply({Op::Wait,60,0});
                }
                phone.receive(letter);
                if (!book->mail[letter].incoming())
                    phone.read(letter);
                else if (id == 55 || id == 56) {
                    handset.row=0;
                    handset.letter=letter;
                    mailArrived = handset.incoming = true;
                    handset.screen = 0;
                }
            }
        } else if (id == 129 || id == 130 || id == 132) {
            // MACROSYS2 132 sets flag 90 and falls through 133..139.
            // Work[1420] counts the remaining opportunities. A zero
            // draw from [0,n) delivers now, otherwise retry next line.
            if ((mark.line&StoryMark::seedMask) &&
                (phone.contact>=phone.pending.size() ||
                phone.pending[phone.contact]>=book->mail.size()))
                return false;
            if (id==132 && phone.delay>1 &&
                (!(mark.line&StoryMark::seedMask) ||
                 (mailRandom()-mailRandom.min())%phone.delay!=0))
                --phone.delay;
            else
                return deliver();
        } else if (id == 140) {
            phone.contact = Phone::none;
        } else if (auto rule = book->deliveries.find(id); rule != book->deliveries.end()) {
            const auto &allowed = rule->second;
            phone.contact = find(allowed.begin(), allowed.end(), phone.pending[0]) == allowed.end()
                                ? Phone::none
                                : 0;
        } else if (id == 351 && phone.has(338, 1))
            phone.pending[0] = 340;
        else if ((id == 353 && phone.has(379, 1)) ||
                 (id == 355 && phone.has(377, 1) && !phone.has(377, 4)))
            phone.pending[0] = 380;
        else if (id == 358 && phone.has(404, 1))
            phone.pending[1] = 405;
        else if (id == 360 && (phone.has(451, 1) || phone.has(452, 1)))
            phone.pending[1] = 453;
        else if (id == 363 && phone.has(464, 1))
            phone.pending[1] = 467;
        else if (id >= 405 && id <= 411) {
            constexpr u32 credits[] = {1, 25, 26, 3, 4, 5, 2};
            return movie(credits[id - 405]);
        }
        return false;
    }
    // An outgoing call can be initiated on any line carrying the
    // corresponding IF, not just on the first line of its SC3 window.
    // Retain the original single-choice page for earlier save files.
    struct Outgoing {
        u32 request, flag, contact;
        int option;
    };
    vector<Outgoing> offers() const {
        vector<Outgoing> out;
        if (!chapter || !book || ended || filmActive()) return out;
        if (menu!=Menu::None && menu!=Menu::Phone) return out;
        auto add=[&](u32 request) {
            if (request>=chapter->cues.size()) return;
            auto [op,dest,which]=chapter->cues[request];
            if (op!=Op::Phone || (which!=54 && which!=55) || pc>dest) return;
            if (request>=pc)
                for (u32 j=pc;j<request;++j)
                    if (chapter->cues[j].op!=Op::Phone) return;
            u32 mask=phone.numbers[which-54];
            int option=0;
            for (int j=0;j<4;++j,mask>>=8) {
                u32 id=mask&255;
                if (id<book->contacts.size()) out.push_back({request,which,id,option++});
            }
            if (!option) out.push_back({request,which,Phone::none,0});
        };
        if (auto it=chapter->phoneTests.find(currentLine);it!=chapter->phoneTests.end()) {
            for (u32 request:it->second) add(request);
        } else if (menu==Menu::Phone && flag>=54 && pc) add(pc-1);
        return out;
    }
    void selectContact(u32 which,u32 id) {
        phone.selected=id;
        if (id<book->contacts.size()) {
            handset.person=id;
            if (which==54) phone.caller=id;
        }
        handset.raised=true;
        handset.incoming=false;
    }
    // Two microwave scenes jump back to the same instruction if the
    // caller keeps advancing without making the required call.
    u32 dialRetries=0;
    static constexpr u8 lateMarker=253;
    static constexpr u32 repeatCall=0x4000;
    void recordCall(u32 value) {
        mark.answers[mark.count++]=lateMarker;
        for (u32 v:{mark.page,value}) {
            mark.answers[mark.count++]=u8(v);
            mark.answers[mark.count++]=u8(v>>8);
        }
    }
    bool repeatDial() {
        if (!chapter || chapter->phoneRetry.empty() || menu!=Menu::None ||
            text.empty() || mark.count+5>=mark.answers.size() || mark.page>=65536) return false;
        for (auto offer:offers()) {
            auto loop=chapter->phoneRetry.find(offer.request);
            if (loop==chapter->phoneRetry.end() || loop->second>=pc) continue;
            auto following=chapter->phoneTests.upper_bound(currentLine);
            if (following!=chapter->phoneTests.end() &&
                find(following->second.begin(),following->second.end(),offer.request)!=following->second.end())
                continue;
            recordCall(repeatCall);
            ++dialRetries;
            pc=loop->second;
            return true;
        }
        return false;
    }
    bool dialLate(u32 which,u32 id) {
        if (menu!=Menu::None || text.empty() || mark.page>=65536 ||
            mark.count+5>=mark.answers.size() || id>Phone::none) return false;
        for (auto offer:offers()) {
            if (offer.flag!=which || offer.contact!=id || offer.request>=pc) continue;
            recordCall(id|((which-54)<<15));
            flag=which;
            target=pc=chapter->cues[offer.request].a;
            selectContact(which,id);
            return true;
        }
        return false;
    }
    // Several successive SAY commands test the *same* phone trigger
    // (2606 for a message, 2607 for a call). The choice bookmark lives
    // on its first test. A later press must jump to the same destination
    // from the actual line the reader reached.
    u32 signalRequest() const {
        if (!book || !chapter || ended || filmActive() ||
            (menu != Menu::None && menu != Menu::Phone))
            return empty;
        auto it = chapter->phoneTests.find(currentLine);
        if (it == chapter->phoneTests.end()) return empty;
        for (u32 request : it->second) {
            if (request >= chapter->cues.size() || request > pc) continue;
            auto [op, dest, which] = chapter->cues[request];
            if (op == Op::Phone && (which == 46 || which == 47) && pc < dest &&
                (menu == Menu::None || (flag == which && target == dest)))
                return request;
        }
        return empty;
    }
    u32 signal() const {
        u32 request = signalRequest();
        return request == empty ? 0 : chapter->cues[request].b;
    }
    void answerSignal(u32 which) {
        handset.raised = true;
        handset.incoming = false;
        if (which == 47) {
            handset.screen = 11;
            handset.person = phone.caller;
        } else {
            // If the branch starts with a choice between existing mail,
            // use the message the player actually read. Direct SC3 and
            // legacy saves use the newest eligible message by default.
            if (!phone.has(handset.letter,3)) {
                auto it=find_if(phone.log.rbegin(),phone.log.rend(),[&](u32 n){ return phone.has(n,3); });
                handset.letter=it==phone.log.rend()?phone.last:*it;
            }
            if (shownLetter()<book->mail.size()) {
                handset.screen = 5;
                handset.row=0;
                inspectMail(shownLetter());
            }
        }
    }
    static constexpr u32 lateMessage = 0x4001, lateCall = 0x4002;
    bool answerLate(u32 which) {
        u32 request = signalRequest();
        if (menu != Menu::None || text.empty() || request >= pc || signal() != which ||
            mark.page >= 65536 || mark.count + 5 >= mark.answers.size())
            return false;
        recordCall(which == 46 ? lateMessage : lateCall);
        flag = which;
        target = pc = chapter->cues[request].a;
        answerSignal(which);
        return true;
    }
    void reply(int pick) {
        if (size_t(pick) >= replies.size())
            return;
        u32 id = replies[pick];
        awards |= u64(1) << 26;
        phone.set(target, 4, true);
        available = Phone::none;
        phone.set(id, 0, true);
        phone.read(id);
        if (replySlot < phone.pending.size()) {
            const auto &links = book->mail[id].links;
            if (!links.empty())
                phone.pending[replySlot] = links.front();
        }
    }
    // A letter can be opened again from the inbox before Phone(19).
    // Bookmark choices are normally a single option index. The reserved
    // marker includes a page so a voluntary inbox action replays in order.
    static constexpr u8 reopenMarker = 255, readMarker = 254, sendMarker = 251;
    void recordMail(u8 marker, u32 id) {
        mark.answers[mark.count++] = marker;
        for (u32 v : {mark.page, id}) {
            mark.answers[mark.count++] = u8(v);
            mark.answers[mark.count++] = u8(v >> 8);
        }
        inspectMail(id);
    }
    bool readInbox(u32 id) {
        bool routed=phone.has(id,3) && !phone.has(id,2) && signal()==46;
        if (!book || ended || id >= book->mail.size() || !book->mail[id].incoming() ||
            !phone.has(id, 0) || (phone.has(id, 1) && (!routed || handset.letter==id)) ||
            mark.page >= 65536 || mark.count + 5 >= mark.answers.size())
            return false;
        if (routed) handset.letter=id;
        recordMail(readMarker, id);
        return true;
    }
    // Mailbox navigation is an overlay on the current line. Only the
    // read and the actual send belong in the replay stream. A player
    // may cancel, open a different letter, or resume the game here.
    bool browsing = false;
    bool browseMail(u32 id) {
        if (!book || ended || !choices.empty() || filmActive() || id != available ||
            id >= book->mail.size() || !phone.has(id, 1) || mark.count + 6 >= mark.answers.size() ||
            mark.page >= 65536 || menu != Menu::None)
            return false;
        browsing = true;
        return ask(Menu::Reply, id);
    }
    bool sendMail(int pick) {
        if (!browsing || menu != Menu::Reply || target != available ||
            size_t(pick) >= replies.size() || mark.count + 6 >= mark.answers.size())
            return false;
        recordMail(sendMarker, target);
        mark.answers[mark.count++] = u8(pick);
        reply(pick);
        return true;
    }
    void leaveMail() {
        if (!browsing) return;
        choices.clear();
        replies.clear();
        menu = Menu::None;
        browsing = false;
    }
    // Older bookmarks do contain a separate page for opening a reply.
    bool reopen(u32 id) {
        if (!book || ended || !choices.empty() || filmActive() || id != available ||
            id >= book->mail.size() || mark.count + 6 >= mark.answers.size() || mark.page >= 65536)
            return false;
        recordMail(reopenMarker, id);
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        return ask(Menu::Reply, id);
    }
    bool step(int pick = -1) {
        if (ended || browsing)
            return false;
        if (!choices.empty() &&
            (size_t(pick) >= choices.size() || mark.count >= mark.answers.size()))
            return false;
        text.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        lensTicks = 0;
        transition = {};
        card={};
        restoredPage=false;
        holds.clear();
        mailArrived = false;
        changed.fill(false);
        effectCues.clear();
        scene.voice.clear();
        scene.fadeMs = 0;
        voice = film = latestTip = empty;
        pageTips.clear();
        speaker.clear();
        if (!choices.empty()) {
            bool accepted = size_t(pick + 1) < choices.size();
            int result = choices[pick].result;
            u32 input = menu==Menu::Timer && pick==2 ? encodeTimer(timerInput) : empty;
            if (input!=empty && mark.count+3<=mark.answers.size()) {
                mark.answers[mark.count++]=timerMarker;
                mark.answers[mark.count++]=u8(input);
                mark.answers[mark.count++]=u8(input>>8);
            } else {
                mark.answers[mark.count++] = u8(pick);
            }
            choices.clear();
            // A completed thread has crossed every scripted TIPS
            // threshold. This also applies during a bookmark replay.
            if (menu==Menu::Forum && target<book->threads.size()) {
                auto it=book->forumTips.find(flag?flag:target);
                if (it!=book->forumTips.end())
                    for (auto [row,id]:it->second)
                        if (row<book->threads[target].size()) unlocked.insert(id);
            }
            if (menu == Menu::Letter && pick == 0) {
                inspectMail(target);
                return ask(Menu::Reply, target);
            }
            if (menu == Menu::Reply)
                reply(pick);
            if (menu == Menu::Timer) {
                if (pick!=2) timerInput = pick ? "#120" : "120#";
                if (!pick)
                    pc = target;
                else {
                    if (pick == 2)
                        pc = flag;
                    if (++mistakes >= 10)
                        awards |= u64(1) << 47;
                }
            }
            if (menu == Menu::Phone && flag == 47 && !accepted)
                awards |= u64(1) << 30;
            if (menu == Menu::Phone && accepted) {
                pc = target;
                if (flag >= 54)
                    selectContact(flag,u32(result));
                if (flag == 46 || flag == 47)
                    answerSignal(flag);
            }
            menu = Menu::None;
        }
        while (chapter) {
            if (pc >= chapter->cues.size()) {
                u32 dest =
                    chapter->mail != Phone::none && phone.has(chapter->mail, chapter->condition)
                        ? chapter->alternate
                        : next;
                if (!enter(dest))
                    return false;
                continue;
            }
            auto cue = chapter->cues[pc++];
            auto [op, a, b] = cue;
            switch (op) {
            case Op::Say:
                currentLine = a;
                if (script == 184 && a == 14 && videoLayer == 6)
                    videoLayer = empty;
                text = chapter->lines[a];
                if (b) {
                    voice = b;
                    scene.voice = "voice/" + to_string(b);
                    if (auto it = book->voices.find(b); it != book->voices.end())
                        speaker = it->second;
                }
                compose();
                checkpoint();
                backlog.push_back({script, currentLine, voice, mark.page, mark.count});
                if (backlog.size() > 200)
                    backlog.pop_front();
                return true;
            case Op::Phone:
                return ask(Menu::Phone, a, b);
            case Op::Tip:
                if (a < book->tips.size() && unlocked.insert(a).second) {
                    latestTip = a;
                    pageTips.push_back(a);
                }
                break;
            case Op::Forum:
                if (a < book->threads.size())
                    boards.insert(a);
                if (a < book->threads.size())
                    return ask(Menu::Forum, a, b);
                break;
            case Op::Timer:
                return ask(Menu::Timer, a, b);
            case Op::Retry:
                pc = a;
                break;
            case Op::Jump:
                pc = a;
                break;
            case Op::Route:
                if (!enter(a))
                    return false;
                break;
            case Op::MailCase:
                if (handset.letter==b) pc=a;
                break;
            case Op::MailVisit:
                mailVisits|=a;
                break;
            case Op::MailVisited:
                if (b ? !(mailVisits & b) : mailVisits==7) pc=a;
                break;
            case Op::MailRepeat:
                if (!(mailVisits & b)) pc=a;
                break;
            case Op::MailTest:
                if (phone.has(b / 16, b & 7) != bool(b & 8))
                    pc = a;
                break;
            case Op::Date:
                date = a;
                break;
            case Op::MailWork:
                if (a == 1420) {
                    phone.delay = b;
                    if (!b && deliver())
                        return true;
                }
                if (a == 1421) {
                    if (phone.contact < 5 && phone.contact != b && deliver()) {
                        --pc;
                        return true;
                    }
                    phone.contact = b;
                }
                if (a == 1422)
                    phone.current = b==UINT32_MAX ? min(phone.draft+1,Phone::none) : b;
                if (a == 1423)
                    phone.caller = b;
                if (a == 6807)
                    handset.letter=b<book->mail.size()?b:Phone::none;
                if (a == 6813)
                    handset.row=0;
                if (a == 6817)
                    handset.draft = phone.draft = b<book->mail.size()?b:Phone::none;
                break;
            case Op::MailFlag:
                phone.set(a, b & 7, !(b & 8));
                if (!b)
                    phone.last = a;
                break;
            case Op::Expire:
                available = Phone::none;
                break;
            case Op::Address:
                if (a<13) {
                    if (b) phone.registered|=1u<<a;
                    else phone.registered&=~(1u<<a);
                }
                break;
            case Op::Dial:
                phone.numbers[b - 20] = a;
                break;
            case Op::ContactCase:
                if (phone.selected == b)
                    pc = a;
                break;
            case Op::Macro:
                if (macro(a))
                    return true;
                break;
            case Op::Movie:
                if ((b == 5 || b == 13) && (a == 6 || a == 9 || a == 23 || a == 28)) {
                    if (!book->film(a).empty()) {
                        videoLayer = a;
                        ++legacyMovies;
                    }
                    break;
                }
                if (movie(a))
                    return true;
                break;
            case Op::MovieLayer:
                videoLayer = book->film(a).empty() ? empty : a;
                break;
            case Op::Illustration:
                if (a < illustrations.size())
                    illustrations[a] = 1;
                break;
            case Op::Award:
                if (a <= 18)
                    awards |= u64(1) << a;
                break;
            default:
                apply(cue);
                break;
            }
        }
        return false;
    }
    template <class Record> bool restore(const Book &source, const string &, const Record &saved) {
        if (!saved.page || saved.page > source.messages + saved.answers.size() * 16 + 128 ||
            saved.count > saved.answers.size())
            return false;
        *this = {};
        if constexpr (is_same_v<Record, StoryMark>) {
            legacyMail = saved.page > 1 && !(saved.line & StoryMark::currentMail);
            if (!legacyMail) {
                mark.line=saved.line&StoryMark::seedMask;
                mailRandom.seed(mark.line>>14);
                keyRandom.seed((mark.line>>14)+1u);
            }
        } else
            legacyMail = saved.page > 1;
        book = &source;
        if (!enter(book->initial))
            return false;
        u32 extra = 0, priorMovies = 0;
        for (;;) {
            // Version 2 skipped the four 1023..1026 forum pages. Supply
            // their return choices without consuming the old answer stream.
            if constexpr (is_same_v<Record, Bookmark>) {
                if (menu == Menu::Forum && flag >= 1023 && flag <= 1026) {
                    ++extra;
                    if (!step(0))
                        return false;
                    continue;
                }
            }
            u32 index = mark.count - extra, page = mark.page - extra;
            if constexpr (is_same_v<Record, Bookmark>) {
                page += legacyMovies;
                // A v2 save made during a blocking effect resumes on its
                // first interactive frame, instead of a no-longer-existent page.
                if (page > saved.page && page - saved.page <= legacyMovies - priorMovies)
                    return index == saved.count;
                priorMovies = legacyMovies;
            }
            if (index > saved.count || page > saved.page)
                return false;
            if (index < saved.count && (saved.answers[index] >= lateMarker ||
                                        saved.answers[index] == sendMarker)) {
                if (index + 5 > saved.count)
                    return false;
                auto pos = &saved.answers[index + 1];
                if (le16(pos) < page)
                    return false;
                if (le16(pos) == page) {
                    u32 id = le16(pos + 2);
                    if (saved.answers[index] == sendMarker) {
                        if (index + 6 > saved.count || !browseMail(id) ||
                            !sendMail(saved.answers[index + 5]))
                            return false;
                        leaveMail();
                    } else if (saved.answers[index]==lateMarker) {
                        if (id == lateCall || id == lateMessage) {
                            if (!answerLate(id == lateCall ? 47 : 46)) return false;
                        } else if (id==repeatCall ? !repeatDial() : !dialLate(54+(id>>15),id&0x7fff))
                            return false;
                    } else if (saved.answers[index] == readMarker ? !readInbox(id) : !reopen(id))
                        return false;
                    continue;
                }
            }
            if (page == saved.page) {
                if (saved.page > 1) {
                    // A saved line resumes after all preceding stage directions.
                    restoredPage=true;
                    bool chapterSave=false;
                    if constexpr (is_same_v<Record, StoryMark>)
                        chapterSave=(saved.line&StoryMark::chapterOpening) && card.active();
                    lensTicks = 0;
                    if (!chapterSave) {
                        transition = {};
                        card = {};
                        holds.clear();
                    } else {
                        // QUICKLOAD starts on the fully visible chapter plate.
                        card.rise=0;
                    }
                    changed.fill(false);
                    effectCues.clear();
                    mailArrived = false;
                }
                return index == saved.count;
            }
            int pick = -1;
            if (!choices.empty()) {
                if (index >= saved.count)
                    return false;
                pick = saved.answers[index];
                if (pick==timerMarker) {
                    if (menu!=Menu::Timer || index+3>saved.count ||
                        !decodeTimer(le16(&saved.answers[index+1]))) return false;
                    pick=2;
                }
            }
            if (!step(pick))
                return false;
        }
    }
};
} // namespace ocha::mages
