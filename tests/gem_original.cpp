// Use either an update directory or the original v1.00 trial with --trial.
// Verify database playback only up to the first unavailable resource.
#include "../plugins/gem/src/player.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace gem;
    bool trial=argc==3 && string_view(argv[2])=="--trial";
    assert(argc==2 || trial);
    auto input = string(argv[1]) + (trial ? "/scene.db" : "/scene.db6");
    Database db;
    assert(db.open(Entry{input, 0, u32(fileSize(input))}.read()));
    Database systemDb;
    auto cfg = string(argv[1]) + (trial ? "/system.db" : "/system.db3");
    assert(systemDb.open(Entry{cfg, 0, u32(fileSize(cfg))}.read()));
    Settings settings;
    if (!settings.loadSettings(systemDb)) {
        cerr << systemDb.error << " record " << systemDb.count << endl;
        return 3;
    }
    if(trial)
        assert(settings.version==100 && settings.locations.size()==46 &&
               settings.layers.size()==6 && settings.sounds.size()==64 && settings.faces.size()==321);
    else assert(settings.version == 120 && settings.locations.size() == 65 &&
           settings.layers.size() == 171 && settings.sounds.size() == 146 &&
           settings.faces.size() == 327);
    Story story;
    if (!story.loadStory(db)) {
        cerr << story.error << " count " << db.count << ", calls " << story.calls << endl;
        return 1;
    }
    if(trial){
        assert(story.lines==2925 && story.annotations==174 && story.calls==8653 &&
               story.chapters.size()==21 && story.atoms.size()==106);
        assert(story.phrases==4310 && story.detached==0);
    }else{
    assert(story.lines == 41262 && story.calls == 105173 && story.chapters.size() == 364 &&
           story.atoms.size() == 405);
    assert(story.phrases == 50137 && story.detached == 12);
    }
    size_t glyphs = 0, rubies = 0, tests = 0;
    for (auto &[id, c] : story.chapters) {
        for (auto &[key, t] : c.talks) {
            Text text;
            for (auto &[no, phrase] : t.phrases)
                if (phrase.text && !text.append(*phrase.text, -1, -1, -1)) {
                    cerr << "invalid text " << id << " " << key << " " << no << endl;
                    return 4;
                }
            assert(text.at(text.end) == text.plain.size());
            glyphs += text.visible.size();
            rubies += text.ruby.size();
        }
        Flags flags;
        auto evaluate = [&](const Link &l) {
            bool ok = false;
            assert(flags.test(l.condition, ok));
            tests += !l.condition.empty();
        };
        for (auto &[key, l] : c.transfers)
            evaluate(l);
        for (auto &[key, opts] : c.selections)
            for (auto &[no, l] : opts)
                evaluate(l);
    }
    if(trial){
        assert(glyphs==30948 && rubies==35 && !tests);
        Game game;
        assert(game.database(cfg,true) && game.database(input,false));
        string path=string(argv[1])+"/ring_op.mpg";
        assert(game.add("ring_op.mpg",path));
        Player player;
        player.begin(game);
        assert(player.step() && player.page==Page::Movie && player.delay==40875 &&
               player.film=="ring_op.mpg");
        Player restored;
        assert(restored.restore(game,"",player.mark) && restored.film==player.film &&
               restored.delay==player.delay);
        unsigned pages=0;
        while(player.step())++pages;
        assert(pages==1 && player.chapter==1 && player.index==3 && !player.ended);
        assert(player.error.starts_with("GEM 缺少图像") && player.ids.size()==1);
        cout<<"PASS GEM movie, timed wait, layer creation and unavailable image rejection"<<endl;
        assert(!Player::verify(game));
        Player control;
        control.begin(game);
        assert(control.jump(14));
        for(auto &line:game.chapters.at(control.chapter).lines)
            if(line.type==3)assert(control.script(line.script));
        assert(control.nextScene==16);
        control.index=game.chapters.at(control.chapter).lines.size();
        control.step();
        assert(control.chapter==game.order.at(16) && control.nextScene==-1);
        assert(!control.script("gameScene.setNextSceneNo(777);"));
    }else assert(glyphs==558297 && rubies==99 && tests==7);
    Presentation shot;
    shot.data=nullptr;
    shot.scene.sprites[1].x=600;
    shot.scene.sprites[1].y=350;
    assert(shot.camera("カメラ",Call{0,-1,{100,50,1000}}));
    assert(shot.camera("拡大",Call{0,-1,{200,1000}}));
    assert(shot.camera("カメラ待ち",Call{}) && shot.delay==1000);
    assert(shot.scene.moving(999) && !shot.scene.moving(1000));
    auto halfway=shot.scene.project(500,800,600).sprites.at(1);
    assert(halfway.x==625 && halfway.y==337.5f && halfway.scale==1.5f);
    shot.now=500;
    shot.prepare();
    assert(shot.camera("カメラ",Call{0,-1,{0,monostate{},500}}));
    auto end=shot.scene.project(500,800,600).sprites.at(1);
    assert(end.x==800 && end.y==300 && end.scale==2);
    assert(!shot.camera("カメラ",Call{0,-1,{0,0,-1}}));
    cout << "GEM glyphs=" << glyphs << " ruby=" << rubies << " conditions=" << tests << endl;
    cout << "PASS GEM original scenes=" << story.chapters.size() << " lines=" << story.lines
         << " calls=" << story.calls << " phrases=" << story.phrases
         << " detached=" << story.detached << endl;
}