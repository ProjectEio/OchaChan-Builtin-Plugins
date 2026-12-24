#pragma once
#include "anim.hpp"
#include "book.hpp"

namespace ocha::unity {

struct Actor {
    const Ref *image = nullptr;
    int x = 0;
};

struct Bookmark {
    u32 version = 0;
    int line = 0;
    u32 decisions = 0;
};

enum Slider { Opacity = 0, Speed, AutoSpeed, Master, Music, Sfx, Voice, SliderCount };

struct Bank {
    static constexpr int kSlotCount = 90;
    static constexpr u32 kMagic = 0x55474132u;

    u32 magic = 0;
    u32 version = 0;
    Bookmark latest{};
    Bookmark quick{};
    Bookmark slots[kSlotCount]{};
    u8 seen[ScriptBook::kAlbumSize]{};
    float sliders[SliderCount]{};
    u32 toggles = 0;
    struct Preview {
        u32 name = 0, variant = 0;
    } previews[kSlotCount]{};
};

struct Story {
    int pc = 0;
    int choices = 0;
    int selection = 0;
    u32 decisions = 0;
    bool ended = false;
    const Ref *background = nullptr;
    const Ref *event = nullptr;
    Actor cast[8]{};
    const Row *line = nullptr;
    char speaker[128]{};
};

struct ScenarioPlayer {
    static constexpr int kCastSize = 8;
    static constexpr int kLogSize = 256;

    const Row *history[kLogSize]{};
    u32 historyCount = 0;
    Bank &bank;
    Story story{};

    AnimationState anim{};
    AudioEngine *audio = nullptr;
    ocha_session host = nullptr;

    explicit ScenarioPlayer(Bank &bank) noexcept : bank(bank) {}

    Bookmark bookmark(const ScriptBook &book) const noexcept {
        return {book.checksum, story.pc, story.decisions};
    }

    void reset() noexcept {
        historyCount = 0;
        story = Story{};
        anim.reset();
    }

    int findActorSlot(const char *name) const noexcept {
        const u32 id = keyHash(name);
        if (!id)
            return -1;
        for (int i = 0; i < kCastSize; ++i)
            if (story.cast[i].image && story.cast[i].image->name == id)
                return i;
        return -1;
    }

    void triggerTween(const Row *r) noexcept {
        if (!r || !r->b)
            return;
        const char *target = r->a;
        const char *type = r->b;
        const char *params = r->layer;
        const float dur = parseParam(params, "time", 0.35f);
        const Ease ease = parseEase(r->arg4);
        const bool isScreen =
            !target || !*target || ocha_equal(target, "Graphics") || ocha_equal(target, "Camera");
        if (ocha_equal(type, "PunchPosition")) {
            const float x = parseParam(params, "x");
            const float y = parseParam(params, "y");
            if (isScreen) {
                anim.cameraShake.start(x, y, dur);
            } else if (int idx = findActorSlot(target); idx >= 0) {
                anim.actors[idx].shake.start(x, y, dur);
            }
            return;
        }
        if (ocha_equal(type, "MoveBy") || ocha_equal(type, "MoveTo")) {
            const float x = parseParam(params, "x");
            const float y = parseParam(params, "y");
            const bool absMove = ocha_equal(type, "MoveTo");
            if (int idx = findActorSlot(target); idx >= 0)
                anim.actors[idx].startMove(x, y, dur, ease, absMove);
            return;
        }
        if (ocha_equal(type, "ColorTo")) {
            const float a = parseParam(params, "a", 1.0f);
            if (int idx = findActorSlot(target); idx >= 0)
                anim.actors[idx].startAlpha(a, dur, ease);
        }
    }

    int label(const ScriptBook &book, const char *target) const noexcept {
        for (int i = 0; i < book.rowCount; ++i)
            if (ocha_equal(book.rows[i].cmd, target))
                return i;
        return -1;
    }

    void hideActor(u32 id) noexcept {
        for (int i = 0; i < kCastSize; ++i) {
            Actor &a = story.cast[i];
            if (!id || (a.image && a.image->name == id)) {
                a.image = nullptr;
                anim.actors[i].reset();
            }
        }
    }

