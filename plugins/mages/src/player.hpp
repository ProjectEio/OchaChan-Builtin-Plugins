#pragma once
#include "images.hpp"
#include "runtime/reader.hpp"
#include <bit>

namespace ocha::mages {
// Record indices into the original script. Replaying these events restores
// the phone, branches, visual state and log from the same data set.
struct StoryMark {
    u32 page = 0, count = 0;
    array<u8, 2048> answers{};
    u32 chapterId = 0, line = 0;
    // The high bit is outside the 8192-line SC3 limit. Old saves have no
    // version bit and must replay their original sequence of phone prompts.
    static constexpr u32 currentMail = 1u << 31;
};
struct HistoryLine {
    u32 script, line, voice, page, count;
};
struct Player {
    static constexpr int width = 1280, height = 720;
    static constexpr u32 empty = UINT32_MAX;
    struct Actor {
        u32 id = empty, face = 1;
        int x = 640, y = 360;
        float scaleX = 1, scaleY = 1;
        bool visible = false;
    };
    struct Plane {
        u32 id = empty;
        bool visible = false;
        int x = 640, y = 360;
        u32 scale = 1000;
    };
    const Book *book = nullptr;
    const Chapter *chapter = nullptr;
    u32 script = 0, pc = 0, next = 0, date = 0;
    int fadeDuration = -1;
    array<Actor, 4> actors{};
    array<Plane, 8> planes{};
    Scene scene;
    StoryMark mark;
    deque<HistoryLine> backlog;
    string text;
    vector<Choice> choices;
    bool ended = false;
    bool legacyMail = false, unreadLost = false;
    array<u8, 110> illustrations{};
    set<u32> inspected;
    enum class Menu { None, Phone, Letter, Reply, Timer, Forum } menu{};
    Phone phone;
    u32 target = 0, flag = 0, voice = empty, film = empty, currentLine = 0;
    u32 videoLayer = empty, legacyMovies = 0;
    u32 replySlot = Phone::none, available = Phone::none, mistakes = 0, latestTip = empty;
    u64 awards = 0;
    vector<u32> replies;
    string speaker;
    array<string, 4> loops{}, effects{};
    array<bool, 4> changed{};
    set<u32> unlocked, boards;
    bool filmActive() const { return film != empty; }

