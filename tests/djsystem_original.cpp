// Read the five unmodified FILECMB archives from the publisher trial.
// Partial data is exercised separately as a negative test below.
#include "../plugins/djsystem/src/sound.hpp"
#include "../plugins/djsystem/src/screen.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace djsystem;
    assert(argc == 2);
    Program data;
    for (auto name : {"BGM.dat", "Img.dat", "Scenario.dat"})
        assert(data.mount(string(argv[1]) + "/" + name));
    assert(data.compileUnits() && !data.link() &&
           data.error.find("缺少资源")!=string::npos);
    size_t missing=0;
    for(auto &[key,graphic]:data.references) if(!data.files.contains(key)){
        assert(!graphic);
        ++missing;
    }
    assert(missing==226);
    data={};
    for(auto name:{"BGM.dat","Img.dat","Scenario.dat","SE.dat","VO.dat"})
        assert(data.mount(string(argv[1])+"/"+name));
    assert(data.load() && verify(data));
    assert(data.files.size()==460 && data.references.size()==351);
    u64 frames=0;
    size_t pcm=0;
    size_t images = 0, audio = 0, commands = 0, units = 0, pages = 0;
    for (const auto &[name, file] : data.files) {
        if (name.ends_with(".spt")) {
            string source;
            assert(data.script(name, source));
            ++units;
            string_view view = source;
            while (!view.empty()) {
                auto end = view.find('\n');
                Fields f;
                assert(f.parse(view.substr(0, end)));
                if (!f.words.empty()) {
                    ++commands;
                    if (f.op == "#msgdisp")
                        ++pages;
                }
                view.remove_prefix(end == view.npos ? view.size() : end + 1);
            }
        } else if (name.ends_with(".mp3") || name.ends_with(".wav")) {
            if (!data.check(name, false)) {
                cerr<<"invalid audio file "<<audio<<endl;
                return 2;
            }
            Track stream;
            assert(stream.open(data, {name, 1, 0, false}, 0));
            double power = 0;
            while (!stream.ended) {
                float samples[1920]{};
                assert(stream.mix(samples, 960, 1.f));
                for (float v : samples)
                    power += v * v;
            }
            assert(power > 1e-9);
            if(stream.clip.bits)++pcm;
            else assert(stream.offset==stream.clip.limit);
            frames+=stream.clip.frames;
            if(stream.clip.frames>96000){
                Track seek,reference;
                assert(seek.open(data,{name,3,0,false},500));
                assert(reference.open(data,{name,3,0,false},0));
                vector<float> lead(48000);
                assert(reference.mix(lead.data(),24000,1));
                float a[128]{},b[128]{};
                assert(seek.mix(a,64,1) && reference.mix(b,64,1));
                for(int i=0;i<128;i++)assert(abs(a[i]-b[i])<0.0001f);
            }
            ++audio;
        } else {
            assert(data.check(name, true));
            ++images;
        }
    }
    assert(units==16 && images==149 && audio==295 && pcm==68 && pages==196);
    assert(frames==98989093 && commands==984 && data.code.size()==907 && data.units==15);
    for (int answer = 0; answer < 2; ++answer) {
        Player vm;
        vm.begin(data);
        Mixer mixer;
        int active=0;
        djsystem::Screen canvas;
        assert(canvas.setup(data));
        unsigned page = 0, choices = 0, delays = 0, voices = 0;
        int before = 0;
        int var = data.slot("urara", Kind::Variable);
        assert(var >= 0);
        while (vm.stop != Stop::End) {
            bool pick = vm.stop == Stop::Choice;
            if (pick) {
                assert(vm.current().options.size() == 2);
                before = vm.values[var];
                ++choices;
                Player restore;
                assert(restore.restore(data, vm.save()));
                assert(restore.pc == vm.pc && restore.stop == Stop::Choice);
            }
            assert(vm.next(pick ? answer : -1));
            if (vm.stop == Stop::Text) {
                ++page;
                voices += vm.sounds.contains(Player::Voice);
            }
            if (vm.stop == Stop::Delay) {
                vm.time = (vm.start + vm.until) * .5;
                ++delays;
            }
            assert(canvas.stage(vm, nullptr, true));
            assert(mixer.sync(vm));
            float out[1920]{};
            mixer.mix(out,960);
            assert(!mixer.failed);
            active+=any_of(begin(out),end(out),[](float v){return v!=0;});
            if(vm.stop==Stop::Text && page%19==3){
                Player restored;
                assert(restored.restore(data,vm.save()));
                assert(restored.pc==vm.pc && restored.text==vm.text && restored.speaker==vm.speaker);
                assert(mixer.sync(restored,true));
                mixer.mix(out,960);
                assert(!mixer.failed);
            }
        }
        assert(vm.scene == 15 && vm.episode == 1 && page == 196 && choices == 1 && voices == 191);
        assert(vm.values[var] == before + answer);
        cout<<"DJSYSTEM route "<<answer+1<<", "<<page<<" pages, "<<delays
            <<" timed commands, "<<voices<<" voice events, active mixer blocks "<<active<<endl;
        assert(delays==197 && active>100);
    }
    cout<<"PASS DJSYSTEM full trial, "<<units<<" units, "<<commands<<" commands, "
        <<images<<" images, "<<audio-pcm<<" MP3, "<<pcm<<" PCM, "<<frames
        <<" sample frames. Partial installation rejected with "<<missing<<" unresolved assets"<<endl;
}
