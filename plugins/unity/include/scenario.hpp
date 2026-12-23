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

struct Story {
    int pc = 0;
    int choices = 0;
    int selection = 0;
    int ended = 0;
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
    u8 unlocked[ScriptBook::kAlbumSize]{};
    Story story{};
    Bookmark save{};

    AnimationState anim{};
    AudioEngine *audio = nullptr;
    ocha_session host = nullptr;
    bool stopOnNextVoice = true;

    void reset() noexcept {
        historyCount = 0;
        story = Story{};
        save = Bookmark{};
        anim.reset();
        for (int i = 0; i < ScriptBook::kAlbumSize; ++i)
            unlocked[i] = 0;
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
                            unlocked[i] = 1;
                }
                setSpeaker(res, r->a);
                if (audio) {
                    if (r->voice && *r->voice) {
                        if (const AudioRef *clip = res.lookupAudio(r->voice))
                            audio->playVoice(host, clip, stopOnNextVoice, 1.0f);
                        else if (stopOnNextVoice)
                            audio->stopVoice();
                    } else if (stopOnNextVoice) {
                        audio->stopVoice();
                    }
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
                story.ended = 1;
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
        save.decisions = (save.decisions & ~(3u << shift)) | (static_cast<u32>(which) << shift);
        story.pc = label(book, book.rows[story.pc + which].a);
        return advance(book, res);
    }

    bool begin(const ScriptBook &book, const ResourceTable &res, bool resume) noexcept {
        historyCount = 0;
        story = Story{};
        anim.reset();
        if (!resume)
            save.decisions = 0;
        AudioEngine *savedAudio = audio;
        if (resume)
            audio = nullptr; // Don't spam audio cues while fast-forwarding to bookmark.
        bool ok = advance(book, res);
        if (!ok) {
            audio = savedAudio;
            return false;
        }
        if (!resume)
            return true;
        for (int n = 0; n < book.rowCount && !story.ended; ++n) {
            if (story.pc == save.line) {
                audio = savedAudio;
                anim.settle();
                return true;
            }
            if (story.choices) {
                if (story.selection >= 16 ||
                    !choose(book, res, static_cast<int>((save.decisions >> (2 * story.selection)) & 3u))) {
                    audio = savedAudio;
                    return false;
                }
            } else if (!advance(book, res)) {
                audio = savedAudio;
                return false;
            }
        }
        audio = savedAudio;
        return false;
    }
};

} // namespace ocha::unity
