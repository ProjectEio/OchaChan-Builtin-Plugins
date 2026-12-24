// Original format samples, independent of the registration table.
    {"artemis", "voice.pfs", "pf8"s, "", false},
    {"bgi", "data.arc", "BURIKO ARC20"s, "", false},
    {"caramelbox", "voice.bin", "ARC4"s, "", false},
    {"catsystem", "scene.int", "KIF"s, "", false},
    {"cherry", "story.pak", "CHERRY PACK 3.0"s, "", false},
    {"cmvs", "start.cpz", "CPZ6"s, "", false},
    {"ddsystem", "main.dat", "DDP3"s, "", false},
    {"den", "story.dat", "DAF2"s, "", false},
    {"digitalworks", "bg.pac", "PPAC-PAC"s, "", false},
    {"djsystem", "main.dat", "FILECMB-DATA"s, "", false},
    {"e3", "script.cab", "PackDat3"s, "", false},
    {"emon", "script.eme", "RREDATA"s, "", false},
    {"escude", "data.bin", "ACPXPK01"s, "", false},
    {"exhibit", "actor.gyu", "GYU\032"s, "", false},
    {"flyingshine", "story.pd", "FlyingShinePDFile"s, "", false},
    {"gamemaker", "Data.win", "FORM \000\000\000GEN8"s, "", false},
    {"gem", "text.axr", "AXRe"s, "", false},
    {"glib", "main.g", "GML_ARC"s, "", false},
    {"godot", "novel.pck", "GDPC"s, "", false},
    {"brotato", "Brotato.pck", "GDPC\1\0\0\0\3\0\0\0\7\0\0\0"s},
    {"ism", "info.isa", "ISM ARCHIVED"s, "", false},
    {"kirikiri", "data/scenario/first.ks", R"script([image layer=base storage=red.bmp]
Hello[p]
[image layer=base storage=blue.bmp][trans time=500]
Second[p]
[link target=*left]Left[endlink]
[link target=*right]Right[endlink]
[s]
*left
Wrong[p]
*right
Correct[p]
)script", "data/startup.tjs", true},
    {"kscript", "game.kpc", "SCRPACK1"s, "", false},
    {"lambda", "start.dat", "CLS_FILELINK"s, "", false},
    {"livemaker", "game.dat", "vff"s, "", false},
    {"maika", "script.dat", "MIK01"s, "", false},
    {"malie", "data.lib", "LIBP"s, "", false},
    {"nekopack", "story.dat", "NEKOPACK"s, "", false},
    {"nekosdk", "data.pak", "NEKOPACK4A"s, "", false},
    {"nitroplus", "script.npk", "NPK2"s, "", false},
    {"noesis", "data.iga", "IGA0"s, "", false},
    {"onscripter", "0.txt", R"script(*define
game
*start
bg "red.bmp",1
Hello\
bg "blue.bmp",10,500
Second\
select "Left",*left,"Right",*right
*left
Wrong\
*right
Correct\
end
)script", "", true},
    {"qlie", "data0.pack", string(64,'x')+"FilePackVer3.0"+string(14,0), "", false},
    {"reallive", "SEEN.TXT", "scenario"s, "gameexe.ini", false},
    {"renpy", "game/script.rpy", R"script(label start:
    scene red
    "Hello"
    scene blue with dissolve
    "Second"
    menu:
        "Left":
            jump left
        "Right":
            jump right
label left:
    "Wrong"
    return
label right:
    "Correct"
    return
)script", "", true},
    {"rpgmaker", "js/rmmz_core.js", "// MZ"s, "data/System.json", false},
    {"shiinario", "story.war", "WARC 1.7"s, "", false},
    {"shsystem", "voice.hxp", "SHS6"s, "", false},
    {"siglus", "Scene.pck", "scenario"s, "GAMEEXE.DAT", false},
    {"slg", "game.szs", "SZS100__"s, "", false},
    {"softpal", "voice.055", "VAFSH"s, "", false},
    {"stack", "data.gpk", string(64,'x')+"STKFile0PIDX"+"\x40\0\0\0"s+"STKFile0PACKFILE", "", false},
    {"supernekox", "data.gpc", "Gpc7"s, "", false},
    {"system4", "CG.afa", "AFAH"s, "", false},
    {"taskforce", "main.dat", "tskforce"s, "", false},
    {"tyrano", "data/scenario/first.ks", R"script([bg storage="red.bmp"]
Hello[p]
[bg storage="blue.bmp" time=500]
Second[p]
[glink text="Left" target="*left"]
[glink text="Right" target="*right"]
[s]
*left
Wrong[p]
*right
Correct[p]
)script", "tyrano/tyrano.js", true},
    {"vnds", "script/main.scr", R"script(bgload red.bmp
text Hello
bgload blue.bmp 30
text Second
choice Left|Right
if selected == 1
text Wrong
fi
if selected == 2
text Correct
fi
)script", "info.txt", true},
    {"winters", "data.ifp", "IAGS_IFP_01"s, "", false},
    {"wolf", "Data.wolf", "wolf"s, "Game.exe", false},
    {"xuse", "game.xarc", "XARC"s, "", false},
    {"yuris", "ysbin.ypf", "YPF"s, "", false},
    {"webgal","game/scene/start.txt",R"(changeBg:red.bmp -next;
Alice:Hello;
changeBg:blue.bmp -next;
Alice:Second;
choose:Left:left|Right:right;
label:left;
Alice:Wrong;
label:right;
Alice:Correct;
)","config.txt",true},
    {"suika2","txt/init.txt",R"(@bg red.bmp
Hello
@bg file=blue.bmp time=0.5
Second
@choose text1=Left label1=left text2=Right label2=right
:left
Wrong
:right
Correct
)","conf/config.txt",true},
    {"lightvn","Data/Scripts/start0.txt",R"(~bg tile red.bmp
"Hello
~bg tile blue.bmp | .fadein tile 500
"Second
"<click jumpTo left>Left</> <click jumpTo right>Right</>
~bookmark left
"Wrong
~script_fin
~bookmark right
"Correct
)","settings.xml",true},
    {"naninovel","intro.nani",R"(@back red.bmp
Alice: Hello
@back blue.bmp
Alice: Second
@choice "Left" goto:.left
@choice "Right" goto:.right
@stop
# left
Alice: Wrong
@stop
# right
Alice: Correct
@stop
)","",true},
    {"monogatari", "js/script.js", R"script(
monogatari.assets('scenes', { a: 'red.bmp', b: 'blue.bmp', });
monogatari.characters({ p: { name: 'Mina' } });
monogatari.script({
 Start: ['show scene a', 'p Hello', 'call Next', {
  Choice: { bad: {Text:'Left', Do:'jump Bad'}, ok: {Text:'Right', Do:['jump Good']} }
 }],
 Next: ['show scene b with fadeIn', 'Second', 'return'],
 Good: ["Correct", 'end'], Bad: ['Wrong', 'end'],
});)script", "", true},
    {"narrat","book.narrat",R"(main:
  set_screen red.bmp
  "Hello"
  set_screen blue.bmp
  "Second"
  choice:
    "Left":
      jump left
    "Right":
      jump right
left:
  "Wrong"
right:
  "Correct"
)","",true},
    {"tuesdayjs","story.json",R"({"parameters":{"title":"Book"},"start":{"background_image":"red.bmp","dialogs":[{"text":"Hello"},{"background_image":"blue.bmp","text":"Second","choices":[{"text":"Left","go_to":"left"},{"text":"Right","go_to":"right"}]}]},"left":{"dialogs":[{"text":"Wrong"}]},"right":{"dialogs":[{"text":"Correct"}]}})","",true},
    {"twine","book.html",R"(<html><tw-storydata name="Book" startnode="1"><tw-passagedata pid="1" name="Start">Hello&#10;[[Left->Left]]&#10;[[Right->Right]]</tw-passagedata><tw-passagedata pid="2" name="Left">Wrong</tw-passagedata><tw-passagedata pid="3" name="Right">Correct</tw-passagedata></tw-storydata></html>)","",true},
    {"ink","story.json",R"({"inkVersion":21,"root":[["^Hello","\n","ev","str","^Left","/str","/ev",{"*":"0.c-0","flg":20},"ev","str","^Right","/str","/ev",{"*":"0.c-1","flg":20},{"c-0":["\n","^Wrong","\n","end"],"c-1":["\n","^Correct","\n","end"]}]]})","",true},
    {"vnmaker", "data/SUMMARIES.json", R"json({"uid":"SUMMARIES","items":{
 "config":{"items":{"type":"data_record","name":"System"}},
 "intro":{"items":{"type":"vn.scene"}}
}})json", "data/RESOURCES.json", true},
    {"entis_gls","game.noa","Entis\x1a"},
    {"criware","voice.cpk","CPK "},
    {"propeller","main.dat","PAK0"},
    {"pvz","properties/resources.xml","<ResourceManifest/>","properties/LawnStrings.txt"},
    {"pvzfusion","PlantsVsZombiesRH.exe","MZ","PlantsVsZombiesRH_Data/data.unity3d"},
    {"leaf","scene.pak","\x1e\xaf"},
    {"silkys","game.dat","GAMEDAT PAC2"},
    {"activesoft","main.pak","ADPACK32"},
    {"fvp","graph.bin","index","data.bin"},
    {"system3","ADISK.ALD","index","AGAME.ALD"},
    {"liarsoft","files.xfl","LB\x01\0"s},
    {"tanuki","datascn.tac","index","datapic.tac"},
    {"giga","start.gxp","GXP\0"s},
    {"advhd","Rio.arc","index","Chip.arc"},
    {"ai6win","data.arc","index","mes.arc"},
    {"circus","data.pck","index","mes.pck"},
    {"unreal","scene.uasset","\xc1\x83\x2a\x9e"},
    {"source","pak01_dir.vpk","\x34\x12\xaa\x55"},
    {"cryengine","game.cfg","sys_game_folder=Game"},
    {"construct","c2runtime.js","function cr_createRuntime(){}"},
    {"love2d","main.lua","-- main","conf.lua"},
    {"defold","game.project","[project]\ntitle = Book"},
    {"cocos2d","project.json","{\"engine\":\"cocos2d\"}"},
    {"flash","opening.swf","FWS"},
    {"pico8","book.p8","pico-8 cartridge // http://www.pico-8.com"},
    {"tic80","story.tic","-- title: Example"},
    {"pygame","main.py","import pygame\n"},
    {"electron","package.json","{\"dependencies\":{\"electron\":\"*\"}}"},
    {"bitsy","book.bitsy","# BITSY VERSION 8.0"},
    {"gbstudio","game.gbsproj","{\"_resourceType\":\"project\"}"},
    {"srpgstudio","project.srpgs","SRPG Studio"},
    {"bink","intro.bik","BIKi"},
    {"nwjs", "package.json", "{\"name\":\"book\"}", "nw.dll"},
    {"goldsrc", "sample.wad", "WAD3"},
    {"smacker", "intro.smk", "SMK2"},
    {"ai5win", "Ai5Win.exe", "marker", "mes.arc"},
    {"nscripter", "nscr_sec.dat", R"script(*start
bg "red.bmp",1
Hello\
bg "blue.bmp",10,500
Second\
select "Left",*left,"Right",*right
*left
Wrong\
*right
Correct\
end
)script", "", true},
