#pragma once
#include "frame_json.hpp"
namespace native_scenarios {
static void playSrpg(ocha::Engine &host, const fs::path &root) {
    const string project = "SRPG\1\0\0\1"s + little(1216) + string(64, '\0');
    const string dispatcher = R"js(
        function ScriptCall_Initialize(info) {
            if (typeof root !== "undefined" || order !== "ZA!") throw Error("script order");
        }
        function ScriptCall_Setup() {
            level = 0;
            tile = root.getMaterialManager().createImage("board","light.bmp");
            if(tile.getWidth()!==1 || tile.getHeight()!==1) throw Error("wrong material");
        }
        function ScriptCall_Enter(type, cmd) { return type === 0 && cmd === -1; }
        function ScriptCall_Move(type, cmd) {
            if (root.isInputAction(4)) level++;
            if (root.isInputAction(0)) level--;
            if (root.isMouseAction(1) && root.getMouseX() === 320 && root.getMouseY() === 240)
                level=8;
            return 200;
        }
        function ScriptCall_Draw(type, layer, cmd) {
            var g = root.getGraphicsManager();
            if (!layer) g.fill(0xff0000);
            else {
                g.fillRange(240,160,160,160,level===1 ? 0x0000ff : 0x00ff00,255);
                tile.setAlpha(255);
                tile.drawStretchParts(40,90,80,80,0,0,1,1);
                tile.drawParts(1,2,0,0,1,1);
                tile.draw(0,0);
                g.drawText(25,30,"Stage "+level+" \uD83C\uDF19",-1,0xffffff,255,null);
            }
        }
    )js";
    auto make = [&](string name, string source, bool ready, string file = "Trials.srpgs",
                    string ini = "[RuntimeOrder]\r\n2=base\\a.js\r\n1=base\\z.js\r\n",
                    string plugin = "order+='!';") {
        Game game(host, root / name);
        if (name == "order" || name == "bad-copy") {
            auto backup = project;
            backup.replace(8, 4, little(1214));
            if (name == "bad-copy")
                backup[12] = 1;
            game.add("Trials_ver1214.srpgs", backup);
        }
        if (name == "multi")
            game.add("Another.srpgs", project);
        game.add(file, project);
        game.add("Material/board/light.bmp", bitmap(false));
        game.add("Script/info.ini", ini);
        game.add("Script/base/a.js", "order+='A';");
        game.add("Script/base/z.js", "\xef\xbb\xbfvar order='Z';");
        game.add("Script/executive/executive-scriptcall.js", source);
        game.add("Plugin/main.js", plugin);
        game.add("Other/ignored.js", "throw Error('wrong directory');");
        game.check("srpgstudio", ready,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        return game;
    };
    auto game = make("order", dispatcher, true);
    assert(game.frame(.1f).find("Stage 0") != string::npos);
#ifdef __ANDROID__
    Output output;
    host.setSurface(output.window, 640, 360);
    assert(output.pixel(320, 180) == 0xff00);
    game.frame(.1f);
    assert(output.pixel(140, 100) == 0xff0000);
#endif
    game.expect("Enter", "Stage 1 🌙");
#ifdef __ANDROID__
    assert(output.pixel(320, 180) == 0xff0000);
    host.setSurface(nullptr, 0, 0);
#endif
    OchaEvent lifecycle{};
    lifecycle.type = OCHA_PAUSE;
    host.dispatch(lifecycle);
    game.key("Enter");
    lifecycle.type = OCHA_RESUME;
    host.dispatch(lifecycle);
    game.expect("F5", "Stage 1");
    game.expect("Enter", "Stage 2");
    game.expect("ArrowLeft", "Stage 1");
    OchaEvent touch{};
    touch.type = OCHA_TOUCH;
    touch.device = OCHA_DEV_POINTER;
    touch.phase = OCHA_PHASE_UP;
    touch.x = 640;
    touch.y = 360;
    host.dispatch(touch);
    assert(game.frame(.1f).find("Stage 8") != string::npos);
    game.expect("F9", "Stage 1");
    game.stop();
    game.start();
    game.expect("F9", "Stage 1");
    game.stop();
    game.add("Plugin/revision.js", "order+='';");
    put(game.root / "index.tsv", game.files);
    game.start();
    game.expect("F9", "Stage 0");
    put(game.root / "srpgstudio.save", "truncated");
    game.expect("Enter", "Stage 1");
    game.expect("F9", "Stage 1");
    game.stop();

    // A complete standalone ScriptCall title cycle. Flip a cell and its four
    // neighbours, then restore a mid-game save and finish with a mouse click.
    const string lights = R"js(
        var mask, cursor, steps, tick;
        function cross(n) {
            var v=1<<n;
            return v ^ (n>2 ? v>>3 : 0) ^ (n<6 ? v<<3 : 0) ^
                (n%3 ? v>>1 : 0) ^ (n%3<2 ? v<<1 : 0);
        }
        function ScriptCall_Setup() {
            cursor=0; steps=0; tick=0;
            mask=cross(0)^cross(4)^cross(8);
        }
        function ScriptCall_Enter(type) { return type===0; }
        function ScriptCall_Move() {
            tick=(tick+1)%120;
            if (root.isInputAction(5)) ScriptCall_Setup();
            if (!mask) return 200;
            if(root.isInputAction(0) && cursor%3) cursor--;
            if(root.isInputAction(1) && cursor>=3) cursor-=3;
            if(root.isInputAction(2) && cursor%3<2) cursor++;
            if(root.isInputAction(3) && cursor<6) cursor+=3;
            var flip=root.isInputAction(4);
            if(root.isMouseAction(1)) {
                var x=Math.floor((root.getMouseX()-158)/108);
                var y=Math.floor((root.getMouseY()-84)/108);
                if(x>=0 && x<3 && y>=0 && y<3) {cursor=3*y+x; flip=true;}
            }
            if(flip) {mask^=cross(cursor); steps++;}
            return 200;
        }
        function ScriptCall_Draw(type, layer) {
            var g=root.getGraphicsManager();
            if(layer===0) {g.fill(0x122431);return;}
            function text(x,y,s,c) {g.drawText(x,y,s,-1,c,255,null);}
            text(160,30,"NIGHT LIGHTS",0x87ebd2);
            text(396,30,"Moves  "+steps,0xffdea4);
            g.fillRange(160,60,320,1,0x386171,255);
            for(var i=0;i<9;i++) {
                var x=164+(i%3)*108,y=90+Math.floor(i/3)*108,on=mask&(1<<i);
                if(i===cursor && mask)
                    g.fillRange(x-4,y-4,104,104,0xffffff,255-Math.abs(tick-60)*2);
                g.fillRange(x,y,96,96,on?0xffc260:0x244253,255);
                g.fillRange(x+32,y+32,32,32,on?0xfff0b8:0x34596b,255);
            }
            if(mask) text(158,429,"Turn off all lights.  Tap or use arrows + Enter.",0xe3edf5);
            else text(162,429,"All dark!  Press Esc to play again.",0x87ebd2);
        }
    )js";
    Game puzzle(host, root / "lights");
    puzzle.add("Night Lights.srpgs", project);
    puzzle.add("Script/executive/executive-scriptcall.js", lights);
    puzzle.check("srpgstudio", true);
    puzzle.expect("Enter", "Moves  1");
    puzzle.key("ArrowRight");
    puzzle.key("ArrowDown");
    puzzle.expect("Enter", "Moves  2");
    puzzle.key("F5");
    puzzle.key("ArrowRight");
    puzzle.key("ArrowDown");
    puzzle.expect("Enter", "All dark!");
    puzzle.expect("Escape", "Moves  0");
    puzzle.expect("F9", "Moves  2");
    touch.x = 160 + 1.5f * 428;
    touch.y = 1.5f * 354;
    host.dispatch(touch);
    assert(puzzle.frame(.1f).find("All dark!") != string::npos);
    puzzle.stop();

