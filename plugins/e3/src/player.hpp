#pragma once
#include "flow.hpp"
#include <compare>
#include <tuple>

namespace e3 {
inline unsigned milliseconds(int ticks) { return unsigned(ticks * 1000 + 59) / 60; }
struct Layer {
    Op kind{};
    int n = 0, m = 0;
    string source, shown, to;
    int strips = 0, direction = 0, bus = -1;
    Pose initial, finish;
    const Action *move = nullptr;
    unsigned generation = 0;
    bool loop = false;
    bool animate(const Action &action) {
        initial = finish;
        move = &action;
        return action.sample(initial, float(action.length), finish);
    }
    Pose at(float ticks) const {
        Pose p = finish;
        if (move)
            move->sample(initial, ticks, p);
        return p;
    }
};
struct Player : Flow {
    Bookmark mark;
    Scene scene;
    string text, voice, msgLayer;
    vector<Choice> choices;
    float width = 800, height = 600;
    map<string, const Action *> motions;
    map<string, Layer> layers;
    vector<string> order;
    set<pair<int, int>> cg, scenes;
    bool interfaceOn = true, alert = false, hasText = false;
    const Action *msgMove = nullptr;
    unsigned timer = 0, animation = 0, serial = 0;
    int music = 0, effects = 0;
    bool snapshot() {
        if (++mark.page > 250000)
            return fail("页数超过上限");
        hasText |= !text.empty() && !alert;
        return true;
    }
    bool declare(const Command &c) {
        if (layers.size() >= 64 || layers.contains(c.a))
            return fail("图层重复或超过容量");
        Layer layer;
        layer.kind = c.op;
        layer.n = c.n;
        layer.m = c.m;
        if (c.op == Op::BgmLayer) {
            if (++music > 2)
                return fail("音乐轨超过上限");
            layer.bus = music == 1 ? 0 : 5;
        } else if (c.op == Op::SeLayer) {
            if (++effects > 3)
                return fail("音效轨超过上限");
            layer.bus = effects + 1;
        } else if (c.op == Op::Layer && order.empty()) {
            width = float(c.n);
            height = float(c.m);
            if (width < 8 || height < 8 || width * height > 4194304.f)
                return fail("画布尺寸无效");
        }
        layers.emplace(c.a, std::move(layer));
        order.push_back(c.a);
        return true;
    }
    bool load(const Command &c) {
        auto it = layers.find(c.a);
        if (it == layers.end())
            return fail("装载图层未声明 " + c.a);
        auto &layer = it->second;
        auto kind = layer.kind;
        if (c.op == Op::BgmLoad || c.op == Op::SeLoad) {
            if (kind != (c.op == Op::BgmLoad ? Op::BgmLayer : Op::SeLayer))
                return fail("声音图层类型不符");
            if (!game->audio(c.b))
                return fail(game->error);
        } else {
            if (c.op == Op::TextLayerLoad ? kind != Op::TextLayer
                                          : (kind != Op::Layer && kind != Op::SelectLayer))
                return fail("图片图层类型不符");
            if (!game->image(c.b))
                return fail(game->error);
        }
        layer.source = c.b;
        return true;
    }
    bool draw(const Command &c) {
        auto it = layers.find(c.a);
        if (it == layers.end())
            return fail("绘制图层未声明 " + c.a);
        auto mi = motions.find(c.b);
        if (mi == motions.end())
            return fail("动作未定义 " + c.b);
        auto &a = *mi->second;
        auto &l = it->second;
        if (c.op == Op::Message) {
            if (l.kind != Op::TextLayer || !a.size)
                return fail("文本层或消息动作错误");
            if (!c.c.empty() && !game->audio(c.c))
                return fail(game->error);
            text = c.text;
            voice = c.c;
            msgLayer = c.a;
            msgMove = &a;
            if (!text.empty() && l.shown.empty())
                return fail("文本框尚未绘制");
        } else {
            if (a.size)
                return fail("文本动作被用于普通图层");
            if (c.op == Op::BgmDraw || c.op == Op::SeDraw) {
                if (l.kind != (c.op == Op::BgmDraw ? Op::BgmLayer : Op::SeLayer))
                    return fail("声音图层类型错误");
                if (a.play) {
                    if (l.source.empty())
                        return fail("声音尚未载入");
                    l.shown = l.source;
                    l.generation = ++serial;
                    l.loop = a.play < 0;
                }
                if (a.stop) {
                    l.generation = ++serial;
                    l.shown.clear();
                }
            } else {
                if (c.op == Op::TextDraw ? l.kind != Op::TextLayer
                                         : (l.kind != Op::Layer && l.kind != Op::SelectLayer))
                    return fail("图层类型错误");
                if (a.play || a.stop)
                    return fail("图层引用声音动作");
                if (!c.d.empty()) {
                    auto dest = layers.find(c.d);
                    if (l.kind != Op::Layer || dest == layers.end() ||
                        dest->second.kind != Op::Layer || l.source.empty())
                        return fail("转场图层错误");
                }
                l.shown = l.source;
                l.to = c.d;
                l.strips = c.n;
                l.direction = c.m;
            }
            if (!l.animate(a))
                return fail("运动参数越界");
            if (l.bus < 0 && l.shown.empty() && l.finish.a.value > 0)
                return fail("图像尚未载入 " + c.a);
        }
        animation = max(animation, milliseconds(a.length));
        return true;
    }
    // Cross and Blind draw the incoming image above their destination. When
    // the action ends, it becomes the new base of the destination layer.
    void settle() {
        for (auto &name : order) {
            auto &layer = layers.at(name);
            if (!layer.to.empty()) {
                auto &dest = layers.at(layer.to);
                dest.source = dest.shown = layer.shown;
                dest.finish = layer.finish;
                dest.move = nullptr;
                layer.to.clear();
                layer.shown.clear();
                layer.strips = 0;
            }
            layer.move = nullptr;
        }
        text.clear();
        voice.clear();
        msgLayer.clear();
        msgMove = nullptr;
        timer = animation = 0;
        alert = false;
    }
    bool select(const Command &c) {
        float ratio = min(1280 / width, 720 / height);
        for (auto &option : c.items) {
            auto it = layers.find(option.layer);
            if (it == layers.end() || it->second.kind != Op::SelectLayer ||
                it->second.shown.empty())
                return fail("缺少选择按钮图层");
            auto &l = it->second;
            auto &p = l.finish;
            float w = l.n * p.w.value, h = l.m * p.h.value;
            float x = p.x.value - w * p.alignX * .5f, y = p.y.value - h * p.alignY * .5f;
            if (w <= 0 || h <= 0 || p.a.value <= 0 || x >= width || y >= height || x + w <= 0 ||
                y + h <= 0)
                return fail("选择按钮无法点击");
            choices.push_back({option.caption, int(choices.size()),
                               (1280 - width * ratio) / 2 + x * ratio,
                               (720 - height * ratio) / 2 + y * ratio, w * ratio, h * ratio});
        }
        return snapshot();
    }

