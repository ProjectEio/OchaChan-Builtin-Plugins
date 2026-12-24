// Local format test for a publisher update. It contains scp.cab, no base graphics.
// Measure parsing and actual control flow separately from rendering and playback.
#include "../plugins/e3/src/player.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace e3;
    assert(argc == 2);
    Program game;
    assert(game.mount("scp.cab", argv[1]));
    unsigned scripts = 0, malformed = 0, commands = 0, actions = 0, lines = 0, menus = 0;
    for (auto &[key, f] : game.files) {
        Script s;
        if (!s.parse(key, f.read())) {
            ++malformed;
            assert(!s.error.empty());
            continue;
        }
        ++scripts;
        commands += unsigned(s.code.size());
        actions += unsigned(s.actions.size());
        for (auto &[name, action] : s.actions) {
            Pose state;
            for (int t = 0; t <= action.length; ++t)
                assert(action.sample({}, float(t), state));
        }
        for (auto &c : s.code) {
            lines += c.op == Op::Message && !c.text.empty();
            menus += c.op == Op::Select;
        }
    }
    cout << "E3 scripts=" << scripts << " malformed=" << malformed << " commands=" << commands
         << " movements=" << actions << " messages=" << lines << " selections=" << menus << endl;
    assert(scripts == 159 && malformed == 4 && commands == 61298 && actions == 74 &&
           lines == 21561 && menus == 58);
    Flow f;
    assert(f.begin(game));
    unsigned messages = 0;
    while (!f.waiting) {
        auto c = f.readNext();
        assert(c);
        messages += (c->op == Op::Message && !c->text.empty());
    }
    assert(f.waiting->items.size() == 3);
    set<string> targets;
    for (unsigned i = 0; i < f.waiting->items.size(); ++i) {
        Flow branch = f;
        assert(branch.resume(i));
        for (unsigned j = 0; j < 4000; ++j) {
            auto c = branch.readNext();
            assert(c);
            if (c->op == Op::Message && !c->text.empty()) {
                targets.insert(branch.stack.back().script->path);
                break;
            }
        }
    }
    assert(targets.size() == 3);
    cout << "PASS E3 entry to first choice, messages=" << messages
         << " distinct destinations=" << targets.size() << endl;
    // Explore the complete control-flow graph from AppAccess. No media
    // lookups are skipped in Player. Flow tests only calls and branches.
    using Cursor=vector<pair<string,size_t>>;
    struct Trail{u64 routes=0; unsigned choices=0;};
    map<Cursor,Trail> memo;
    set<pair<string,size_t>> pages, menuSites;
    set<string> units;
    unsigned links=0,operations=0,terminations=0;
    auto visit=[&](auto &&self,Flow vm,unsigned level)->Trail {
        assert(level<=128);
        for(;;){
            assert(++operations<=2000000);
            auto c=vm.readNext();
            if(!c){
                assert(vm.ended && vm.error.empty());
                ++terminations;
                return {1,0};
            }
            auto &frame=vm.stack.back();
            units.insert(frame.script->path);
            if(c->op==Op::Message && !c->text.empty())
                pages.emplace(frame.script->path,c->line);
            if(!vm.waiting)continue;
            menuSites.emplace(frame.script->path,c->line);
            Cursor state;
            for(auto &parent:vm.stack)state.emplace_back(parent.script->path,parent.pc);
            auto [it,fresh]=memo.try_emplace(std::move(state));
            if(!fresh){
                // Revisiting an unfinished state would be an endless loop.
                assert(it->second.routes);
                return it->second;
            }
            Trail sum;
            for(size_t pick=0;pick<c->items.size();++pick){
                Flow path=vm;
                assert(path.resume(pick));
                ++links;
                auto result=self(self,std::move(path),level+1);
                assert(result.routes<=UINT64_MAX-sum.routes);
                sum.routes+=result.routes;
                sum.choices=max(sum.choices,result.choices+1);
            }
            it->second=sum;
            return sum;
        }
    };
    Flow start;
    assert(start.begin(game));
    auto summary=visit(visit,std::move(start),0);
    cout<<"E3 routes="<<summary.routes<<" depth="<<summary.choices<<" commands="<<operations
        <<" scripts="<<units.size()<<" messages="<<pages.size()<<" menus="<<menuSites.size()
        <<" transitions="<<links<<" terminations="<<terminations<<endl;
    assert(summary.routes==25920 && summary.choices==17);
    assert(operations==709325 && units.size()==50 && pages.size()==5387 && menuSites.size()==18);
    assert(memo.size()==1314 && links==2633 && terminations==768);
    assert(!Player::verify(game));
    assert(game.error.find("PNG") != game.error.npos);
    cout << "PASS E3 incomplete update blocked before playback" << endl;
}