    make("bad-material",
         dispatcher + "ScriptCall_Setup=function(){root.getMaterialManager().createImage('..','"
                      "light.bmp');};",
         false);
    make("bad-copy", dispatcher, false);
    make("multi", dispatcher, false);
    make("bad-order", dispatcher, false, "game.srpgs", "[RuntimeOrder]\n1=missing.js");
    make("bad-path", dispatcher, false, "game.srpgs", "[RuntimeOrder]\n1=../base/z.js");
    make("syntax", "function ScriptCall_Move(", false);
    make("loop", dispatcher + "while(true){}", false);
    make("missing", dispatcher + "ScriptCall_Draw=undefined;", false);
    make("no-drawing", dispatcher + "ScriptCall_Draw=function(){};", false);
    make("no-enter", dispatcher + "ScriptCall_Enter=function(){return false;};", false);
    make("needs-map",
         dispatcher + "ScriptCall_Setup=function(){root.getCurrentSession().getMapInfo();};",
         false);
    make("fail-move", dispatcher + "ScriptCall_Move=function(){throw Error('invalid move');};",
         false);
    make("no-io", dispatcher + "require('fs');", false);
    make("no-network",
         dispatcher + "ScriptCall_Setup=function(){new ActiveXObject('MSXML2.XMLHTTP');};", false);
    make("no-external-path",
         dispatcher +
             "ScriptCall_Setup=function(){new "
             "ActiveXObject('Scripting.FileSystemObject').OpenTextFile('../note.txt',1);};",
         false);
    make("no-write",
         dispatcher + "ScriptCall_Setup=function(){new "
                      "ActiveXObject('Scripting.FileSystemObject').OpenTextFile('note.txt',2);};",
         false);
    make("bad-cache",
         dispatcher + "ScriptCall_Draw=function(){root.getGraphicsManager().createCacheGraphics("
                      "9999,9999);};",
         false);
    make("no-bytecode", dispatcher + "Duktape.enc('hex',1);", false);
    make("excessive-draw",
         dispatcher + "ScriptCall_Draw=function(){for(var i=0;i<100;i++) "
                      "root.getGraphicsManager().fill(0);};",
         false);
}
} // namespace native_scenarios
