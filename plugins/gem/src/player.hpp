#pragma once
#include "presentation.hpp"
#include "movie.hpp"
#include <deque>
namespace gem {
enum class Page { Entry, Text, Choice, Wait, Movie, Finish };
struct Player : Presentation {
    ocha::playback::Bookmark mark;
    vector<ocha::playback::Choice> choices;
    vector<const gem::Choice *> options;
    Text layout;
    string text, speaker, film;
    int chapter = 0, nextScene = -1;
    size_t index = 0;
    const Block *block = nullptr;
    size_t instruction = 0;
    bool ended = false, hasText = false;
    Page page = Page::Entry;
    Flags flags;
    struct PhraseTask {
        const Block *block;
        const Talk *talk;
        int phrase;
        string_view words;
        bool wait = false, started = false;
    };
    deque<PhraseTask> pending;
    int autoTime = 0;
    bool jump(int to) {
        auto it = data->order.find(to);
        if (it == data->order.end())
            return fail("GEM 场景编号不存在");
        chapter = it->second;
        nextScene = -1;
        index = 0;
        return true;
    }
    void begin(Game &source) {
        data = &source;
        jump(1);
    }
    bool snapshot(Page kind) {
        page = kind;
        return ++mark.page <= 500000;
    }
    bool finish() {
        ended = true;
        page = Page::Finish;
        return false;
    }
    bool script(string_view lines) {
        while (!lines.empty()) {
            auto pos = lines.find_first_of(";\n");
            string_view command = trim(lines.substr(0, pos));
            lines.remove_prefix(pos == lines.npos ? lines.size() : pos + 1);
            if (command.empty())
                continue;
            if (command.starts_with("gameScene.setShown(") && command.ends_with(")")) {
                auto parts = command.substr(19, command.size() - 20);
                auto comma = parts.find(',');
                if (comma == parts.npos)
                    return false;
                int mode = -1;
                auto arg = trim(parts.substr(0, comma));
                auto r = from_chars(arg.data(), arg.data() + arg.size(), mode);
                string key;
                if (r.ec != errc() || r.ptr != arg.data() + arg.size() || mode < 0 ||
                    !quoted(parts.substr(comma + 1), key))
                    return false;
                flags.engine[to_string(mode) + "/" + key] = true;
            } else if (command.starts_with("gameScene.setNextSceneNo(") && command.ends_with(")")) {
                constexpr string_view prefix = "gameScene.setNextSceneNo(";
                auto value = trim(command.substr(prefix.size(),command.size()-prefix.size()-1));
                if(value.empty())return fail("GEM 缺少下一场景编号");
                int target=-1;
                auto r=from_chars(value.data(),value.data()+value.size(),target);
                if(r.ec!=errc() || r.ptr!=value.data()+value.size() ||
                   target<0 || !data->order.contains(target))
                    return fail("GEM 下一场景编号无效");
                nextScene=target;
            } else if (command == "engine.exec(\"title\")") {
                if (!trim(lines).empty())
                    return false;
                return finish();
            } else if (command.starts_with("movie(") && command.ends_with(")")) {
                if (!trim(lines).empty())
                    return false;
                string file;
                if (!quoted(command.substr(6, command.size() - 7), file))
                    return false;
                film = data->resolve(data->version==100 ? "" : "movie", file, {".mpg", ".mpeg"});
                if (film.empty())
                    return fail("GEM 缺少原始影片 " + file);
                auto it = data->movieTime.find(film);
                if (it == data->movieTime.end()) {
                    Movie m;
                    if (!m.open(data->files.at(film)))
                        return fail("GEM 影片格式不支持 " + file);
                    int ms = m.duration();
                    if (!ms)
                        return fail("GEM 影片损坏 " + file);
                    it = data->movieTime.emplace(film, ms).first;
                }
                delay = it->second;
            } else if (command.starts_with("telop(") && command.ends_with(")")) {
                string name;
                if (!quoted(command.substr(6, command.size() - 7), name) || !showLayer(name))
                    return false;
            } else if (command == "engine.system(\"logo\")") {
                if (!showLayer("logo"))
                    return false;
            } else if (!flags.assign(command))
                return fail("GEM 脚本包含未支持的调用");
        }
        return true;
    }
    bool choose(const map<int, gem::Choice> &list) {
        for (const auto &[id, opt] : list) {
            bool allowed;
            if (!flags.test(opt.condition, allowed))
                return fail("GEM 选项条件无效");
            if (allowed) {
                choices.push_back({opt.text, id});
                options.push_back(&opt);
            }
        }
        if (choices.empty())
            return fail("GEM 当前分支没有有效选项");
        return snapshot(Page::Choice);
    }
    void queue(const Talk &talk) {
        layout = {};
        text.clear();
        visible = true;
        speaker = talk.name.empty() ? talk.target : talk.name;
        if (trim(speaker).empty())
            speaker.clear();
        autoTime = talk.delay;
        for (const auto &[id, phrase] : talk.phrases) {
            string_view line = phrase.text ? string_view(*phrase.text) : string_view();
            const auto *commands = &phrase.commands;
            for (;;) {
                auto cut = line.find("\\k");
                pending.push_back({commands, &talk, id, line.substr(0, cut), cut != line.npos});
                if (cut == line.npos)
                    break;
                line.remove_prefix(cut + 2);
                commands = nullptr;
            }
        }
        if (pending.empty())
            pending.push_back({nullptr, &talk, -1, {}, false});
    }
    bool phrase() {
        auto &item = pending.front();
        auto &t = *item.talk;
        if (item.block && !item.block->empty()) {
            block = item.block;
            instruction = 0;
            item.block = nullptr;
            item.started = true;
            return true;
        }
        if (item.block || item.started || item.phrase < 0) {
            for (auto &[id, v] : t.voices)
                if (v.begin == item.phrase || (v.begin < 0 && item.phrase == 0)) {
                    if (!voice(t, v))
                        return false;
                    if (!audio[1].intro.empty()) {
                        double ms = v.length ? v.length : data->verifiedSounds.at(audio[1].intro);
                        autoTime = max(autoTime, int(min(ms, 3600000.)));
                    }
                }
        }
        double start = -1;
        int duration = -1, speed = -1;
        for (auto &plan : t.times) {
            auto &v = t.voices.at(plan.index);
            int rel = item.phrase - max(v.begin, 0);
            if (rel < plan.begin || rel > plan.end)
                continue;
            if (rel == plan.begin)
                start = plan.start;
            if (plan.duration >= 0)
                duration = plan.duration / (plan.end - plan.begin + 1);
            speed = plan.speed;
        }
        if (!layout.append(item.words, start, duration, speed))
            return fail("GEM 对白排版或速度标记无效");
        bool pause = item.wait;
        pending.pop_front();
        if (pause || pending.empty()) {
            if (layout.plain.empty() && audio[1].intro.empty())
                return fail("GEM 对白既无文字也无语音");
            text = (speaker.empty() ? "" : speaker + "\n") + layout.plain;
            hasText |= !layout.plain.empty();
            if (layout.plain.empty()) {
                delay = max(1, autoTime);
                return snapshot(Page::Wait);
            }
            return snapshot(Page::Text);
        }
        return true;
    }