    void applyActor(const ResourceTable &res, const Row *r) noexcept {
        if (ocha_equal(r->b, "<Off>")) {
            hideActor(keyHash(r->a));
            return;
        }
        const char *name = r->a;
        const char *pattern = r->b;
        char target[192];
        if (*pattern == '<') {
            const char *prefix = "<Character=";
            while (*prefix && *prefix == *pattern) {
                ++prefix;
                ++pattern;
            }
            if (*prefix)
                return;
            u32 n = 0;
            while (*pattern && *pattern != '>' && n + 1 < sizeof(target))
                target[n++] = *pattern++;
            if (*pattern != '>' || !n)
                return;
            target[n] = 0;
            name = target;
            ++pattern;
        }
        if (!*pattern)
            return;
        const Ref *pic = res.lookup(name, pattern);
        if (!pic || !pic->width)
            return;
        const Ref *layer = res.lookup(r->layer, "layer");
        int x = layer ? static_cast<int>(layer->lo) : 0;
        int slot = -1;
        for (int i = 0; i < kCastSize; ++i) {
            Actor &a = story.cast[i];
            if (!a.image) {
                if (slot < 0)
                    slot = i;
                continue;
            }
            if (a.image->name == pic->name) {
                if (!layer)
                    x = a.x;
                slot = i;
            }
        }
        if (slot < 0)
            slot = 0;
        for (int i = 0; i < kCastSize; ++i)
            if (story.cast[i].x == x) {
                story.cast[i].image = nullptr;
                if (i != slot)
                    anim.actors[i].reset();
            }
        const bool sameActor = (story.cast[slot].image && story.cast[slot].image->name == pic->name);
        story.cast[slot].x = x;
        story.cast[slot].image = pic;
        if (!sameActor)
            anim.actors[slot].reset();
    }

    void setSpeaker(const ResourceTable &res, const char *name) noexcept {
        const Ref *entry = res.lookup(name, "speaker");
        u32 n = ocha_len(name);
        if (entry && entry->file) {
            name = entry->file;
            n = ocha_len(name);
        }
        if (n >= sizeof(story.speaker))
            n = 0;
        for (u32 i = 0; i < n; ++i)
            story.speaker[i] = name[i];
        story.speaker[n] = 0;
    }

