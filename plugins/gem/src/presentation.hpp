#pragma once
#include "assets.hpp"
#include "camera.hpp"
#include "text.hpp"

namespace gem {
struct Cue {
    string key, intro, loop;
    double start = 0;
    int volume = 100;
    u32 event = 0;
    double changed = 0;
    int from = 100, fade = 0;
    bool stopping = false;
    int level(double at) const {
        return fade ? int(from + (volume - from) * clamp((at - changed) / fade, 0., 1.)) : volume;
    }
    void gain(double at, int v, int ms) {
        from = level(at);
        changed = at;
        volume = v;
        fade = ms;
    }
};
struct Presentation {
    Game *data = nullptr;
    Shot scene;
    static constexpr int backSlot=-3,frontSlot=-2,eventSlot=-1;
    map<int,int> modes;
    float width = 800, height = 600;
    array<Cue, 6> audio{};
    unsigned serial = 0;
    string error, location, suffix;
    map<string, int> ids;
    int counter = 0;
    double now = 0;
    int delay = 0;
    bool visible = true;
    bool fail(string s) {
        if (error.empty())
            error = std::move(s);
        return false;
    }
    void prepare() {
        scene.since=now;
        scene.fadeMs = scene.motionMs = scene.shakeMs = delay = 0;
        scene.tracks.clear();
        scene.entrances.clear();
        scene.effect.clear();
        scene.stopEffect = false;
    }
    int slot(const string &name) {
        auto it = ids.find(name);
        if (it != ids.end())
            return it->second;
        return ids[name] = ++counter;
    }
    static void anchor(ocha::playback::Sprite &sprite,int mode,float x,float y){
        sprite.anchorX=(mode%3)*.5f;
        sprite.anchorY=(mode/3)*.5f;
        sprite.x=x;
        sprite.y=y;
    }
    int depth(const char *name,int initial)const{
        auto it=data->depths.find(name);
        return it==data->depths.end()?initial:it->second;
    }
    bool createLayer(const Call &c){
        if(!c.text(0) || c.str(0).empty())return false;
        auto key=c.str(0);
        ocha::playback::Sprite sprite;
        if(c.args.size()==2 && c.text(1)){
            if(!data->picture(c.str(1),sprite.file))return false;
        }else{
            if(c.args.size()!=8 || !c.nil(5) || !c.integer(6) || u32(c.number(6))>8 ||
               !holds_alternative<bool>(c.args[7]) || get<bool>(c.args[7]))return false;
            for(unsigned i=1;i<=4;i++)
                if(!c.nil(i) && !c.integer(i))return false;
            if(abs(int64_t(c.number(1)))>1000000 || abs(int64_t(c.number(2)))>1000000 ||
               c.nil(3)!=c.nil(4) || (!c.nil(3) && (c.number(3)<=0 || c.number(4)<=0 ||
               c.number(3)>16384 || c.number(4)>16384)))return false;
            sprite.width=float(c.number(3));
            sprite.height=float(c.number(4));
            int mode=c.number(6);
            anchor(sprite,mode,c.number(1)+(mode%3)*.5f*width,c.number(2)+(mode/3)*.5f*height);
        }
        sprite.z=depth("event",0);
        int id=slot(key);
        scene.remove(id);
        scene.sprites[id]=std::move(sprite);
        modes.erase(id);
        return true;
    }
    bool eventImage(const Call &c){
        if(c.args.empty()){
            scene.remove(eventSlot);
            return true;
        }
        if(!c.text(0) || c.str(0).empty() || (c.args.size()!=1 && c.args.size()!=4))
            return false;
        ocha::playback::Sprite sprite;
        auto key=c.str(0);
        auto it=data->events.find(key);
        if(!data->picture(it==data->events.end()?key:it->second,sprite.file))return false;
        sprite.z=depth("event",0);
        if(c.args.size()==4){
            if(!c.integer(1) || u32(c.number(1))>8 || !c.integer(2) || !c.integer(3) ||
               abs(int64_t(c.number(2)))>1000000 || abs(int64_t(c.number(3)))>1000000)
                return false;
            anchor(sprite,c.number(1),float(c.number(2)),float(c.number(3)));
        }else anchor(sprite,4,width/2,height/2);
        scene.sprites[eventSlot]=std::move(sprite);
        return true;
    }
    bool camera(const string &op,const Call &c){
        if(op=="カメラ待ち"){
            if(!c.args.empty())return false;
            delay=max(delay,scene.remaining(now));
            return true;
        }
        if(op=="拡大"){
            if(c.args.size()>2 || (!c.nil(0) && !c.integer(0)) ||
               (!c.nil(1) && !c.integer(1)) || u32(c.number(1))>60000 ||
               c.number(0,100)<1 || c.number(0,100)>5000)return false;
            scene.zoom.set(c.number(0,100)/100.f,now,c.number(1));
            return true;
        }
        if(c.args.size()!=3 || (!c.nil(2) && !c.integer(2)) || u32(c.number(2))>60000)
            return false;
        for(unsigned i=0;i<2;++i)
            if(!c.nil(i) && (!c.integer(i) || abs(int64_t(c.number(i)))>1000000))return false;
        if(!c.nil(0))scene.x.set(float(c.number(0)),now,c.number(2));
        if(!c.nil(1))scene.y.set(float(c.number(1)),now,c.number(2));
        return true;
    }
    bool showLayer(const string &key) {
        auto it = data->layers.find(key);
        LayerDef def;
        if (it == data->layers.end())
            def.image = key;
        else
            def = it->second;
        auto color = data->colors.find(def.image);
        if (color != data->colors.end()) {
            scene.setBackground({});
            scene.clearColor = color->second;
            location.clear();
            ids.clear();
            modes.clear();
            return true;
        }
        string file;
        if (!data->picture(def.image, file))
            return false;
        auto &sprite = scene.sprites[slot(key)];
        sprite.file = file;
        sprite.x = float(def.x);
        sprite.y = float(def.y);
        sprite.z = def.z;
        sprite.alpha = clamp(def.alpha / 100.f, 0.f, 1.f);
        sprite.hidden = false;
        if (def.anchor >= 0 && def.anchor < 9) {
            sprite.anchorX = (def.anchor % 3) * .5f;
            sprite.anchorY = (def.anchor / 3) * .5f;
            sprite.x += sprite.anchorX * width;
            sprite.y += sprite.anchorY * height;
        }
        return true;
    }
    bool changeLocation(const string &name) {
        auto it = data->locations.find(name);
        if (it == data->locations.end())
            return false;
        auto &loc = it->second;
        string file;
        if (!data->picture(loc.back + suffix, file))
            return false;
        location = name;
        scene.setBackground({});
        ids.clear();
        modes.clear();
        auto &background=scene.sprites[backSlot];
        background.file=std::move(file);
        background.z=depth("back",INT_MIN+1);
        anchor(background,4,width/2,height/2);
        if(!loc.front.empty()){
            auto &foreground=scene.sprites[frontSlot];
            if(!data->picture(loc.front+suffix,foreground.file))return false;
            foreground.z=depth("fore",1);
            anchor(foreground,4,width/2,height/2);
        }
        return true;
    }
    bool place(string target, const Call &c) {
        const string name = c.str(0);
        if (name.empty())
            return false;
        if (target.empty()) {
            if (c.args.size() != 1)
                return false;
            if (data->times.contains(name)) {
                suffix = data->times.at(name);
                return location.empty() || changeLocation(location);
            }
            if (data->locations.contains(name))
                return changeLocation(name);
            if (data->layers.contains(name) || data->colors.contains(name))
                return showLayer(name);
            return fail("GEM 未识别的场景对象 " + name);
        }
        if (!ids.contains(target) && data->layers.contains(target) && !showLayer(target))
            return false;
        if (!ids.contains(target) && data->layers.contains(name)) {
            if (!showLayer(name) || !ids.contains(name))
                return false;
            int index = ids.at(name);
            ids.erase(name);
            ids[target] = index;
            return true;
        }
        if (!ids.contains(target))
            return fail("GEM 对象还没有可显示的图层 " + target);
        auto id = ids.at(target);
        if (!scene.sprites.contains(id))
            return false;
        auto sprite = scene.sprites.at(id);
        if (!data->positions.contains(name))
            return fail("GEM 未识别的对象动作 " + name);
        auto [axis, value] = data->positions.at(name);
        if (axis == 1)
            sprite.x = width / 2 + value;
        else if (axis == 2)
            sprite.z = value;
        else
            return false;
        int duration = c.number(1);
        if (duration < 0 || duration > 10000)
            return false;
        if (duration)
            return scene.animate(id, sprite, duration, true);
        scene.sprites[id] = sprite;
        return true;
    }
    bool modify(const string &target, const string &method, const Call &c) {
        if (!ids.contains(target) && data->layers.contains(target) && !showLayer(target))
            return false;
        if (!ids.contains(target))
            return false;
        int id = ids.at(target);
        if (!scene.sprites.contains(id))
            return false;
        auto sprite = scene.sprites.at(id);
        int ms = 0;
        if (method == "レイヤモード") {
            if(c.args.size()!=1 || !c.integer(0))return false;
            int mode=c.number(0);
            if(auto it=data->modes.find(mode);it!=data->modes.end()){
                auto &def=it->second;
                sprite.z=def.z;
                if(def.anchor<0 || def.anchor>8)return false;
                anchor(sprite,def.anchor,def.x+(def.anchor%3)*.5f*width,
                       def.y+(def.anchor/3)*.5f*height);
            }else if(data->version==100 && u32(mode)<=5){
                sprite.z=mode==1?depth("back",0)-1:depth("event",0)-(mode<=2);
            }else return false;
            modes[id]=mode;
        } else if (method == "表示") {
            if (c.args.size() > 1 || (!c.args.empty() && !c.integer(0)))
                return false;
            sprite.hidden = c.number(0, 1) == 0;
        } else if (method == "位置") {
            if (c.args.size() < 2 || c.args.size() > 3 || !c.integer(0) || !c.integer(1) ||
                (!c.nil(2) && !c.integer(2)))
                return false;
            sprite.x = float(c.number(0))+max(0.f,sprite.anchorX)*width;
            sprite.y = float(c.number(1))+max(0.f,sprite.anchorY)*height;
            ms = c.number(2);
        } else if (method == "最前列")
            sprite.z = INT_MAX - 1;
        else if (method == "最後列")
            sprite.z = INT_MIN + 1;
        else if (method == "消去") {
            scene.remove(id);
            modes.erase(id);
            ids.erase(target);
            return true;
        } else if (method == "処理待ち") {
            delay = max(delay, scene.motionMs);
            return true;
        } else if (method == "描画") {
            if (c.args.size() != 1 || !c.text(0) || !data->picture(c.str(0), sprite.file))
                return false;
        } else if (method == "拡大" || method == "回転" || method == "不透明度" ||
                   method == "レベル") {
            if (c.args.empty() && method == "拡大")
                sprite.scale = 1;
            else {
                if (!c.integer(0) || c.args.size() > 2 || (!c.nil(1) && !c.integer(1)))
                    return false;
                int value = c.number(0);
                if (method == "拡大") {
                    if (value < 0 || value > 5000)
                        return false;
                    sprite.scale = value / 100.f;
                } else if (method == "回転")
                    sprite.rotation = float(value);
                else if (method == "不透明度") {
                    if (value < 0 || value > 100)
                        return false;
                    sprite.alpha = value / 100.f;
                } else
                    sprite.z = value;
                ms = c.number(1);
            }
        } else
            return false;
        if (ms < 0 || ms > 10000)
            return false;
        if (ms)
            return scene.animate(id, sprite, ms, true);
        scene.sprites[id] = sprite;
        return true;
    }
    bool resolveSample(const string &key, Sample &sample) {
        auto it = data->sounds.find(key);
        if (it != data->sounds.end()) {
            sample = it->second;
            return true;
        }
        string folded = lower(key);
        unsigned len = 0;
        for (const auto &[prefix, def] : data->prefixes)
            if (folded.starts_with(prefix) && prefix.size() > len) {
                len = unsigned(prefix.size());
                sample = {key, {}, def.first, def.second};
            }
        return len != 0;
    }
    bool voice(const Talk &t, const Voice &v) {
        if (!v.number && v.filename.empty())
            return true;
        string key = v.filename;
        if (key.empty()) {
            auto it = data->characters.find(t.target);
            if (v.number < 0 || it == data->characters.end() || it->second.empty() ||
                !data->channels.contains(9999))
                return false;
            string prefix = resourceName(data->channels.at(9999) + "/" + it->second);
            for (auto &[file, entry] : data->files) {
                if (!file.starts_with(prefix) ||
                    (!file.ends_with(".wav") && !file.ends_with(".ogg")))
                    continue;
                auto at = prefix.size();
                if (file[at] == '_')
                    ++at;
                int id = 0;
                auto end = file.data() + file.size() - 4;
                if (end <= file.data() + at)
                    continue;
                auto n = from_chars(file.data() + at, end, id);
                if (n.ec == errc() && n.ptr == end && id == v.number) {
                    if (!key.empty())
                        return fail("GEM 语音编号不唯一");
                    key = file.substr(file.rfind('/') + 1);
                }
            }
        }
        string stem;
        if (key.empty())
            return fail("GEM 缺少原始语音编号 " + to_string(v.number));
        if (!data->sound(key, 9999, stem))
            return false;
        audio[1] = {key, stem, {}, now, v.volume, ++serial};
        return true;
    }
    bool play(const Call &c, bool once) {
        if (!c.text(0) || c.args.size() > 3 || (!c.nil(1) && !c.integer(1)) ||
            (!c.nil(2) && !c.integer(2)))
            return false;
        auto name = c.str(0);
        Sample sample;
        if (!resolveSample(name, sample))
            return fail("GEM 没有指定声音 " + name);
        int bus = sample.mode == 1 ? 0 : sample.mode >= 2 && sample.mode <= 5 ? sample.mode : -1;
        if (bus < 0)
            return false;
        string intro, loop;
        if (!data->sound(sample.intro, sample.mode, intro))
            return false;
        if (!once && sample.repeat) {
            if (sample.loop.empty())
                loop = intro;
            else if (!data->sound(sample.loop, sample.mode, loop))
                return false;
        }
        if (c.number(1) < 0 || c.number(1) > 60000 || c.number(2) < 0 || c.number(2) > 1000)
            return false;
        audio[bus] = {name, intro, loop, now, 0, ++serial};
        audio[bus].gain(now, c.number(2, 100), c.number(1));
        return true;
    }