    bool step(int answer = -1) {
        if (waiting) {
            if (answer < 0 || size_t(answer) >= choices.size() ||
                mark.count >= mark.answers.size() || !resume(size_t(answer)))
                return fail("选择编号无效");
            mark.answers[mark.count++] = u8(answer);
            choices.clear();
        } else if (answer != -1)
            return fail("不在选择状态");
        settle();
        for (unsigned limit = 0; limit < 100000; ++limit) {
            auto item = readNext();
            if (!item)
                return false;
            auto &c = *item;
            switch (c.op) {
            case Op::Layer:
            case Op::SelectLayer:
            case Op::TextLayer:
            case Op::BgmLayer:
            case Op::SeLayer:
                if (!declare(c))
                    return false;
                break;
            case Op::Motion:
            case Op::MsgMotion: {
                auto &a = stack.back().script->actions.at(c.a);
                if (!motions.emplace(c.a, &a).second)
                    return fail("重复声明动作 " + c.a);
                break;
            }
            case Op::LayerLoad:
            case Op::TextLayerLoad:
            case Op::BgmLoad:
            case Op::SeLoad:
                if (!load(c))
                    return false;
                break;
            case Op::Draw:
            case Op::TextDraw:
            case Op::BgmDraw:
            case Op::SeDraw:
            case Op::Message:
                if (!draw(c))
                    return false;
                break;
            case Op::Select:
                return select(c);
            case Op::Input:
            case Op::Input2:
                timer = c.m * 1000u;
                return snapshot();
            case Op::Moves:
                if (animation) {
                    timer = animation;
                    return snapshot();
                }
                break;
            case Op::Wait:
                if (c.n) {
                    timer = c.n * 1000u;
                    return snapshot();
                }
                break;
            case Op::IfMode:
                interfaceOn = c.n != 0;
                break;
            case Op::CGFlag:
                cg.emplace(c.n, c.m);
                break;
            case Op::SceneFlag:
                scenes.emplace(c.n, c.m);
                break;
            case Op::Alert:
                text = c.text;
                alert = true;
                return snapshot();
            case Op::Reset:
                for (auto &[id, l] : layers) {
                    l.source.clear();
                    l.shown.clear();
                    l.to.clear();
                    l.move = nullptr;
                    l.finish = {};
                    l.generation = ++serial;
                }
                settle();
                interfaceOn = true;
                break;
            case Op::Call:
            case Op::Jump:
            case Op::Title:
            case Op::Exit:
                return fail("控制流状态错误");
            }
        }
        return fail("连续执行次数超过上限");
    }
    bool restore(Program &p, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 250000 || saved.count > saved.answers.size() || !begin(p))
            return false;
        while (mark.page < saved.page) {
            int pick = -1;
            if (waiting) {
                if (mark.count >= saved.count)
                    return false;
                pick = saved.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == saved.count;
    }
    // The next input settles all active motions and clears the dialogue.
    // Validation depends on the script cursors, declared actions and layers,
    // including their final poses and pending transition destinations. Never
    // merge two paths on just a menu label or a script position.
    struct Branch {
        vector<pair<string_view,size_t>> calls;
        vector<pair<string,uintptr_t>> actions;
        vector<tuple<string,Op,int,int,int,string,string,string,Pose>> layers;
        float width,height;
        bool hasText,interfaceOn;
        auto operator<=>(const Branch &)const=default;
        explicit Branch(const Player &vm):width(vm.width),height(vm.height),
            hasText(vm.hasText),interfaceOn(vm.interfaceOn){
            for(const auto &frame:vm.stack)calls.emplace_back(frame.script->path,frame.pc);
            for(const auto &[key,action]:vm.motions)
                actions.emplace_back(key,reinterpret_cast<uintptr_t>(action));
            for(const auto &key:vm.order){
                auto &layer=vm.layers.at(key);
                layers.emplace_back(key,layer.kind,layer.n,layer.m,layer.bus,
                                    layer.source,layer.shown,layer.to,layer.finish);
            }
        }
    };
    static bool verify(Program &game) {
        Player start;
        if (!start.begin(game))
            return false;
        vector<pair<Player, int>> paths;
        paths.emplace_back(std::move(start), -1);
        unsigned limit = 2000000;
        map<Branch,pair<u32,u32>> explored;
        while (!paths.empty()) {
            auto [vm, answer] = std::move(paths.back());
            paths.pop_back();
            while (!vm.ended) {
                if (!limit--)
                    return game.fail("分支校验超过上限");
                if (!vm.step(answer)) {
                    if (!vm.ended) {
                        if (game.error.empty())
                            game.error = vm.error;
                        return false;
                    }
                    if (!vm.hasText)
                        return game.fail("入口没有可显示的游戏文本");
                    break;
                }
                answer = -1;
                if (vm.waiting) {
                    Branch state(vm);
                    auto it=explored.find(state);
                    if(it!=explored.end()){
                        // A visit with more budget cannot cover one with less.
                        // In particular, cycles must still reach the save limit.
                        if(vm.mark.page<=it->second.first && vm.mark.count<=it->second.second)
                            break;
                        if(vm.mark.page>=it->second.first && vm.mark.count>=it->second.second)
                            it->second={vm.mark.page,vm.mark.count};
                    }else if(explored.size()<8192){
                        explored.emplace(std::move(state),pair{vm.mark.page,vm.mark.count});
                    }
                    if (paths.size() + vm.choices.size() > 256)
                        return game.fail("待校验分支超过上限");
                    for (size_t i = 1; i < vm.choices.size(); ++i)
                        paths.emplace_back(vm, int(i));
                    answer = 0;
                }
            }
        }
        return true;
    }
};
} // namespace e3