    bool enter(u32 id) {
        if (chapter)
            awards |= chapter->completion;
        if (!id) {
            ended = true;
            return false;
        }
        auto part = book->story.find(id);
        if (part == book->story.end())
            return false;
        script = id;
        videoLayer = empty;
        chapter = &part->second;
        pc = 0;
        if (auto seed = book->seeds.find(id); seed != book->seeds.end()) {
            phone.pending = seed->second;
            if (id == 84 || (id >= 126 && id <= 168)) {
                static const map<u32, pair<u32, u32>> carry = {{84, {334, 335}},
                                                               {126, {340, 341}},
                                                               {142, {371, 377}},
                                                               {156, {380, 381}},
                                                               {168, {385, 386}}};
                if (auto it = carry.find(id); it != carry.end() && phone.has(it->second.first, 1))
                    phone.pending[0] = it->second.second;
                // MAIN00 labels 0 and 3 have opposite conditions. After
                // flag 334 only Kurisu's chain is scheduled, otherwise Mayuri's.
                if (id < 168 && phone.has(334, 1) == legacyMail)
                    phone.pending[1] = id == 84 ? 443 : id == 126 ? 448 : id == 142 ? 460 : 468;
            }
        }
        phone.contact = Phone::none;
        phone.numbers.fill(UINT32_MAX);
        available = Phone::none;
        next = chapter->next;
        actors = {};
        planes = {};
        scene = {};
        return true;
    }
    static int slot(u32 mask) {
        return has_single_bit(mask) && mask <= 128 ? countr_zero(mask) : -1;
    }
    void compose() {
        string background;
        Plane camera;
        scene.clearColor = 0xff000000;
        for (auto plane : planes) {
            if (!plane.visible || plane.id == empty)
                continue;
            if (plane.id >> 24 == 255) {
                scene.clearColor = plane.id;
                continue;
            }
            auto path = "bg/" + to_string(plane.id);
            if (book->find(path)) {
                background = std::move(path);
                camera = plane;
            }
        }
        auto previous = std::move(scene.sprites);
        scene.motionMs = 0;
        int duration = fadeDuration < 0 ? 230 : fadeDuration;
        scene.fadeMs = scene.background == background ? 0 : duration;
        fadeDuration = -1;
        scene.setBackground(background);
        if (!background.empty() && camera.scale > 1000) {
            Sprite zoom;
            zoom.file = background;
            float scale = float(camera.scale) * .001f;
            zoom.width = width * scale;
            zoom.height = height * scale;
            zoom.x = clamp(width * .5f - camera.x * scale, width - zoom.width, 0.f);
            zoom.y = clamp(height * .5f - camera.y * scale, height - zoom.height, 0.f);
            if (auto it = previous.find(-1); it != previous.end() &&
                                             it->second.file == background &&
                                             (it->second.x != zoom.x || it->second.y != zoom.y ||
                                              it->second.width != zoom.width)) {
                scene.sprites[-1] = it->second;
                scene.animate(-1, zoom, duration, false);
            } else
                scene.sprites[-1] = zoom;
        }
        for (int i = 0; i < 4; ++i) {
            auto &a = actors[i];
            if (!a.visible || a.id == empty)
                continue;
            Sprite sprite;
            sprite.file = "actor/" + to_string(a.id) + "/" + to_string(a.face);
            sprite.width = width;
            sprite.height = height;
            sprite.scaleX = a.scaleX;
            sprite.scaleY = a.scaleY;
            sprite.x = float(a.x) - width * a.scaleX / 2;
            sprite.y = float(a.y) - height * a.scaleY / 2;
            auto old = previous.find(i);
            // A talking mouth is a transient overlay, not a costume change.
            if (old != previous.end() && old->second.file.starts_with(sprite.file + "/"))
                old->second.file = sprite.file;
            if (old != previous.end() && old->second.file == sprite.file &&
                (old->second.x != sprite.x || old->second.y != sprite.y ||
                 old->second.scaleX != sprite.scaleX || old->second.scaleY != sprite.scaleY)) {
                scene.sprites[i] = old->second;
                scene.animate(i, sprite, 200, false);
            } else {
                scene.sprites[i] = sprite;
                if (old == previous.end() || old->second.file != sprite.file)
                    scene.fadeMs = max(scene.fadeMs, 130);
            }
        }
    }
    void apply(Cue cue) {
        const auto [op, a, b] = cue;
        int i = slot(a);
        switch (op) {
        case Op::Background:
            if (i >= 0)
                planes[i] = {b, true};
            break;
        case Op::CopyBackground:
            if (i >= 0 && b < planes.size())
                planes[i] = {planes[b].id, true};
            break;
        case Op::Camera: {
            if (a / 40 >= planes.size())
                break;
            auto &plane = planes[a / 40];
            if (a % 40 == 0 && b <= 1280)
                plane.x = int(b);
            if (a % 40 == 1 && b <= 720)
                plane.y = int(b);
            if (a % 40 == 4 && b <= 4000)
                plane.scale = b ? b : 1000;
            break;
        }
        case Op::Transition: {
            u32 frames = b;
            if ((a >= 495 && a < 503) || (a >= 517 && a < 525))
                frames = 60;
            fadeDuration = frames == empty ? 265 : int(min(frames, 120u) * 1000 / 60);
            if (a >= 495 && a <= 510)
                planes[(a - 495) % 8].visible = true;
            else if (a >= 517 && a <= 532)
                planes[(a - 517) % 8].visible = false;
            else if (a == 431 || a == 436)
                planes[1].visible = a == 431;
            else if (a == 420 || a == 425 || a == 441) {
                u32 from = a == 441 ? 2 : 1;
                swap(planes[from - 1], planes[from]);
                planes[from - 1].visible = true;
                planes[from].visible = false;
            }
            break;
        }
        case Op::Swap:
            if (i >= 0 && slot(b) >= 0) {
                swap(planes[i], planes[slot(b)]);
                swap(planes[i].visible, planes[slot(b)].visible);
            }
            break;
        case Op::Visibility:
            if (a < planes.size())
                planes[a].visible = b;
            if (a >= 10 && a < 14)
                actors[a - 10].visible = b;
            break;
        case Op::LoadActor:
            if (i >= 0 && b < 32768) {
                auto &actor = actors[i % 4];
                if (actor.id != b) {
                    actor.scaleX = actor.scaleY = 1;
                    actor.y = 360;
                }
                actor.visible = true;
                actor.id = b;
                actor.face = 1;
            }
            break;
        case Op::ActorField: {
            auto &actor = actors[a / 40 % 4];
            if (a % 40 == 0 && b <= 1920)
                actor.x = int(b);
            if (a % 40 == 1 && b <= 1440)
                actor.y = int(b);
            if ((a % 40 == 5 || a % 40 == 6) && b >= 100 && b <= 4000)
                (a % 40 == 5 ? actor.scaleX : actor.scaleY) = b / 1000.f;
            if (a % 40 == 12 && b && b < 256)
                actor.face = b;
            break;
        }
        case Op::HideActors:
            for (int j = 0; j < 4; ++j)
                if (a & (1u << j))
                    actors[j].visible = false;
            break;
        case Op::Music:
            scene.music = a == empty ? "" : "bgm/" + to_string(a);
            break;
        case Op::Effect:
            effects[b & 3] = "se/" + to_string(a);
            loops[b & 3] = b & 4 ? effects[b & 3] : "";
            changed[b & 3] = true;
            break;
        case Op::StopEffect:
            loops[a & 3].clear();
            effects[a & 3].clear();
            changed[a & 3] = true;
            break;
        default:
            break;
        }
    }
    bool animateMouth(u32 tick) {
        if (voice == empty || speaker.empty() || tick >= 600 || book->lip.size() < 4 ||
            voice >= (book->lip.size() - 4) / 4)
            return false;
        u32 value = book->mouth(voice, tick);
        bool active = false;
        for (auto &[i, sprite] : scene.sprites) {
            if (i < 0 || i >= 4)
                continue;
            auto &actor = actors[i];
            auto it = book->cast.find(actor.id);
            if (it == book->cast.end() || it->second != speaker)
                continue;
            sprite.file = "actor/" + to_string(actor.id) + "/" + to_string(actor.face);
            if (value)
                sprite.file += "/" + to_string(value);
            active = tick < le16(&book->lip[6 + voice * 4]);
        }
        return active;
    }
    bool movie(u32 id) {
        if (book->film(id).empty())
            return false;
        film = id;
        videoLayer = empty;
        checkpoint();
        return true;
    }
    void checkpoint() {
        ++mark.page;
        mark.chapterId = script;
        mark.line =
            (!text.empty() ? currentLine + 1 : 0) | (legacyMail ? 0 : StoryMark::currentMail);
    }
    bool ask(Menu type, u32 dest, u32 which = 0) {
        target = dest;
        flag = which;
        menu = type;
        if (type == Menu::Forum) {
            choices = {{"返回剧情", 0}};
        } else if (type == Menu::Timer) {
            choices = {{"120#", 0}, {"#120", 1}, {"重试", 2}};
        } else if (type == Menu::Letter) {
            choices = {{"打开来信", 0}, {"暂不回复", 1}};
        } else if (type == Menu::Reply) {
            const auto &mail = book->mail[dest];
            replies.clear();
            for (auto id : mail.links) {
                if (book->mail[id].kind != 3 || replies.size() >= mail.keywords.size())
                    continue;
                replies.push_back(id);
                choices.push_back({"回复 " + to_string(replies.size()), int(replies.size()) - 1});
            }
            choices.push_back({"关闭", int(replies.size())});
        } else if (which == 47) {
            choices = {{"接听电话", 0}, {"不接听", 1}};
        } else if (which == 54 || which == 55) {
            u32 numbers = phone.numbers[which - 54];
            for (int i = 0; i < 4; ++i, numbers >>= 8) {
                u32 id = numbers & 255;
                if (id >= book->contacts.size())
                    continue;
                choices.push_back({(which == 54 ? "拨打 " : "发送 ") + to_string(i + 1), int(id)});
            }
            if (choices.empty())
                choices.push_back({which == 54 ? "拨打电话" : "发送 D-Mail", 999});
            choices.push_back({which == 54 ? "不拨打" : "不发送", -1});
        } else
            choices = {{"查看来信", 0}, {"暂不查看", 1}};
        float w = min(232.f, 1100.f / choices.size());
        for (size_t i = 0; i < choices.size(); ++i) {
            auto &c = choices[i];
            c.x = 640 + (float(i) - choices.size() * .5f) * w;
            c.y = 583;
            c.w = w - 8;
            c.h = 58;
        }
        checkpoint();
        return true;
    }
    bool deliver() {
        if (phone.contact >= phone.pending.size())
            return false;
        u32 contact = phone.contact;
        phone.contact = Phone::none;
        u32 id = phone.pending[contact];
        if (id >= book->mail.size() || phone.has(id, 0))
            return false;
        phone.pending[contact] = Phone::none;
        phone.receive(id);
        replySlot = contact;
        available = id;
        scene.effect = book->find("se/162.ogg") ? "se/162" : "";
        return ask(Menu::Letter, id);
    }
    void inspectMail(u32 id) {
        phone.read(id);
        if (id < book->mail.size() && book->mail[id].incoming()) {
            inspected.insert(id);
            awards |= u64(1) << 25;
        }
    }
    void shift(const Timeline &rule) {
        // The mailbox is local to this worldline. Separate the presence bit
        // from the flags that MAIN00 reads to decide the next chapter.
        if (rule.inspectUnread && !unreadLost)
            unreadLost = any_of(book->unreadCheck.begin(), book->unreadCheck.end(),
                                [&](u32 id) { return phone.has(id, 0) && !phone.has(id, 1); });
        auto discard = [&](u32 id) {
            if (id >= phone.state.size())
                return;
            phone.state[id] &= u8(~1u);
            if (available == id)
                available = Phone::none;
            if (phone.last == id)
                phone.last = Phone::none;
        };
        for (u32 id : phone.log)
            if (id >= rule.clearFrom && id < 645)
                discard(id);
        erase_if(phone.log, [&](u32 id) { return !phone.has(id, 0); });
        for (auto [id, mode] : rule.actions) {
            if (mode == 8) {
                discard(id);
                erase(phone.log, id);
            } else if (!mode)
                phone.receive(id);
            else
                phone.set(id, mode & 7, !(mode & 8));
        }
    }
    bool macro(u32 id) {
        if (id >= 241 && id <= 286) {
            if (!legacyMail) {
                if (auto it = book->timelines.find(id); it != book->timelines.end())
                    shift(it->second);
            }
            return false;
        }
        if (id == 55 || id == 56 || id == 210) {
            u32 letter = id == 210 ? phone.draft : phone.current;
            if (letter < book->mail.size()) {
                phone.receive(letter);
                if (!book->mail[letter].incoming())
                    phone.read(letter);
            }
        } else if (id == 129 || id == 130 || id == 132) {
            if (id == 132 && phone.delay > 1)
                --phone.delay;
            else
                return deliver();
        } else if (id == 140) {
            phone.contact = Phone::none;
        } else if (auto rule = book->deliveries.find(id); rule != book->deliveries.end()) {
            const auto &allowed = rule->second;
            phone.contact = find(allowed.begin(), allowed.end(), phone.pending[0]) == allowed.end()
                                ? Phone::none
                                : 0;
        } else if (id == 351 && phone.has(338, 1))
            phone.pending[0] = 340;
        else if ((id == 353 && phone.has(379, 1)) ||
                 (id == 355 && phone.has(377, 1) && !phone.has(377, 4)))
            phone.pending[0] = 380;
        else if (id == 358 && phone.has(404, 1))
            phone.pending[1] = 405;
        else if (id == 360 && (phone.has(451, 1) || phone.has(452, 1)))
            phone.pending[1] = 453;
        else if (id == 363 && phone.has(464, 1))
            phone.pending[1] = 467;
        else if (id >= 405 && id <= 411) {
            constexpr u32 credits[] = {1, 25, 26, 3, 4, 5, 2};
            return movie(credits[id - 405]);
        }
        return false;
    }
    void reply(int pick) {
        if (size_t(pick) >= replies.size())
            return;
        u32 id = replies[pick];
        awards |= u64(1) << 26;
        phone.set(target, 4, true);
        available = Phone::none;
        phone.set(id, 0, true);
        phone.read(id);
        if (replySlot < phone.pending.size()) {
            const auto &links = book->mail[id].links;
            if (!links.empty())
                phone.pending[replySlot] = links.front();
        }
    }
    // A letter can be opened again from the inbox before Phone(19).
    // Bookmark choices are normally a single option index. The reserved
    // marker includes a page so a voluntary inbox action replays in order.
    static constexpr u8 reopenMarker = 255, readMarker = 254;
    void recordMail(u8 marker, u32 id) {
        mark.answers[mark.count++] = marker;
        for (u32 v : {mark.page, id}) {
            mark.answers[mark.count++] = u8(v);
            mark.answers[mark.count++] = u8(v >> 8);
        }
        inspectMail(id);
    }
    bool readInbox(u32 id) {
        if (!book || ended || id >= book->mail.size() || !book->mail[id].incoming() ||
            !phone.has(id, 0) || phone.has(id, 1) || mark.page >= 65536 ||
            mark.count + 5 >= mark.answers.size())
            return false;
        recordMail(readMarker, id);
        return true;
    }
    bool reopen(u32 id) {
        if (!book || ended || !choices.empty() || filmActive() || id != available ||
            id >= book->mail.size() || mark.count + 6 >= mark.answers.size() || mark.page >= 65536)
            return false;
        recordMail(reopenMarker, id);
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        return ask(Menu::Reply, id);
    }
    bool step(int pick = -1) {
        if (ended)
            return false;
        if (!choices.empty() &&
            (size_t(pick) >= choices.size() || mark.count >= mark.answers.size()))
            return false;
        text.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        changed.fill(false);
        scene.voice.clear();
        scene.fadeMs = 0;
        voice = film = latestTip = empty;
        speaker.clear();
        if (!choices.empty()) {
            bool accepted = size_t(pick + 1) < choices.size();
            int result = choices[pick].result;
            mark.answers[mark.count++] = u8(pick);
            choices.clear();
            if (menu == Menu::Letter && pick == 0) {
                inspectMail(target);
                return ask(Menu::Reply, target);
            }
            if (menu == Menu::Reply)
                reply(pick);
            if (menu == Menu::Timer) {
                if (!pick)
                    pc = target;
                else {
                    if (pick == 2)
                        pc = flag;
                    if (++mistakes >= 10)
                        awards |= u64(1) << 47;
                }
            }
            if (menu == Menu::Phone && flag == 47 && !accepted)
                awards |= u64(1) << 30;
            if (menu == Menu::Phone && accepted) {
                pc = target;
                if (flag >= 54)
                    phone.selected = u32(result);
                if (flag == 46 && phone.last < book->mail.size())
                    inspectMail(phone.last);
            }
            menu = Menu::None;
        }
        while (chapter) {
            if (pc >= chapter->cues.size()) {
                u32 dest =
                    chapter->mail != Phone::none && phone.has(chapter->mail, chapter->condition)
                        ? chapter->alternate
                        : next;
                if (!enter(dest))
                    return false;
                continue;
            }
            auto cue = chapter->cues[pc++];
            auto [op, a, b] = cue;
            switch (op) {
            case Op::Say:
                currentLine = a;
                if (script == 184 && a == 14 && videoLayer == 6)
                    videoLayer = empty;
                text = chapter->lines[a];
                if (b) {
                    voice = b;
                    scene.voice = "voice/" + to_string(b);
                    if (auto it = book->voices.find(b); it != book->voices.end())
                        speaker = it->second;
                }
                compose();
                checkpoint();
                backlog.push_back({script, currentLine, voice, mark.page, mark.count});
                if (backlog.size() > 200)
                    backlog.pop_front();
                return true;
            case Op::Phone:
                return ask(Menu::Phone, a, b);
            case Op::Tip:
                if (a < book->tips.size() && unlocked.insert(a).second)
                    latestTip = a;
                break;
            case Op::Forum:
                if (a < book->threads.size())
                    boards.insert(a);
                if (auto it = book->forumTips.find(b ? b : a); it != book->forumTips.end())
                    for (auto [row, index] : it->second)
                        if (a < book->threads.size() && row < book->threads[a].size())
                            unlocked.insert(index);
                if (a < book->threads.size())
                    return ask(Menu::Forum, a, b);
                break;
            case Op::Timer:
                return ask(Menu::Timer, a, b);
            case Op::Retry:
                pc = a;
                break;
            case Op::Jump:
                pc = a;
                break;
            case Op::Route:
                if (!enter(a))
                    return false;
                break;
            case Op::MailTest:
                if (phone.has(b / 16, b & 7) != bool(b & 8))
                    pc = a;
                break;
            case Op::Date:
                date = a;
                break;
            case Op::MailWork:
                if (a == 1420) {
                    phone.delay = b;
                    if (!b && deliver())
                        return true;
                }
                if (a == 1421) {
                    if (phone.contact < 5 && phone.contact != b && deliver()) {
                        --pc;
                        return true;
                    }
                    phone.contact = b;
                }
                if (a == 1422)
                    phone.current = b;
                if (a == 1423)
                    phone.caller = b;
                if (a == 6817)
                    phone.draft = b;
                break;
            case Op::MailFlag:
                phone.set(a, b & 7, !(b & 8));
                if (!b)
                    phone.last = a;
                break;
            case Op::Expire:
                available = Phone::none;
                break;
            case Op::Dial:
                phone.numbers[b - 20] = a;
                break;
            case Op::ContactCase:
                if (phone.selected == b)
                    pc = a;
                break;
            case Op::Macro:
                if (macro(a))
                    return true;
                break;
            case Op::Movie:
                if ((b == 5 || b == 13) && (a == 6 || a == 9 || a == 23 || a == 28)) {
                    if (!book->film(a).empty()) {
                        videoLayer = a;
                        ++legacyMovies;
                    }
                    break;
                }
                if (movie(a))
                    return true;
                break;
            case Op::MovieLayer:
                videoLayer = book->film(a).empty() ? empty : a;
                break;
            case Op::Illustration:
                if (a < illustrations.size())
                    illustrations[a] = 1;
                break;
            case Op::Award:
                if (a <= 18)
                    awards |= u64(1) << a;
                break;
            default:
                apply(cue);
                break;
            }
        }
        return false;
    }
    template <class Record> bool restore(const Book &source, const string &, const Record &saved) {
        if (!saved.page || saved.page > source.messages + saved.answers.size() * 16 + 128 ||
            saved.count > saved.answers.size())
            return false;
        *this = {};
        if constexpr (is_same_v<Record, StoryMark>)
            legacyMail = saved.page > 1 && !(saved.line & StoryMark::currentMail);
        else
            legacyMail = saved.page > 1;
        book = &source;
        if (!enter(book->initial))
            return false;
        u32 extra = 0, priorMovies = 0;
        for (;;) {
            // Version 2 skipped the four 1023..1026 forum pages. Supply
            // their return choices without consuming the old answer stream.
            if constexpr (is_same_v<Record, Bookmark>) {
                if (menu == Menu::Forum && flag >= 1023 && flag <= 1026) {
                    ++extra;
                    if (!step(0))
                        return false;
                    continue;
                }
            }
            u32 index = mark.count - extra, page = mark.page - extra;
            if constexpr (is_same_v<Record, Bookmark>) {
                page += legacyMovies;
                // A v2 save made during a blocking effect resumes on its
                // first interactive frame, instead of a no-longer-existent page.
                if (page > saved.page && page - saved.page <= legacyMovies - priorMovies)
                    return index == saved.count;
                priorMovies = legacyMovies;
            }
            if (index > saved.count || page > saved.page)
                return false;
            if (index < saved.count && saved.answers[index] >= readMarker) {
                if (index + 5 > saved.count)
                    return false;
                auto pos = &saved.answers[index + 1];
                if (le16(pos) < page)
                    return false;
                if (le16(pos) == page) {
                    u32 id = le16(pos + 2);
                    if (saved.answers[index] == readMarker ? !readInbox(id) : !reopen(id))
                        return false;
                    continue;
                }
            }
            if (page == saved.page)
                return index == saved.count;
            int pick = -1;
            if (!choices.empty()) {
                if (index >= saved.count)
                    return false;
                pick = saved.answers[index];
            }
            if (!step(pick))
                return false;
        }
    }
};
} // namespace ocha::mages
