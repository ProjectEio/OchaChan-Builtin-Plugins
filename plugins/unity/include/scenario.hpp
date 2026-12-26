#pragma once
#include "anim.hpp"
#include "book.hpp"

namespace ocha::unity {

struct Actor {
    const Ref *image = nullptr;
    u32 layerId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float scale = 1.0f;
    int order = 0;
};

struct Bookmark {
    u32 version = 0;
    int line = 0;
    u32 decisions = 0;
};

enum Slider { Opacity = 0, Speed, AutoSpeed, Master, Music, Sfx, Voice, SliderCount };

struct Bank {
    static constexpr int kSlotCount = 90;
    static constexpr u32 kMagic = 0x55474133u;

    struct Preview {
        u32 name = 0, variant = 0;
    };

    u32 magic = 0;
    u32 version = 0;
    Bookmark latest{};
    Bookmark quick{};
    Bookmark slots[kSlotCount]{};
    u8 seen[ScriptBook::kAlbumSize]{};
    float sliders[SliderCount]{};
    u32 toggles = 0;
    Preview previews[kSlotCount]{};
    u64 timestamps[kSlotCount]{};
    Preview latestPreview{};
    u64 latestTime = 0;
};

struct Story {
    int pc = 0;
    int choices = 0;
    int selection = 0;
    u32 decisions = 0;
    bool ended = false;
    bool pausedForCue = false;
    bool waitingInput = false;
    const Ref *background = nullptr;
    float bgX = 0.0f;
    float bgY = 0.0f;
    const Ref *event = nullptr;
    float eventX = 0.0f;
    float eventY = 0.0f;
    Actor cast[8]{};
    const Row *line = nullptr;
    const char *window = "MessageWindow";
    const char *currentBgm = nullptr;
    float currentBgmVol = 1.0f;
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
            !target || !*target || ocha_equal(target, "Graphics") || ocha_equal(target, "BG") ||
            ocha_equal(target, "Camera") || ocha_equal(target, "MainCamera");
        if (ocha_equal(type, "PunchPosition")) {
            const float x = parseParam(params, "x");
            const float y = parseParam(params, "y");
            if (isScreen) {
                anim.cameraShake.start(x, y, dur, true);
            } else if (int idx = findActorSlot(target); idx >= 0) {
                anim.actors[idx].shake.start(x, y, dur, true);
            }
            return;
        }
        if (ocha_equal(type, "MoveBy") || ocha_equal(type, "MoveTo")) {
            const bool absMove = ocha_equal(type, "MoveTo");
            const bool hasX = parseParam(params, "x", 1e30f) != 1e30f;
            const bool hasY = parseParam(params, "y", 1e30f) != 1e30f;
            if (isScreen) {
                const float baseX = story.event ? story.eventX : story.bgX;
                const float baseY = story.event ? story.eventY : story.bgY;
                const float dx = hasX ? (absMove ? (parseParam(params, "x") - baseX) : parseParam(params, "x"))
                                      : (absMove ? anim.cameraPan.offsetX : 0.0f);
                const float dy = hasY ? (absMove ? (parseParam(params, "y") - baseY) : parseParam(params, "y"))
                                      : (absMove ? anim.cameraPan.offsetY : 0.0f);
                anim.cameraPan.startMove(dx, dy, dur, ease, absMove);
            } else if (int idx = findActorSlot(target); idx >= 0) {
                const float dx = hasX ? (absMove ? (parseParam(params, "x") - story.cast[idx].x) : parseParam(params, "x"))
                                      : (absMove ? anim.actors[idx].offsetX : 0.0f);
                const float dy = hasY ? (absMove ? (parseParam(params, "y") - story.cast[idx].y) : parseParam(params, "y"))
                                      : (absMove ? anim.actors[idx].offsetY : 0.0f);
                anim.actors[idx].startMove(dx, dy, dur, ease, absMove);
            }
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

    void hideActor(u32 id, float fadeDur = 0.0f) noexcept {
        for (int i = 0; i < kCastSize; ++i) {
            Actor &a = story.cast[i];
            if (!id || (a.image && a.image->name == id)) {
                if (fadeDur > 0.0f && a.image) {
                    anim.actors[i].crossfade.start(a.image, fadeDur, a.x + anim.actors[i].offsetX,
                                                   a.y + anim.actors[i].offsetY, a.scale);
                } else {
                    anim.actors[i].reset();
                }
                a = Actor{};
            }
        }
    }

    void applyActor(const ResourceTable &res, const Row *r) noexcept {
        const float fadeDur = *r->arg6 ? parseFloat(r->arg6, 0.2f) : 0.2f;
        if (ocha_equal(r->b, "<Off>")) {
            hideActor(keyHash(r->a), fadeDur);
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
        const Ref *pic = nullptr;
        if (!*pattern) {
            const int existing = findActorSlot(name);
            if (existing < 0 || (!*r->layer && !*r->arg4 && !*r->arg5))
                return;
            pic = story.cast[existing].image;
        } else {
            pic = res.lookup(name, pattern);
        }
        if (!pic || !pic->width)
            return;
        const Ref *layer = *r->layer ? res.lookup(r->layer, "layer") : nullptr;
        const u32 layerId = layer ? layer->name : 0u;
        int slot = -1;
        bool sameActor = false;
        for (int i = 0; i < kCastSize; ++i) {
            Actor &a = story.cast[i];
            if (!a.image) {
                if (slot < 0)
                    slot = i;
                continue;
            }
            if (a.image->name == pic->name) {
                slot = i;
                sameActor = true;
                break;
            }
        }
        if (slot < 0)
            slot = 0;

        float x = sameActor ? story.cast[slot].x : 0.0f;
        float y = sameActor ? story.cast[slot].y : 0.0f;
        float scale = sameActor ? story.cast[slot].scale : 1.0f;
        int order = sameActor ? story.cast[slot].order : 1;
        u32 nextLayerId = sameActor ? story.cast[slot].layerId : 0u;

        if (layer) {
            x = static_cast<float>(layer->x);
            y = static_cast<float>(layer->y);
            scale = layer->scale > 0.0f ? layer->scale : 1.0f;
            order = layer->order;
            nextLayerId = layerId;
        }
        const bool hasRowX = *r->arg4 != 0;
        const bool hasRowY = *r->arg5 != 0;
        if (hasRowX)
            x = parseFloat(r->arg4, x);
        if (hasRowY)
            y = parseFloat(r->arg5, y);

        // Clear another character occupying the exact same explicit layer or base position.
        for (int i = 0; i < kCastSize; ++i) {
            if (i == slot || !story.cast[i].image)
                continue;
            const bool sameLayer = nextLayerId != 0 && story.cast[i].layerId == nextLayerId;
            const bool sameSpot = !sameLayer && !hasRowX && !hasRowY &&
                                  story.cast[i].x == x && story.cast[i].y == y;
            if (sameLayer || sameSpot) {
                story.cast[i] = Actor{};
                anim.actors[i].reset();
            }
        }

        const Ref *prevImg = sameActor ? story.cast[slot].image : nullptr;
        const float prevX = sameActor ? (story.cast[slot].x + anim.actors[slot].offsetX) : x;
        const float prevY = sameActor ? (story.cast[slot].y + anim.actors[slot].offsetY) : y;
        const float prevScale = sameActor ? story.cast[slot].scale : scale;

        if (!sameActor) {
            anim.actors[slot].reset();
            if (fadeDur > 0.0f) {
                anim.actors[slot].alpha = 0.0f;
                anim.actors[slot].startAlpha(1.0f, fadeDur, Ease::OutQuad);
            }
        } else {
            // If explicitly repositioned via layer or Arg4/Arg5, clear relative tween offset.
            if (layer || hasRowX)
                anim.actors[slot].offsetX = 0.0f;
            if (layer || hasRowY)
                anim.actors[slot].offsetY = 0.0f;
            if (prevImg && prevImg != pic && fadeDur > 0.0f)
                anim.actors[slot].crossfade.start(prevImg, fadeDur, prevX, prevY, prevScale);
        }

        story.cast[slot].image = pic;
        story.cast[slot].layerId = nextLayerId;
        story.cast[slot].x = x;
        story.cast[slot].y = y;
        story.cast[slot].scale = scale;
        story.cast[slot].order = order;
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

    bool advance(const ScriptBook &book, const ResourceTable &res, bool allowCues = true,
                 bool settleAnim = true) noexcept {
        story.choices = 0;
        story.pausedForCue = false;
        story.waitingInput = false;
        if (settleAnim)
            anim.settle();
        for (int limit = 0; limit < book.rowCount && story.pc >= 0 && story.pc < book.rowCount;
             ++limit) {
            const Row *r = &book.rows[story.pc++];
            const char *cmd = r->cmd;
            if (!*cmd) {
                if (ocha_equal(r->a, "Bgm") && *r->b) {
                    const Ref *snd = res.lookup(r->b, "sound");
                    const float baseVol = (snd && snd->lo > 0 && snd->lo <= 100) ? (snd->lo / 100.0f) : 1.0f;
                    story.currentBgm = r->b;
                    story.currentBgmVol = baseVol;
                    if (audio) {
                        if (const AudioRef *clip = res.lookupAudio(r->b))
                            audio->playBgm(host, keyHash(r->b), clip, baseVol, parseFloat(r->arg6));
                    }
                    continue;
                }
                if (*r->a)
                    applyActor(res, r);
                if (*r->window)
                    story.window = r->window;
                if (!*r->text)
                    continue;
                story.line = r;
                history[historyCount++ % kLogSize] = r;
                if (story.event) {
                    for (int i = 0; i < book.albumCount; ++i)
                        if (story.event == book.album[i].picture)
                            bank.seen[i] = 1;
                }
                const char *spk = (*r->a) ? r->a : ((*r->b && ocha_equal(r->layer, "<Off>")) ? r->b : "");
                setSpeaker(res, spk);
                if (audio) {
                    const bool stopOnNext = (bank.toggles & (1u << 3)) != 0;
                    const bool stopOnClick = (bank.toggles & (1u << 4)) != 0;
                    if (const auto *clip = res.lookupAudio(r->voice))
                        audio->playVoice(host, clip, stopOnNext || stopOnClick, 1.0f);
                    else if (stopOnClick)
                        audio->stopVoice();
                }
                return true;
            }
            if (ocha_equal(cmd, "Bg")) {
                const float dur = parseFloat(r->arg6);
                anim.bgFade.start(story.background, dur, story.bgX + anim.cameraPan.offsetX,
                                  story.bgY + anim.cameraPan.offsetY);
                anim.eventFade.start(story.event, dur, story.eventX + anim.cameraPan.offsetX,
                                     story.eventY + anim.cameraPan.offsetY);
                anim.cameraPan.reset();
                story.background = res.lookup(r->a, "");
                story.bgX = parseFloat(r->arg4);
                story.bgY = parseFloat(r->arg5);
                story.event = nullptr;
                story.eventX = story.eventY = 0.0f;
            } else if (ocha_equal(cmd, "BgOff")) {
                anim.bgFade.start(story.background, parseFloat(r->arg6),
                                  story.bgX + anim.cameraPan.offsetX,
                                  story.bgY + anim.cameraPan.offsetY);
                story.background = nullptr;
                story.bgX = story.bgY = 0.0f;
            } else if (ocha_equal(cmd, "BgEvent")) {
                const float dur = parseFloat(r->arg6);
                anim.eventFade.start(story.event, dur, story.eventX + anim.cameraPan.offsetX,
                                     story.eventY + anim.cameraPan.offsetY);
                anim.cameraPan.reset();
                story.event = res.lookup(r->a, "");
                story.eventX = parseFloat(r->arg4);
                story.eventY = parseFloat(r->arg5);
            } else if (ocha_equal(cmd, "BgEventOff")) {
                anim.eventFade.start(story.event, parseFloat(r->arg6),
                                     story.eventX + anim.cameraPan.offsetX,
                                     story.eventY + anim.cameraPan.offsetY);
                story.event = nullptr;
                story.eventX = story.eventY = 0.0f;
            } else if (ocha_equal(cmd, "CharacterOff")) {
                hideActor(keyHash(r->a), parseFloat(r->arg6, 0.2f));
            } else if (ocha_equal(cmd, "FadeIn")) {
                const float dur = parseFloat(r->arg6, 0.4f);
                anim.screenFade.start(false, parseColorRgb(r->a), dur);
            } else if (ocha_equal(cmd, "FadeOut")) {
                const float dur = parseFloat(r->arg6, 0.4f);
                const int blinds = (r->layer && ocha_equal(r->layer, "BlindH8")) ? 8 : 0;
                anim.screenFade.start(true, parseColorRgb(r->a), dur, blinds);
                if (allowCues && dur > 0.01f) {
                    story.pausedForCue = true;
                    return true;
                }
            } else if (ocha_equal(cmd, "Shake")) {
                const float x = parseParam(r->layer, "x");
                const float y = parseParam(r->layer, "y");
                const float dur = parseParam(r->layer, "time", parseFloat(r->arg6, 0.4f));
                const bool isScreen =
                    !*r->a || ocha_equal(r->a, "Graphics") || ocha_equal(r->a, "Camera") ||
                    ocha_equal(r->a, "BG");
                if (isScreen)
                    anim.cameraShake.start(x, y, dur);
                else if (int idx = findActorSlot(r->a); idx >= 0)
                    anim.actors[idx].shake.start(x, y, dur);
            } else if (ocha_equal(cmd, "Tween")) {
                triggerTween(r);
            } else if (ocha_equal(cmd, "Wait")) {
                const float w = parseFloat(r->arg6);
                if (allowCues && w > 0.01f) {
                    anim.waitLeft = w;
                    story.pausedForCue = true;
                    return true;
                }
            } else if (ocha_equal(cmd, "WaitInput")) {
                if (allowCues) {
                    story.waitingInput = true;
                    return true;
                }
            } else if (ocha_equal(cmd, "Bgm")) {
                const Ref *snd = res.lookup(r->a, "sound");
                const float sheetVol = (snd && snd->lo > 0 && snd->lo <= 100) ? (snd->lo / 100.0f) : 1.0f;
                const float cmdVol = parseFloat(r->layer, 1.0f);
                const float vol = sheetVol * (cmdVol > 0.0f ? cmdVol : 1.0f);
                story.currentBgm = r->a;
                story.currentBgmVol = vol;
                if (audio) {
                    if (const AudioRef *clip = res.lookupAudio(r->a))
                        audio->playBgm(host, keyHash(r->a), clip, vol, parseFloat(r->arg6));
                }
            } else if (ocha_equal(cmd, "StopBgm")) {
                story.currentBgm = nullptr;
                if (audio)
                    audio->stopBgm(parseFloat(r->arg6));
            } else if (ocha_equal(cmd, "Se")) {
                if (audio) {
                    if (const AudioRef *clip = res.lookupAudio(r->a)) {
                        const Ref *snd = res.lookup(r->a, "sound");
                        const float sheetVol = (snd && snd->lo > 0 && snd->lo <= 100) ? (snd->lo / 100.0f) : 1.0f;
                        const bool loop = ocha_equal(r->b, "TRUE") || ocha_equal(r->b, "true");
                        const float cmdVol = parseFloat(r->layer, 1.0f);
                        const float vol = sheetVol * (cmdVol > 0.0f ? cmdVol : 1.0f);
                        audio->playSfx(host, clip, loop, vol);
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

    bool choose(const ScriptBook &book, const ResourceTable &res, int which,
                bool allowCues = true) noexcept {
        if (which < 0 || which >= story.choices || story.selection >= 16)
            return false;
        const u32 shift = static_cast<u32>(story.selection++) * 2u;
        story.decisions |= static_cast<u32>(which) << shift;
        story.pc = label(book, book.rows[story.pc + which].a);
        return advance(book, res, allowCues);
    }

    bool begin(const ScriptBook &book, const ResourceTable &res, bool allowCues = true) noexcept {
        reset();
        return advance(book, res, allowCues);
    }

    bool restore(const ScriptBook &book, const ResourceTable &res, Bookmark target) noexcept {
        // Replay only the path to the saved line, without playing its audio cues or blocking waits.
        auto *output = audio;
        audio = nullptr;
        bool ok = begin(book, res, false);
        for (int n = 0; ok && !story.ended && story.pc != target.line && n < book.rowCount; ++n) {
            if (story.choices) {
                ok = choose(book, res, target.decisions & 3u, false);
                target.decisions >>= 2;
            } else {
                ok = advance(book, res, false);
            }
        }
        audio = output;
        if (!ok || story.ended || story.pc != target.line) return false;
        anim.settle();
        if (audio) {
            audio->stopSfx();
            audio->stopVoice();
            if (story.currentBgm) {
                if (const AudioRef *clip = res.lookupAudio(story.currentBgm))
                    audio->playBgm(host, keyHash(story.currentBgm), clip, story.currentBgmVol, 0.35f);
            } else {
                audio->stopBgm(0.3f);
            }
            if (story.line && *story.line->voice) {
                if (const AudioRef *clip = res.lookupAudio(story.line->voice))
                    audio->playVoice(host, clip, true, 1.0f);
            }
        }
        return true;
    }
};

} // namespace ocha::unity
