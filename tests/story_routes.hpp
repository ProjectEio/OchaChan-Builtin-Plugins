#pragma once
#include "../plugins/onscripter/src/script.hpp"
#include "../plugins/nscripter/src/script.hpp"
#include "../plugins/tyrano/src/script.hpp"
#include "../plugins/renpy/src/script.hpp"
#include "../plugins/kirikiri/src/script.hpp"
#include "../plugins/ink/src/script.hpp"
#include "../plugins/webgal/src/script.hpp"
#include "../plugins/naninovel/src/script.hpp"
#include "../plugins/suika2/src/script.hpp"
#include "../plugins/vnds/src/script.hpp"
#include "../plugins/monogatari/src/player.hpp"
#include <cassert>

namespace ocha::playback {
inline void script(Resources &arc, string file, string source) {
    Entry entry{"", 0, u32(source.size())};
    entry.unpack = [source] { return Bytes(source.begin(), source.end()); };
    arc.files.emplace(file, std::move(entry));
}

inline void expressions() {
    using namespace story_extra;
    Variables vars;
    assert(assignVar(vars, "points = (2 + 4) * 3 - 5 % 3"));
    assert(assignVar(vars, "points /= 2"));
    assert(assignVar(vars, "tag = 'A && B' + '!'"));
    assert(evalCondition(vars, "points == 8 and not (points < -3 or false)"));
    assert(evalCondition(vars, "tag == 'A && B!' || false && false"));
    assert(evalCondition(vars, "true || (9 / 0)"));
    assert(!evalCondition(vars, "!!missing"));
    assert(!evalCondition(vars, "1 == 0 || 2 + 3 * 4 != 14"));
    assert(!evalCondition(vars, string(6000, '!') + "1"));
    assert(!assignVar(vars, "points = 4/0") && vars.at("points") == "8");
    assert(!assignVar(vars, "points = (1+2") && vars.at("points") == "8");
    assert(!assignVar(vars, "points = 2; injected = 3"));
    assert(!vars.count("injected"));
}

template<class VM> void taggedRoute() {
    Resources arc;
    script(arc, "first.ks", R"ks([eval exp="f.a=1+2*3"]
[if exp="f.a < 2"]Wrong[elsif exp="f.a == 7"]
[image layer=1 storage=red.bmp left=10 top=20 opacity=128 width=80 height=40]
[move layer=1 path="(110,20,255)(110,120,255)" time=200]
[image layer=2 storage=blue.bmp left=10 top=20]
[move layer=2 left=90 time=50]
Rank [emb exp="f.a"][r]Start[p]
[else]Wrong[endif]
[link cond="false" target=*bad]Blocked[endlink]
[glink text="Leave" target=*bad]
[glink text="Enter" exp="f.a+=1" storage="part.ks" target="*door" x=230 y=120 width=180 height=72]
[s]
*bad
Wrong
)ks");
    script(arc, "part.ks", R"ks(Wrong
*door
[call storage="score.ks" target="*double"]
[if exp="f.a == 16"]
[layopt layer=1 visible=false]
Win[emb exp="f.a"][p]
[else]Wrong[endif]
)ks");
    script(arc, "score.ks", "*double\n[eval exp=\"f.a*=2\"]\nInside[p]\n[return]");
    VM vm;
    assert(vm.start(arc, "first.ks"));
    assert(vm.text == "Rank7\nStart");
    assert(vm.scene.duration() == 400);
    assert(Stage::sample(vm.scene, {}, 1, 100).x == 60);
    assert(Stage::sample(vm.scene, {}, 1, 300).y == 70);
    assert(Stage::sample(vm.scene, {}, 2, 25).x == 50);
    assert(Stage::sample(vm.scene, {}, 2, 100).x == 90);
    assert(vm.step() && vm.choices.size() == 2 && vm.choices[1].x == 230);
    assert(!vm.step(2) && vm.mark.count == 0);
    assert(vm.step(1) && vm.text == "Inside");
    VM saved;
    assert(saved.restore(arc, "first.ks", vm.mark));
    assert(saved.step() && saved.text == "Win16");
    assert(saved.scene.sprites.at(1).hidden && saved.callStack.empty());
    VM other;
    assert(other.start(arc, "first.ks") && other.step() && other.step(0));
    assert(other.text == "Wrong");
}
inline void renpyRoute() {
    Resources arc;
    script(arc, "game/script.rpy", R"rpy(default coins = 1
define m = Character("Guide")
label start:
    call earn
    show actor as player at left zorder 20:
        alpha 0.0 xalign 0.0
        linear 0.5 xalign 0.5 alpha 1.0
        ease 0.5 xalign 1.0
    m "Tokens [coins]"
    menu:
        "Open" if coins == 7 and not locked:
            $ coins -= 3
        "Hidden" if False:
            "Wrong"
        "Leave":
            return
    "Left [coins]"
    return
)rpy");
    script(arc, "game/more.rpy", R"rpy(label earn:
    $ coins += 2 * 3
    return
)rpy");
    script(arc, "game/tl/fr/script.rpy", "label earn:\n    return");
    RenPy vm;
    assert(vm.start(arc, "game/script.rpy") && vm.text == "Guide「Tokens 7」");
    int slot = vm.layer("player");
    auto halfway = Stage::sample(vm.scene, {}, slot, 250);
    assert(vm.scene.duration() == 1000 && halfway.alpha == .5f && halfway.z == 20);
    assert(halfway.x == 320 && halfway.anchorX == .25f);
    assert(vm.step() && vm.choices.size() == 2 && vm.choices[0].label == "Open");
    assert(vm.step(0) && vm.text == "Left 4");
    RenPy saved;
    assert(saved.restore(arc, "game/script.rpy", vm.mark) && saved.vars == vm.vars);
    assert(!saved.step() && saved.ended);
}

template<class VM> void nsRoute() {
    Resources arc;
    script(arc, "0.txt", R"ns(;mode640
*start
mov %0,0:mov $0,"ready"
for %1=1 to 3
add %0,%1
next
if %0=6 & %1=4 gosub *setup
btn 8,10,20,60,30,0,0
btn 23,80,20,60,30,0,0
btnwait %2
if %2=23 goto *win
Wrong\
end
*setup
lsph 7,":a/3,50,2;walk.bmp",100,120,255
vsp 7,1
return
)ns");
    script(arc, "1.txt", R"ns(*win
cell 7,1
amsp 7,20,30,128
Score %0 $0\
selnum %3,"zero","one"
notif %3=0 goto *end
Wrong\
*end
Done\
end
)ns");
    VM vm;
    assert(vm.start(arc, "0.txt") && vm.choices.size() == 2);
    assert(vm.choices[1].x == 160 && vm.choices[1].w == 120);
    auto sp = vm.scene.sprites.at(7);
    assert(!sp.hidden && sp.cells == 3 && sp.file == "walk.bmp");
    assert(sp.frame(0) == 0 && sp.frame(50) == 1 && sp.frame(100) == 2 && sp.frame(150) == 1);
    assert(vm.step(1) && vm.text == "Score 6 ready");
    sp = vm.scene.sprites.at(7);
    assert(sp.x == 20 && sp.y == 30 && sp.frame(100) == 1);
    assert(vm.step() && vm.choices.size() == 2 && vm.step(1) && vm.text == "Done");
    VM saved;
    assert(saved.restore(arc, "0.txt", vm.mark) && saved.text == vm.text && saved.vars == vm.vars);
    auto bad = vm.mark;
    bad.answers[0] = 3;
    assert(!saved.restore(arc, "0.txt", bad));
}
inline void additionalRoutes() {
    Resources arc;
    script(arc, "main.scr", R"src(setvar n = 1
choice First|Second
if selected == 1
if n == 1
text Wrong
fi
else
setvar n += 5
jump other.scr end
fi
)src");
    script(arc, "other.scr", "text Wrong\nlabel end\ntext Total {n}");
    VNDS v;
    assert(v.start(arc, "main.scr") && v.step(1) && v.text == "Total 6");
    script(arc, "init.txt", R"src(@set $0 = 2
@gosub count
@if $0 >= 3 done
Wrong
:count
@set $0 += 1
@return
:done
Score $0
)src");
    Suika2 s;
    assert(s.start(arc, "init.txt") && s.text == "Score 3");
    script(arc, "intro.nani", R"src(@set hp=5
@char hero pos:25,0
@gosub Heal.Start
@choice "Rest" goto:.fail if:hp<10
@choice "Ready {hp}" goto:.done
# fail
Wrong
# done
@if hp == 10
Ready
@else
Wrong
@endif
)src");
    script(arc, "heal.nani", "# Start\n@set hp*=2\n@char hero pos:75,0 time:1\n@return");
    Naninovel n;
    assert(n.start(arc, "intro.nani"));
    assert(n.choices.size() == 1 && n.choices[0].label == "Ready 10");
    assert(Stage::sample(n.scene, {}, n.layer("hero"), 500).x == 640);
    assert(n.step(0) && n.text == "Ready");
    script(arc, "start.txt", R"src(setVar:points=1;
callScene:reward.txt;
:Wrong -when="points < 4";
:Points {points} -when="points >= 4";
)src");
    script(arc, "reward.txt", "setVar:points+=3;\nreturn:;");
    WebGAL web;
    assert(web.start(arc, "start.txt") && web.text == "Points 4");
    script(arc, "quest.ink", R"src(VAR coins = 0
-> hub
=== hub ===
You have {coins}
* [Collect] -> get
+ {coins >= 2} [Pay] -> shop
+ [Exit] -> END
=== get ===
~ coins += 2
-> hub
=== shop ===
Bought
-> END
)src");
    Ink ink;
    assert(ink.start(arc, "quest.ink") && ink.text == "You have 0");
    assert(ink.step() && ink.choices.size() == 2 && ink.step(0) && ink.text == "You have 2");
    assert(ink.step() && ink.choices.size() == 2 && ink.choices[0].label == "Pay");
    Ink saved;
    assert(saved.restore(arc, "quest.ink", ink.mark) && saved.step(0) && saved.text == "Bought");
}
inline void monogatariRoute() {
    Resources arc;
    script(arc, "js/script.js", R"js(
        var characters = {k:{Name:'Kei', Images:{normal:'kei.bmp'}}}
        var scenes = {hall:'hall.bmp'};
        var music = {theme:'intro.ogg'};
        var sound = {bell:'bell.wav'};
        var script = {Start:['scene hall','play music theme loop','show k normal',
          'k First','play sound bell','hide k',
          {Choice: {one:{Text:'Next', Do:'jump Page'}}}],
          Page:['Second','end']};
    )js");
    monogatari::Machine vm;
    assert(vm.restore(arc, "js/script.js", Bookmark{1}));
    assert(vm.text == "Kei「First」" && vm.scene.background == "img/scenes/hall.bmp");
    assert(vm.scene.music == "audio/music/intro");
    assert(vm.scene.sprites.at(1).file == "img/characters/kei.bmp");
    assert(vm.step() && vm.choices.size() == 1 && vm.scene.sprites.empty());
    assert(vm.scene.effect == "audio/sound/bell" && vm.step(0) && vm.text == "Second");
    monogatari::Machine saved;
    assert(saved.restore(arc, "js/script.js", vm.mark) && saved.text == "Second");
    auto reject = [&](Bookmark mark) {
        assert(!monogatari::Machine{}.restore(arc, "js/script.js", mark));
    };
    reject({});
    reject({100001});
    reject({vm.mark.page, 0}); // Missing choice
    reject({vm.mark.page, 2}); // Extra choice
    reject({vm.mark.page, 1, {1}}); // Only index 0 exists
    reject({vm.mark.page, Bookmark::maxAnswers + 1});
    monogatari::Script invalid;
    assert(!invalid.load("var script = {Start: [()=>42]};"));
}
inline void storyRoutes() {
    expressions();
    monogatariRoute();
    taggedRoute<KiriKiri>();
    taggedRoute<Tyrano>();
    renpyRoute();
    nsRoute<NScripter>();
    nsRoute<ONScripter>();
    additionalRoutes();
}
} // namespace ocha::playback