    bool command(const Call &c) {
        auto &target = data->atoms.at(c.target);
        if (c.method < 0)
            return place(target, c);
        const auto &op = data->atoms.at(c.method);
        size_t n = c.args.size();
        if (op == "更新") {
            if (!n || n > 2 || !c.integer(0) || (n == 2 && !c.integer(1)))
                return false;
            if (c.number(0) != 0 && c.number(0) != 1)
                return false;
            if (n == 2 && (c.number(1) < 0 || c.number(1) > 60000))
                return false;
            if (c.number(0))
                scene.fadeMs = max(scene.fadeMs, c.number(1, 1000));
            return true;
        }
        if (!target.empty())
            return modify(target, op, c);
        if(op=="レイヤ")return createLayer(c);
        if(op=="イベント")return eventImage(c);
        if(op=="カメラ" || op=="カメラ待ち" || op=="拡大")return camera(op,c);
        if (op == "待ち") {
            if (!n || n > 2 || !c.integer(0) || c.number(0) < 0 || c.number(0) > 600000 ||
                (n == 2 && c.number(1) != 1))
                return false;
            delay = c.number(0);
            return true;
        }
        if (op == "テキスト隠" || op == "テキスト出" || op == "テキスト消") {
            visible = op == "テキスト出";
            return !n;
        }
        if (op == "消去" || op == "レイヤ消去" || op == "キャラ消去") {
            if (n)
                return false;
            if (op == "消去") {
                scene.setBackground({});
                location.clear();
                ids.clear();
                modes.clear();
            } else {
                for (auto i = ids.begin(); i != ids.end();) {
                    if (op == "レイヤ消去" || data->characters.contains(i->first)) {
                        modes.erase(i->second);
                        scene.remove(i->second);
                        i = ids.erase(i);
                    } else
                        ++i;
                }
            }
            return true;
        }
        if (op == "レイヤ削除") {
            if (n != 1 || !ids.contains(c.str(0)))
                return false;
            modes.erase(ids.at(c.str(0)));
            scene.remove(ids.at(c.str(0)));
            ids.erase(c.str(0));
            return true;
        }
        if (op == "再生" || op == "単再生")
            return play(c, op == "単再生");
        if (op == "音待ち" && n == 1 && c.integer(0)) {
            delay = c.number(0);
            return delay >= 0 && delay <= 600000;
        }
        if (op == "停止" || op == "音量" || op == "音待ち") {
            if (!c.text(0))
                return false;
            for (auto &cue : audio) {
                if (cue.key.empty() || cue.key != c.str(0))
                    continue;
                if (op == "音量") {
                    if (n < 2 || n > 4 || !c.integer(1) || c.number(1) < 0 || c.number(1) > 1000 ||
                        (n >= 3 && !c.integer(2)) || c.number(2) < 0 || c.number(2) > 60000)
                        return false;
                    cue.gain(now, c.number(1), c.number(2));
                    return true;
                }
                if (op == "停止") {
                    if (n > 3 || (n >= 2 && !c.integer(1)) || c.number(1) < 0 ||
                        c.number(1) > 60000)
                        return false;
                    if (!c.number(1))
                        cue = {};
                    else {
                        cue.gain(now, 0, c.number(1));
                        cue.stopping = true;
                    }
                    return true;
                }
                if (n == 2) {
                    if (!c.integer(1))
                        return false;
                    delay = c.number(1);
                } else if (n == 1) {
                    if (!cue.loop.empty() && !cue.stopping)
                        return false;
                    double until = cue.stopping ? cue.changed + cue.fade
                                                : cue.start + data->verifiedSounds.at(cue.intro);
                    delay = int(clamp(ceil(until - now), 0., 3600000.));
                } else
                    return false;
                return delay >= 0 && delay <= 3600000;
            }
            return false;
        }
        return false;
    }
};
} // namespace gem