    bool advance(const ScriptBook &book, const ResourceTable &res) noexcept {
        story.choices = 0;
        anim.settle();
        for (int limit = 0; limit < book.rowCount && story.pc >= 0 && story.pc < book.rowCount;
             ++limit) {
            const Row *r = &book.rows[story.pc++];
            const char *cmd = r->cmd;
            if (!*cmd) {
                if (*r->a)
                    applyActor(res, r);
                if (!*r->text)
                    continue;
                story.line = r;
                history[historyCount++ % kLogSize] = r;
                if (story.event) {
                    for (int i = 0; i < book.albumCount; ++i)
                        if (story.event == book.album[i].picture)
                            bank.seen[i] = 1;
                }
                setSpeaker(res, r->a);
                if (audio) {
                    const bool stopOnNext = (bank.toggles & (1u << 3)) != 0;
                    if (const auto *clip = res.lookupAudio(r->voice))
                        audio->playVoice(host, clip, stopOnNext, 1.0f);
                    else if (stopOnNext)
                        audio->stopVoice();
                }
                return true;
            }
            if (ocha_equal(cmd, "Bg")) {
                const float dur = parseFloat(r->arg6);
                anim.bgFade.start(story.background, dur);
                anim.eventFade.start(story.event, dur);
                story.background = res.lookup(r->a, "");
                story.event = nullptr;
            } else if (ocha_equal(cmd, "BgOff")) {
                anim.bgFade.start(story.background, parseFloat(r->arg6));
                story.background = nullptr;
            } else if (ocha_equal(cmd, "BgEvent")) {
                anim.eventFade.start(story.event, parseFloat(r->arg6));
                story.event = res.lookup(r->a, "");
            } else if (ocha_equal(cmd, "BgEventOff")) {
                anim.eventFade.start(story.event, parseFloat(r->arg6));
                story.event = nullptr;
            } else if (ocha_equal(cmd, "CharacterOff")) {
                hideActor(keyHash(r->a));
            } else if (ocha_equal(cmd, "FadeIn")) {
                anim.screenFade.start(false, parseColorRgb(r->a), parseFloat(r->arg6, 0.4f));
            } else if (ocha_equal(cmd, "FadeOut")) {
                anim.screenFade.start(true, parseColorRgb(r->a), parseFloat(r->arg6, 0.4f));
            } else if (ocha_equal(cmd, "Shake")) {
                const float x = parseParam(r->layer, "x");
                const float y = parseParam(r->layer, "y");
                const float dur = parseParam(r->layer, "time", parseFloat(r->arg6, 0.4f));
                anim.cameraShake.start(x, y, dur);
            } else if (ocha_equal(cmd, "Tween")) {
                triggerTween(r);
            } else if (ocha_equal(cmd, "Wait")) {
                anim.waitLeft = parseFloat(r->arg6);
            } else if (ocha_equal(cmd, "Bgm")) {
                if (audio) {
                    if (const AudioRef *clip = res.lookupAudio(r->a)) {
                        const float vol = parseFloat(r->layer, 1.0f);
                        audio->playBgm(host, keyHash(r->a), clip, vol > 0.0f ? vol : 1.0f);
                    }
                }
            } else if (ocha_equal(cmd, "StopBgm")) {
                if (audio)
                    audio->stopBgm(parseFloat(r->arg6));
            } else if (ocha_equal(cmd, "Se")) {
                if (audio) {
                    if (const AudioRef *clip = res.lookupAudio(r->a)) {
                        const bool loop = ocha_equal(r->b, "TRUE") || ocha_equal(r->b, "true");
                        const float vol = parseFloat(r->layer, 1.0f);
                        audio->playSfx(host, clip, loop, vol > 0.0f ? vol : 1.0f);
                    }
                }
            } else if (ocha_equal(cmd, "StopSe")) {
                if (audio)
                    audio->stopSfx();
            } else if (ocha_equal(cmd, "Jump")) {
                story.pc = label(book, r->a);
            } else if (ocha_equal(cmd, "Selection")) {
                --story.pc;
                while (story.pc + story.choices < book.rowCount &&
                       ocha_equal(book.rows[story.pc + story.choices].cmd, "Selection"))
                    ++story.choices;
                return story.choices <= 4;
            } else if (ocha_equal(cmd, "EndScenario")) {
                story.ended = true;
                if (audio) {
                    audio->stopBgm(0.5f);
                    audio->stopSfx();
                    audio->stopVoice();
                }
                return true;
            }
        }
        return false;
    }

    bool choose(const ScriptBook &book, const ResourceTable &res, int which) noexcept {
        if (which < 0 || which >= story.choices || story.selection >= 16)
            return false;
        const u32 shift = static_cast<u32>(story.selection++) * 2u;
        story.decisions |= static_cast<u32>(which) << shift;
        story.pc = label(book, book.rows[story.pc + which].a);
        return advance(book, res);
    }

    bool begin(const ScriptBook &book, const ResourceTable &res) noexcept {
        reset();
        return advance(book, res);
    }

    bool restore(const ScriptBook &book, const ResourceTable &res, Bookmark target) noexcept {
        // Replay only the path to the saved line, without playing its audio cues.
        auto *output = audio;
        audio = nullptr;
        bool ok = begin(book, res);
        for (int n = 0; ok && !story.ended && story.pc != target.line && n < book.rowCount; ++n) {
            if (story.choices) {
                ok = choose(book, res, target.decisions & 3u);
                target.decisions >>= 2;
            } else {
                ok = advance(book, res);
            }
        }
        audio = output;
        if (!ok || story.ended || story.pc != target.line) return false;
        anim.settle();
        return true;
    }
};

} // namespace ocha::unity
