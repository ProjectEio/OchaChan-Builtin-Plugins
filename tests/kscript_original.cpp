// Optional checks against original KPC files. Never extract story text or images.
#include "../plugins/kscript/src/archive.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace kscript;
    assert(argc == 3);
    for (int version = 1; version <= 2; ++version) {
        Archive a;
        for (auto name : {"script", "image", "data", "bgm", "se", "voice"}) {
            if (version == 1 && string_view(name) == "voice")
                continue;
            assert(a.mount(string(argv[version]) + "/" + name + ".kpc"));
        }
        assert(a.loadScript());
        auto &script = a.script;
        unsigned declarations = 0, cels = 0, animations = 0;
        size_t timeline = 0;
        for (auto &[name, entry] : a.files) {
            if (name.ends_with(".kgp")) {
                if (!a.image(name)) {
                    cerr << a.error << endl;
                    return 2;
                }
                auto &pic = a.images.at(name);
                cels += pic.cells;
                for (unsigned t : {0, 50, 250, 2200, 1234567})
                    assert(pic.cell(t) < pic.cells);
                timeline += pic.timeline.size();
            } else if (name.ends_with(".ksl")) {
                assert(a.mask(name));
            } else if (name.ends_with(".ksa")) {
                Animation animation;
                assert(animation.parse(entry.read()));
                ++animations;
                for (unsigned t : {0, 50, 250, 2200, 1234567})
                    assert(animation.at(t) < animation.sequence.size());
            } else if (name.ends_with(".ogg")) {
                if (!a.sound(name)) {
                    cerr << a.error << endl;
                    return 3;
                }
            }
        }
        for (auto &op : script.code) {
            if (op.op == 8)
                ++declarations;
            if (op.op == 7 && op.args[0][0].symbol == "animplay") {
                auto &id = op.args[1][0];
                assert(id.kind == Tag::Text);
                if (!a.animation(lower(script.texts[id.n]))) {
                    cerr << a.error << endl;
                    return 4;
                }
            }
        }
        assert(declarations == 48 && animations == 48);
        assert(script.code.size() == (version == 1 ? 7126 : 7387));
        assert(script.texts.size() == (version == 1 ? 6785 : 7427));
        assert(a.images.size() == (version == 1 ? 1708 : 1820));
        assert(a.masks.size() == (version == 1 ? 16 : 15));
        assert(a.sounds.size() == (version == 1 ? 109 : 590));
        cout << "PASS KScript trial " << version << " opcodes=" << script.code.size()
             << " atoms=" << script.tokens << " strings=" << script.texts.size()
             << " KGP=" << a.images.size() << " cells=" << cels << " steps=" << timeline
             << " masks=" << a.masks.size() << " animations=" << animations
             << " used=" << a.animations.size() << " sounds=" << a.sounds.size() << endl;
    }
}
