#pragma once
#include "layers.hpp"

namespace den {
struct Channel {
    string key;
    unsigned serial = 0;
    int plays = 1, start = 0, repeat = 0;
    Ramp volume = 1;
    bool stop = false;
    void begin(const string &name, int count, unsigned generation) {
        key = name;
        plays = count;
        serial = generation;
        stop = false;
        start = repeat = 0;
    }
    void advance(int ticks) {
        volume.elapse(ticks);
        if (stop && !volume.ticks) {
            key.clear();
            stop = false;
            volume = 1;
        }
    }
};
struct Ruby {
    size_t offset, bytes;
    string reading;
};
struct Player {
    static constexpr float width = 640, height = 480;
    Program *game = nullptr;
    const Unit *unit = nullptr;
    Scene scene;
    Bookmark mark;
    View view;
    vector<Choice> choices;
    string text, error, speaker;
    vector<Ruby> ruby;
    array<int, 4096> vars{};
    array<string, 16> samples{};
    array<Channel, 19> buses{};
    array<int, 2> talk{-1, -1};
    set<int> stamps;
    unsigned serial = 0, row = 0;
    size_t pc = 0;
    string missingVoice;
    bool modeMenu = false;
    bool ended = false, hasText = false, opening = true;
    const Picture *preload = nullptr;
    int delay = 0, half = 12, font = 24, speed = -1;
    uint64_t executed = 0;
    bool fail(string s) {
        if (error.empty())
            error = "DenSDK " + (unit ? unit->entry + " #" + to_string(row) + " " : string{}) +
                    std::move(s);
        return false;
    }
    int duration() const {
        int ticks = view.remaining();
        for (auto &b : buses)
            ticks = max(ticks, b.volume.ticks);
        return ticks;
    }
    bool visible() {
        if (++mark.page > 250000 || text.size() > 8192)
            return fail("页数或文字长度超出上限");
        return true;
    }
    bool passage(const string &s) {
        if (!text.empty())
            text += '\n';
        for (size_t pos = 0; pos < s.size();) {
            auto l = s.find('{', pos);
            text += s.substr(pos, l - pos);
            if (l == s.npos)
                break;
            auto r = s.find('}', l + 1), mid = s.find(' ', l + 1);
            if (r == s.npos || mid >= r || mid == l + 1 || mid + 1 == r || ruby.size() >= 256)
                return false;
            ruby.push_back({text.size(), mid - l - 1, s.substr(mid + 1, r - mid - 1)});
            text += s.substr(l + 1, mid - l - 1);
            pos = r + 1;
        }
        return text.size() <= 8192;
    }
    bool voice(int index, int layer, const string &id) {
        if (id == "-1")
            return true;
        auto path = game->voiceId(id);
        if (digits(id) && id.size() == 8 && !game->catalog.contains("voice/v" + id + ".ogg")) {
            missingVoice = "voice/v" + id + ".ogg";
            return fail("缺少 " + missingVoice);
        }
        if (layer < -1 || layer > 255 || !digits(id) || !game->audio(path))
            return fail("语音无效 " + id);
        buses[index + 1].begin(path, 1, ++serial);
        talk[index] = layer;
        return true;
    }
    bool audio(const Instruction &in) {
        auto &n = in.n;
        int id = n[0], a = n[1];
        if (id < 0 || id > 216000 || a < -1 || a > 216000)
            return false;
        auto &bgm = buses[0];
        switch (in.op) {
        case Op::BGMPlay: {
            auto it = game->music.find(id);
            if (it == game->music.end() || !game->audio(it->second.key))
                return false;
            if (bgm.stop)
                bgm.volume = 1;
            bgm.begin(it->second.key, -1, ++serial);
            bgm.start = it->second.start;
            bgm.repeat = it->second.repeat;
            return true;
        }
        case Op::BGMStop:
            bgm = {};
            bgm.serial = ++serial;
            return true;
        case Op::BGMFade:
            if (a < 0 || a > 100)
                return false;
            bgm.volume.move(a * .01f, id);
            bgm.stop = !a;
            return true;
        case Op::BGMVolume:
            if (id > 100 || a < 0)
                return false;
            bgm.volume.move(id * .01f, a);
            bgm.stop = false;
            return true;
        default:
            break;
        }
        if (id >= int(samples.size()))
            return false;
        auto &chan = buses[id + 3];
        switch (in.op) {
        case Op::SELoad: {
            string key = game->soundId(in.value);
            if (!game->audio(key))
                return false;
            samples[id] = key;
            return true;
        }
        case Op::SEPlay:
            if (!a || a > 100 || samples[id].empty() || (a > 1 && samples[id].ends_with(".ogg")))
                return false;
            if (chan.stop)
                chan.volume = 1;
            chan.begin(samples[id], a, ++serial);
            return true;
        case Op::SEStop:
            chan = {};
            chan.serial = ++serial;
            return true;
        case Op::SEFadeIn:
            if (a < 0)
                return false;
            chan.volume = 0;
            chan.volume.move(1, a);
            chan.stop = false;
            return true;
        case Op::SEFadeOut:
            if (a < 0)
                return false;
            chan.volume.move(0, a);
            chan.stop = true;
            return true;
        default:
            return false;
        }
    }
    size_t unitIndex() const { return size_t(unit - game->units.data()); }
    string unavailable(int pick) const {
        if (modeMenu && unit) {
            auto it = game->unavailable.find({unitIndex(), pick});
            if (it != game->unavailable.end())
                return it->second;
        }
        return {};
    }
    bool step(int answer = -1) {
        if (!game || ended || !error.empty())
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return fail("选择编号越界");
            auto blocked = unavailable(answer);
            if (!blocked.empty())
                return fail(blocked);
            modeMenu = false;
            mark.answers[mark.count++] = u8(answer);
            if (!unit)
                unit = &game->units[answer];
            else
                vars[2] = choices[answer].result;
            choices.clear();
        } else if (answer != -1)
            return fail("当前没有选项");
        if (opening) {
            opening = false;
            if (game->units.empty())
                return fail("无剧本入口");
            if (game->units.size() > 1) {
                for (auto &u : game->units) {
                    auto file = u.entry.substr(u.entry.rfind('/') + 1);
                    choices.push_back({file.substr(0, file.size() - 4), int(choices.size())});
                }
                return visible();
            }
            unit = &game->units.front();
        }
        bool continuing = delay && (!speaker.empty() || !text.empty());
        int passed = delay ? delay : duration();
        view.elapse(passed);
        for (auto &b : buses)
            b.advance(passed);
        delay = 0;
        if (!continuing && !text.empty()) {
            talk = {-1, -1};
            for (int j = 1; j <= 2; ++j) {
                buses[j] = {};
                buses[j].serial = ++serial;
            }
        }
        if (!continuing) {
            text.clear();
            speaker.clear();
            ruby.clear();
        }
        for (int count = 0; count < 100000 && ++executed <= 4000000; ++count) {
            if (!unit || pc >= unit->code.size())
                return fail("缺少 Exit");
            auto &in = unit->code[pc++];
            row = in.row;
            auto &n = in.n;
            switch (in.op) {
            case Op::Label:
            case Op::EndIf:
                break;
            case Op::Jump:
                pc = in.destination;
                break;
            case Op::If:
                if ((vars[n[0]] == n[1]) == bool(n[2]))
                    pc = in.destination;
                break;
            case Op::Calc:
                if (n[0] < 0 || n[0] >= int(vars.size()))
                    return fail("变量越界");
                vars[n[0]] = n[1];
                break;
            case Op::MenuStart:
                choices.clear();
                break;
            case Op::MenuAdd:
                choices.push_back({in.value, n[0]});
                break;
            case Op::MenuEnd:
                if (choices.empty())
                    return fail("空菜单");
                modeMenu = !hasText && mark.page == unsigned(game->units.size() > 1) &&
                           view.layers.empty() && !serial && text.empty();
                if (modeMenu)
                    for (int i = 0; i < int(choices.size()); ++i)
                        if (!unavailable(i).empty())
                            choices[i].label += "  [缺少资源]";
                return visible();
            case Op::Wait:
                if (n[0] < 0 || n[0] > 216000)
                    return fail("等待时间错误");
                if (n[0]) {
                    delay = n[0];
                    return visible();
                }
                break;
            case Op::Name:
                speaker = in.value;
                break;
            case Op::Passage:
                if (!passage(in.value))
                    return fail("正文或注音格式错误");
                break;
            case Op::Voice:
                if (!voice(0, n[0], in.value))
                    return false;
                break;
            case Op::Text:
                for (size_t i = 0; i < in.speakers.size(); i++) {
                    auto &s = in.speakers[i];
                    if (!voice(int(i), s.layer, s.voice) || !passage(s.name + " " + s.text))
                        return fail("多人对话错误");
                }
                break;
            case Op::PW:
                if (text.empty())
                    return fail("无文本的 PW");
                hasText = true;
                return visible();
            case Op::Font:
                if (n[0] < 1 || n[0] > 96 || n[1] < 1 || n[1] > 128)
                    return fail("字号错误");
                half = n[0];
                font = n[1];
                break;
            case Op::TextSpeed:
                if (n[0] < -1 || n[0] > 300)
                    return fail("文字速度错误");
                speed = n[0];
                break;
            case Op::ThreadLoad:
                if (!(preload = game->image(in.value)))
                    return fail("预读图片错误");
                break;
            case Op::ThreadWait:
                if (!preload)
                    return fail("没有待加载图片");
                break;
            case Op::ThreadClear:
                preload = nullptr;
                break;
            case Op::Hanko:
                if (n[0] < 0 || n[0] >= int(vars.size()) - 10)
                    return fail("印章编号错误");
                stamps.insert(n[0]);
                vars[10 + n[0]] = 1;
                break;
            case Op::BGMPlay:
            case Op::BGMStop:
            case Op::BGMVolume:
            case Op::BGMFade:
            case Op::SELoad:
            case Op::SEPlay:
            case Op::SEStop:
            case Op::SEFadeIn:
            case Op::SEFadeOut:
                if (!audio(in))
                    return fail("声音参数或资源无效 " + in.value);
                break;
            case Op::Exit:
                if (!text.empty() || !choices.empty())
                    return fail("未结束的文本或选项");
                ended = true;
                return false;
            default:
                if (!view.command(*game, in))
                    return fail("图层或特效参数错误 " + in.value);
                break;
            }
        }
        return fail("连续指令超过上限");
    }
    bool restore(Program &p, const string &, const Bookmark &saved) {
        if (!saved.valid(250000))
            return false;
        *this = {};
        game = &p;
        return saved.replayChoices(*this);
    }
    static bool checkRoute(Player start, int answer, uint64_t &quota, string &reason) {
        auto &game = *start.game;
        vector<pair<Player, int>> pending;
        pending.emplace_back(std::move(start), answer);
        while (!pending.empty()) {
            auto [vm, pick] = std::move(pending.back());
            pending.pop_back();
            while (!vm.ended) {
                auto before = vm.executed;
                bool next = vm.step(pick);
                if (vm.executed - before > quota)
                    return game.fail("分支校验超过上限");
                quota -= vm.executed - before;
                if (!next) {
                    if (!vm.ended) {
                        if (game.error.empty() && !vm.missingVoice.empty()) {
                            reason = vm.error;
                            return false;
                        }
                        if (game.error.empty())
                            game.error = vm.error;
                        return false;
                    }
                    if (!vm.hasText)
                        return game.fail("没有可显示的剧本内容");
                    break;
                }
                pick = -1;
                if (!vm.choices.empty()) {
                    if (pending.size() + vm.choices.size() > 128)
                        return game.fail("菜单过多");
                    for (size_t i = 1; i < vm.choices.size(); ++i)
                        pending.emplace_back(vm, int(i));
                    pick = 0;
                }
            }
        }
        return true;
    }
    static bool verify(Program &game) {
        game.unavailable.clear();
        uint64_t quota = 4000000;
        for (size_t i = 0; i < game.units.size(); ++i) {
            Player vm;
            vm.game = &game;
            if (!vm.step() || (!vm.unit && !vm.step(int(i))))
                return game.fail("入口错误 " + vm.error);
            bool selectable = vm.modeMenu;
            bool ok = false;
            int n = int(vm.choices.size());
            for (int j = n ? 0 : -1; j < n; ++j) {
                string reason;
                if (checkRoute(vm, j, quota, reason))
                    ok = true;
                else if (selectable && !reason.empty())
                    game.unavailable[{i, j}] = reason;
                else
                    return game.fail(reason.empty() ? "剧本校验失败" : reason);
            }
            if (!ok)
                return game.fail("当前版本的入口均缺少语音");
        }
        return !game.units.empty();
    }
};
} // namespace den