    bool step(int selection = -1) {
        if (!data || ended || !error.empty())
            return false;
        now += delay;
        film.clear();
        prepare();
        if (page == Page::Choice) {
            if (selection < 0 || size_t(selection) >= options.size() ||
                mark.count >= mark.answers.size())
                return fail("GEM 选项越界");
            mark.answers[mark.count++] = u8(selection);
            auto option = options[selection];
            if (!script(option->script) || !jump(option->number))
                return false;
            choices.clear();
            options.clear();
        } else if (selection != -1)
            return false;
        if (pending.empty()) {
            text.clear();
            speaker.clear();
            layout = {};
            audio[1] = {};
        }
        page = Page::Entry;
        for (unsigned i = 0; i < 100000; ++i) {
            if (delay > 0)
                return snapshot(film.empty() ? Page::Wait : Page::Movie);
            if (block) {
                if (instruction < block->size()) {
                    if (!command((*block)[instruction++]))
                        return fail(data->error.empty()?"GEM 指令或参数尚未支持":data->error);
                    continue;
                }
                block = nullptr;
            }
            if (!pending.empty()) {
                if (!phrase())
                    return false;
                if (page != Page::Entry)
                    return true;
                continue;
            }
            const auto &current = data->chapters.at(chapter);
            if (index >= current.lines.size()) {
                if(nextScene>=0){
                    if(!jump(nextScene))return false;
                    continue;
                }
                auto it = data->order.upper_bound(current.number);
                if (it == data->order.end())
                    return finish();
                if (!jump(it->first))
                    return false;
                continue;
            }
            auto &line = current.lines[index++];
            switch (line.type) {
            case 1:
                queue(current.talks.at(line.arg));
                break;
            case 2:
                block = &line.commands;
                instruction = 0;
                break;
            case 3:
            case 4:
                if (!script(line.script))
                    return false;
                break;
            case 5: {
                auto &link = current.transfers.at(line.arg);
                bool match = false;
                if (!flags.test(link.condition, match))
                    return fail("GEM 跳转条件无法解析");
                if (match && !jump(link.number))
                    return false;
                break;
            }
            case 6:
                return choose(current.selections.at(line.arg));
            default:
                return false;
            }
        }
        return fail("GEM 连续执行超过上限");
    }
    bool restore(Game &g, const string &, const ocha::playback::Bookmark &save) {
        if (!save.page || save.page > 500000 || save.count > save.answers.size())
            return false;
        begin(g);
        while (mark.page < save.page) {
            int pick = -1;
            if (page == Page::Choice) {
                if (mark.count >= save.count)
                    return false;
                pick = save.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == save.count;
    }
    static bool verify(Game &g) {
        vector<vector<u8>> paths(1);
        size_t limit = 1500000;
        while (!paths.empty()) {
            Player vm;
            vm.begin(g);
            auto path = std::move(paths.back());
            paths.pop_back();
            while (!vm.ended) {
                if (!limit--)
                    return g.fail("GEM 分支验证超过上限");
                int selection = -1;
                if (vm.page == Page::Choice) {
                    auto n = vm.mark.count;
                    if (path.size() == n) {
                        if (n >= vm.mark.answers.size() || paths.size() > 4096)
                            return g.fail("GEM 选项过多");
                        path.push_back(0);
                        for (size_t k = 1; k < vm.options.size(); ++k) {
                            paths.push_back(path);
                            paths.back().back() = u8(k);
                        }
                    }
                    selection = path[n];
                }
                if (!vm.step(selection) && !vm.ended)
                    return g.fail(vm.error.empty() ? "GEM 剧本执行失败" : vm.error);
            }
            if (!vm.hasText)
                return g.fail("GEM 入口没有可操作对白");
        }
        return true;
    }
};
} // namespace gem
