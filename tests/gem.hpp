#pragma once
#include "frame_json.hpp"
// Original, small SQLite 3 databases. Each table gets a rowid leaf page.
// The tests also cover multi-page trees from the publisher's scene database
// in gem_original.cpp.
namespace native_scenarios::gem_fixture {
inline string big(unsigned value) {
    auto s = little(value);
    reverse(s.begin(), s.end());
    return s;
}
inline string var(unsigned value) {
    string s(1, char(value & 127));
    while (value >= 128) {
        value >>= 7;
        s.insert(s.begin(), char(128 | (value & 127)));
    }
    return s;
}
struct Cell {
    unsigned type = 0;
    string bytes;
    Cell() = default;
    Cell(int i) : type(4), bytes(big(unsigned(i))) {}
    Cell(string s, bool blob = false)
        : type(12 + unsigned(!blob) + 2 * unsigned(s.size())), bytes(std::move(s)) {}
    Cell(const char *s) : Cell(string(s)) {}
};
using Row = vector<Cell>;
using Rows = vector<Row>;
struct Fixture {
    vector<pair<string, Rows>> tables;
    void add(const string &name, Rows rows) { tables.emplace_back(name, std::move(rows)); }
    static constexpr int n = 4096;
    static void page(string &db, int id, const Rows &data) {
        auto p = (id - 1) * n, head = p + (id == 1 ? 100 : 0), end = p + n;
        auto word = [&](int at, int x) {
            db[at] = char(x >> 8);
            db[at + 1] = char(x);
        };
        db[head] = 13;
        word(head + 3, int(data.size()));
        int row = 0;
        for (auto &cells : data) {
            string h, b;
            for (auto &item : cells) {
                h += var(item.type);
                b += item.bytes;
            }
            assert(h.size() < 126);
            auto record = var(unsigned(h.size() + 1)) + h + b;
            auto leaf = var(unsigned(record.size())) + var(row + 1) + record;
            end -= int(leaf.size());
            db.replace(end, leaf.size(), leaf);
            word(head + 8 + row * 2, end - p);
            ++row;
        }
        assert(end > head + 8 + 2 * row);
        word(head + 5, end - p);
    }
    string assemble() {
        string db((tables.size() + 1) * n, 0);
        db.replace(0, 15, "SQLite format 3");
        db[16] = 16;
        db[18] = db[19] = 1;
        db[21] = 64;
        db[22] = db[23] = 32;
        db.replace(24, 4, big(1));
        db.replace(28, 4, big(unsigned(tables.size() + 1)));
        db.replace(40, 4, big(1));
        db.replace(44, 4, big(4));
        db.replace(56, 4, big(1));
        db.replace(92, 4, big(1));
        db.replace(96, 4, big(3045000));
        int id = 2;
        Rows schema;
        for (const auto &[decl, rows] : tables) {
            auto name = decl.substr(0, decl.find('('));
            schema.push_back({"table", name, name, id, "CREATE TABLE " + decl});
            page(db, id++, rows);
        }
        page(db, 1, schema);
        return db;
    }
};
inline string playData(int issue) {
    Fixture db;
    db.add("AtomTable(atom INTEGER PRIMARY KEY,name)", {{{}, ""},
                                                        {{}, "\x91\xd2\x82\xbf"},
                                                        {{}, "\x8d\x58\x90\x56"},
                                                        {{}, "\x8d\xc4\x90\xb6"},
                                                        {{}, "kite"},
                                                        {{}, "\x88\xca\x92\x75"},
                                                        {{}, "\x95\x73\x93\xa7\x96\xbe\x93\x78"},
                                                        {{}, "Future"},
                                                        {{}, "\x83\x8c\x83\x43\x83\x84"},
                                                        {{}, "\x95\x60\x89\xe6"},
                                                        {{}, "\x95\x5c\x8e\xa6"},
                                                        {{}, "\x83\x8c\x83\x43\x83\x84\x83\x82\x81\x5b\x83\x68"},
                                                        {{}, "\x83\x43\x83\x78\x83\x93\x83\x67"},
                                                        {{}, "\x83\x4a\x83\x81\x83\x89"},
                                                        {{}, "\x83\x4a\x83\x81\x83\x89\x91\xd2\x82\xbf"},
                                                        {{}, "\x8a\x67\x91\xe5"},
                                                        {{}, "\x83\x8c\x83\x43\x83\x84\x8d\xed\x8f\x9c"}});
    db.add("scene(sceneid INTEGER PRIMARY KEY,number,title,memo,prevNo)",
           {{{}, 3, "West", {}, {}},
            {{}, 1, "Start", {}, {}},
            {{}, issue == 8 ? 1 : 2, "East", {}, {}},
            {{}, 4, "Exit", {}, {}}});
    auto cmd = [](int object, int method, const vector<string> &args) {
        string out = char(64) + big(object) + char(128 + args.size()) + big(method);
        for (auto &arg : args)
            out += arg;
        return out + ' ';
    };
    auto s = [](string t) { return char(3) + t + char(0); };
    auto num = [](int v) { return char(2) + big(v); };
    auto call = cmd(1, -1, {s("floor")}) + cmd(1, -1, {s("kite")}) +
                cmd(5, 6, {num(1), num(2), num(40)}) + cmd(5, 7, {num(75), num(40)}) +
                cmd(1, 3, {num(1), num(80)}) + cmd(1, 4, {s("gong")});
    auto cut = cmd(1, 2, {num(50)});
    if(issue>=32){
        string nil(1,char(0)),off=string(1,char(1))+char(0);
        call=cmd(1,9,{s("kite"),num(0),num(0),num(issue==43?0:800),num(600),nil,
                      num(issue==37?9:8),off})+
             cmd(5,11,{num(1)})+cmd(5,10,{s(issue==40?"missing":"cloud.bmp")})+
             cmd(5,12,{num(issue==38?8:3)})+cmd(1,13,{s("signal")})+
             cmd(1,14,{num(240),nil,num(issue==41?-1:50)})+
             cmd(1,16,{num(75)})+cmd(1,3,{num(1),num(50)})+cmd(1,4,{s("gong")});
        cut=cmd(1,15,{})+cmd(1,13,{})+cmd(1,17,{s("kite")})+cmd(1,2,{num(50)});
    }
    if (issue == 5)
        call.pop_back();
    if (issue == 6)
        call[5] = char(0x92);
    if (issue == 12)
        call += cmd(1, 99, {});
    if (issue == 13)
        call += cmd(1, 4, {char(3) + string("missing terminator")});
    if (issue == 19)
        call += cmd(1, 3, {num(1), num(-1)});
    string init = issue == 17 ? "unknown();" : R"(gameScene["A"] = true;)";
    if (issue == 26)
        init = "movie(\"missing.mpg\");";
    if(issue>=32)init+=issue==36?" gameScene.setNextSceneNo(99);":
                               issue==42?" gameScene.setNextSceneNo(2x);":
                                         " gameScene.setNextSceneNo(2);";
    Rows lines{{2, 0, 3, init},
               {2, 1, 2, Cell(call, true)},
               {2, 1, 1, issue == 10 ? 77 : 5},
               {2, 2, 2, Cell(cut, true)},
               {2, 3, 6, 3},
               {3, 0, 1, 5},
               {3, 1, 5, 2},
               {1, 0, 1, 5},
               {1, 1, 5, 2},
               {4, 0, 1, 0}};
    if (issue == 14)
        lines[6] = {1, 0, 2, Cell(cmd(1, 8, {}), true)};
    if (issue == 15)
        lines[6] = {1, 0, 99, 5};
    if (issue == 16)
        lines[6] = {1, 0, 2, Cell(cmd(1, -1, {s("absent")}), true)};
    if (issue == 27)
        lines[7] = {1, 1, 5, 99};
    if(issue>=32)lines.push_back({2,issue==35?73:1,0,"note"});
    db.add("line(sceneId,lineNo,type,param)", lines);
    db.add("talk(sceneId,talkId,target,name,flag,waitMul,waitAdd)", {{2, 5, "A", "A", 0, {}, 50},
                                                                     {3, 5, {}, {}, 0, {}, {}},
                                                                     {1, 5, {}, {}, 0, {}, {}},
                                                                     {4, 0, {}, {}, 0, {}, {}}});
    db.add("talkText(sceneId,talkId,phrase,text)", {{2, 5, issue == 11 ? 0 : 1, "way"},
                                                    {2, 5, 0, issue == 18 ? "\\q" : "Rail"},
                                                    {3, 5, 0, "Dawn"},
                                                    {1, 5, 0, "Dusk"},
                                                    {4, 0, 0, "End"}});
    db.add("talkVoice(sceneId,talkId,voiceIdx,startPhrase,endPhrase,volume,len,number,filename)",
           {{2, 5, 0, 0, 1, 100, {}, -1, issue == 21 ? "absent" : "line"}});
    db.add("talkTime(sceneId,talkId,voiceIdx,startPhrase,endPhrase,startTime,dispTime,speed)",
           {{2, 5, issue == 22 ? 1 : 0, 0, 1, 0, 60, -1}});
    db.add("next(sceneId,nextId,nextNo,eval)", {{3, 2, 4, {}}, {1, 2, issue == 9 ? 73 : 4, {}}});
    string yes = R"(return gameScene["A"];)";
    string no = R"(return not gameScene["A"];)";
    db.add("choice(sceneId,choiceId,no,text,nextNo,script,eval)",
           {{2, 3, 1, "East", 2, {}, issue == 23 ? no : yes},
            {2,
             3,
             2,
             "West",
             issue == 7 ? 99 : 3,
             {},
             issue == 24   ? "bad"
             : issue == 23 ? no
                           : yes},
            {2, 3, 3, "Forbidden", 3, {}, no}});
    return db.assemble();
}
inline string settings(int issue=0) {
    Fixture db;
    db.add("VariableTable(name,value)", {{"title", "North Station"}, {"version", issue>=32 && issue!=34 ? 100 : 120}});
    if(issue>=32){
        db.add("LayerInit(name,file,width,height,color,alpha,layerMode,opacity,x,y,offsetMode,level)",
               {{"cell","cloud",800,600,{},{},3,{},{},{},8,{}}});
        db.add("envEvent(name,image,desc,title,disp)",
               {{"signal",issue==39 ? "missing" : "cloud",{},{},{}}});
    }
    db.add("Image(name,width,height,color,alpha)", {{"paper", {}, {}, 0xa0a0a0, {}}});
    db.add("envLayer(name,mode,grp,image,type,opacity,x,y,offsetMode,level,levelOffset,lock,"
           "description,title,disp)",
           {{"floor", 1, {}, "paper", 0, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}},
            {"kite", 1, {}, "cloud", 0, 100, 2, 2, 0, 4, 0, {}, {}, {}, {}}});
    db.add("soundMode(mode,folder,skipLevel,playMode,volume,name)",
           {{2, "se", 0, 1, 255, "effect"}, {9999, "voice", 0, 1, 255, "voice"}});
    db.add("envSound(name,intro,loop,mode,loopMode,description,title,disp)",
           {{"gong", "kick", {}, 2, 0, {}, {}, {}}});
    return db.assemble();
}
} // namespace native_scenarios::gem_fixture
namespace native_scenarios {
static void playGem(ocha::Engine &host, const fs::path &root) {
    using namespace gem_fixture;
    for (int i = 0; i < 44; ++i) {
        Game game(host, root / to_string(i));
        auto scene = playData(i), systemDb = settings(i);
        if (i == 1)
            game.add("patch.ax2", "AXRe" + string(20, 'x'));
        if (i == 2)
            game.add("voice.axa", "AXRe" + string(20, 'x'));
        if (i == 4)
            scene.pop_back();
        if (i == 28)
            scene[100] = 2;
        if (i == 29)
            scene[108] = char(254);
        if (i == 30)
            scene.replace(28, 4, big(20));
        if (i == 31)
            systemDb[16] = 1;
        if(i>=32){
            game.add("scene.db",scene);
            game.add("system.db",systemDb);
            if(i==33)game.add("scene.db6",scene);
        }else{
            if(i!=3)game.add("system.db3",systemDb);
            game.add("scene.db6",scene);
        }
        if (i != 20)
            game.add("cg/cloud.bmp", bitmap(false));
        if (i == 25)
            game.add("cg/cloud.png", bitmap(true));
        game.add("se/kick.wav", wave());
        game.add("voice/line.wav", wave());
        bool supported=i<3 || i==32;
        game.check("gem",supported);
        if (!supported)
            continue;
        game.expect("Enter", "Railway");
        auto menu = game.key("Enter");
        if(i==32){
            // The classic fixture has a separate camera wait before the cut.
            assert(menu.find("East")==string::npos);
            menu=game.frame(.1f);
        }
        assert(menu.find("East") != string::npos && menu.find("West") != string::npos &&
               menu.find("Forbidden") == string::npos);
        game.key("F5");
        game.key("ArrowDown");
        game.expect("Enter", "Dusk");
        game.expect("Enter", "End");
        game.expect("F9", "East");
        game.expect("Enter", "Dawn");
        game.expect("Enter", "End");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
    cout << "PASS GEM page tables, atom commands, phrase ordering, voice, choice and save replay"
         << endl;
}
} // namespace native_scenarios
