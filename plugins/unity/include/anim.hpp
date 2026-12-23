#pragma once
#include "common.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ocha::unity {

struct Ref;

enum class Ease : u8 {
    Linear = 0,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
};

inline float applyEase(Ease e, float t) noexcept {
    if (t <= 0.0f)
        return 0.0f;
    if (t >= 1.0f)
        return 1.0f;
    switch (e) {
    case Ease::InQuad:
        return t * t;
    case Ease::OutQuad:
        return t * (2.0f - t);
    case Ease::InOutQuad:
        return t < 0.5f ? (2.0f * t * t) : (-1.0f + (4.0f - 2.0f * t) * t);
    case Ease::InCubic:
        return t * t * t;
    case Ease::OutCubic: {
        const float f = t - 1.0f;
        return f * f * f + 1.0f;
    }
    case Ease::Linear:
    default:
        return t;
    }
}

inline Ease parseEase(const char *s) noexcept {
    if (!s || !*s)
        return Ease::OutQuad;
    if (ocha_equal(s, "linear"))
        return Ease::Linear;
    if (ocha_equal(s, "easeInQuad"))
        return Ease::InQuad;
    if (ocha_equal(s, "easeOutQuad"))
        return Ease::OutQuad;
    if (ocha_equal(s, "easeInOutQuad"))
        return Ease::InOutQuad;
    if (ocha_equal(s, "easeInCubic"))
        return Ease::InCubic;
    if (ocha_equal(s, "easeOutCubic"))
        return Ease::OutCubic;
    return Ease::OutQuad;
}

inline float parseFloat(const char *s, float initial = 0.0f) noexcept {
    if (!s || !*s) return initial;
    char *end = nullptr;
    const float value = std::strtof(s, &end);
    if (end == s || !std::isfinite(value) || (*end && !std::strchr(" \t,", *end))) return initial;
    return value;
}

// Utage parameters are space- or comma-separated key=value tokens.
inline float parseParam(const char *s, const char *key, float initial = 0.0f) noexcept {
    if (!s) return initial;
    const auto length = ocha_len(key);
    while (*s) {
        s += std::strspn(s, " \t,");
        const auto size = std::strcspn(s, " \t,");
        if (size > length + 1 && s[length] == '=') {
            u32 i = 0;
            while (i < length && lowerChar(s[i]) == lowerChar(key[i])) ++i;
            if (i == length) return parseFloat(s + length + 1, initial);
        }
        s += size;
    }
    return initial;
}

inline int hexDigit(char c) noexcept {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

inline u32 parseColorRgb(const char *s) noexcept {
    if (!s || !*s)
        return 0x000000u;
    if (ocha_equal(s, "white") || ocha_equal(s, "White"))
        return 0xffffffu;
    if (ocha_equal(s, "red") || ocha_equal(s, "Red"))
        return 0xcc0000u;
    if (ocha_equal(s, "black") || ocha_equal(s, "Black"))
        return 0x000000u;
    if (s[0] == '#' && ocha_len(s) >= 7) {
        u32 rgb = 0;
        for (int i = 1; i <= 6; ++i) {
            int d = hexDigit(s[i]);
            if (d < 0)
                return 0x000000u;
            rgb = (rgb << 4) | static_cast<u32>(d);
        }
        return rgb;
    }
    return 0x000000u;
}

inline u32 withAlpha(u32 rgb, float alpha) noexcept {
    if (alpha <= 0.0f)
        return rgb & 0x00ffffffu;
    if (alpha >= 1.0f)
        return 0xff000000u | (rgb & 0x00ffffffu);
    return (static_cast<u32>(alpha * 255.0f + 0.5f) << 24) | (rgb & 0x00ffffffu);
}

struct Crossfade {
    const Ref *prev = nullptr;
    float elapsed = 0.0f;
    float duration = 0.0f;

    bool active() const noexcept { return duration > 0.0f && elapsed < duration && prev != nullptr; }

    void start(const Ref *oldRef, float dur) noexcept {
        if (dur > 0.0f && oldRef) {
            prev = oldRef;
            elapsed = 0.0f;
            duration = dur;
        } else {
            prev = nullptr;
            elapsed = duration = 0.0f;
        }
    }

    float progress() const noexcept {
        if (!active())
            return 1.0f;
        return applyEase(Ease::OutQuad, elapsed / duration);
    }

    void step(float dt) noexcept {
        if (!active())
            return;
        elapsed += dt;
        if (elapsed >= duration) {
            elapsed = duration;
            prev = nullptr;
        }
    }

    void settle() noexcept {
        prev = nullptr;
        elapsed = duration = 0.0f;
    }
};

struct ScreenFade {
    u32 rgb = 0x000000u;
    float fromAlpha = 0.0f;
    float toAlpha = 0.0f;
    float elapsed = 0.0f;
    float duration = 0.0f;
    float currentAlpha = 0.0f;

    bool active() const noexcept { return duration > 0.0f && elapsed < duration; }

    void start(bool fadeOut, u32 colorRgb, float dur) noexcept {
        rgb = colorRgb & 0x00ffffffu;
        fromAlpha = fadeOut ? 0.0f : 1.0f;
        toAlpha = fadeOut ? 1.0f : 0.0f;
        if (dur <= 0.0f) {
            duration = 0.0f;
            elapsed = 0.0f;
            currentAlpha = toAlpha;
            return;
        }
        elapsed = 0.0f;
        duration = dur;
        currentAlpha = fromAlpha;
    }

    void step(float dt) noexcept {
        if (!active())
            return;
        elapsed += dt;
        if (elapsed >= duration) {
            elapsed = duration;
            currentAlpha = toAlpha;
        } else {
            const float t = applyEase(Ease::InOutQuad, elapsed / duration);
            currentAlpha = fromAlpha + (toAlpha - fromAlpha) * t;
        }
    }

    void settle() noexcept {
        if (active()) {
            elapsed = duration;
            currentAlpha = toAlpha;
        }
    }

    u32 overlayArgb() const noexcept { return withAlpha(rgb, currentAlpha); }
};

struct ShakeEffect {
    float ampX = 0.0f;
    float ampY = 0.0f;
    float elapsed = 0.0f;
    float duration = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;

    bool active() const noexcept { return duration > 0.0f && elapsed < duration; }

    void start(float ax, float ay, float dur) noexcept {
        if (dur <= 0.0f || (ax == 0.0f && ay == 0.0f)) {
            settle();
            return;
        }
        ampX = ax;
        ampY = ay;
        elapsed = 0.0f;
        duration = dur;
        offsetX = offsetY = 0.0f;
    }

    void step(float dt) noexcept {
        if (!active())
            return;
        elapsed += dt;
        if (elapsed >= duration) {
            settle();
            return;
        }
        const float u = elapsed / duration;
        const float decay = (1.0f - u) * (1.0f - u);
        const float wave = std::sin(u * 28.2743339f); // ~4.5 full cycles
        offsetX = ampX * decay * wave;
        offsetY = ampY * decay * std::sin(u * 31.4159265f);
    }

    void settle() noexcept {
        elapsed = duration = 0.0f;
        offsetX = offsetY = 0.0f;
    }
};

struct ActorMotion {
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float alpha = 1.0f;

    float fromX = 0.0f, toX = 0.0f;
    float fromY = 0.0f, toY = 0.0f;
    float fromA = 1.0f, toA = 1.0f;
    float elapsed = 0.0f;
    float duration = 0.0f;
    Ease ease = Ease::OutQuad;
    ShakeEffect shake{};

    bool active() const noexcept { return (duration > 0.0f && elapsed < duration) || shake.active(); }

    void reset() noexcept { *this = ActorMotion{}; }

    void startMove(float dx, float dy, float dur, Ease e, bool absolute) noexcept {
        fromX = offsetX;
        fromY = offsetY;
        fromA = alpha;
        toX = absolute ? dx : (offsetX + dx);
        toY = absolute ? dy : (offsetY + dy);
        toA = alpha;
        ease = e;
        if (dur <= 0.0f) {
            offsetX = toX;
            offsetY = toY;
            duration = elapsed = 0.0f;
            return;
        }
        elapsed = 0.0f;
        duration = dur;
    }

    void startAlpha(float targetAlpha, float dur, Ease e) noexcept {
        fromX = offsetX;
        fromY = offsetY;
        fromA = alpha;
        toX = offsetX;
        toY = offsetY;
        toA = targetAlpha < 0.0f ? 0.0f : (targetAlpha > 1.0f ? 1.0f : targetAlpha);
        ease = e;
        if (dur <= 0.0f) {
            alpha = toA;
            duration = elapsed = 0.0f;
            return;
        }
        elapsed = 0.0f;
        duration = dur;
    }

    void step(float dt) noexcept {
        if (duration > 0.0f && elapsed < duration) {
            elapsed += dt;
            if (elapsed >= duration) {
                elapsed = duration;
                offsetX = toX;
                offsetY = toY;
                alpha = toA;
            } else {
                const float t = applyEase(ease, elapsed / duration);
                offsetX = fromX + (toX - fromX) * t;
                offsetY = fromY + (toY - fromY) * t;
                alpha = fromA + (toA - fromA) * t;
            }
        }
        shake.step(dt);
    }

    void settle() noexcept {
        if (duration > 0.0f && elapsed < duration) {
            elapsed = duration;
            offsetX = toX;
            offsetY = toY;
            alpha = toA;
        }
        shake.settle();
    }
};

struct AnimationState {
    static constexpr int kMaxActors = 8;

    Crossfade bgFade{};
    Crossfade eventFade{};
    ScreenFade screenFade{};
    ShakeEffect cameraShake{};
    ActorMotion actors[kMaxActors]{};
    float waitLeft = 0.0f;
    float iconTime = 0.0f;

    void reset() noexcept { *this = AnimationState{}; }

    void stepIcon(float dt) noexcept {
        if (dt <= 0.0f)
            return;
        if (dt > 0.1f)
            dt = 0.1f;
        iconTime += dt;
        static constexpr float kIconPeriod = 0.8333333f; // sharedassets0 IconAnimation (50f @ 60fps)
        while (iconTime >= kIconPeriod)
            iconTime -= kIconPeriod;
    }

    float iconAlpha() const noexcept {
        // Real IconAnimation keyframes: 0.0s=1.0 -> 0.417s=0.0 -> 0.833s=1.0 (no vertical bob).
        static constexpr float kHalf = 0.4166667f;
        const float u = iconTime < kHalf ? (iconTime / kHalf) : ((0.8333333f - iconTime) / kHalf);
        return 1.0f - applyEase(Ease::InOutQuad, u);
    }

    bool active() const noexcept {
        if (bgFade.active() || eventFade.active() || screenFade.active() || cameraShake.active() ||
            waitLeft > 0.0f)
            return true;
        for (int i = 0; i < kMaxActors; ++i)
            if (actors[i].active())
                return true;
        return false;
    }

    void step(float dt) noexcept {
        if (dt <= 0.0f)
            return;
        if (dt > 0.1f)
            dt = 0.1f;
        bgFade.step(dt);
        eventFade.step(dt);
        screenFade.step(dt);
        cameraShake.step(dt);
        for (int i = 0; i < kMaxActors; ++i)
            actors[i].step(dt);
        if (waitLeft > 0.0f) {
            waitLeft -= dt;
            if (waitLeft < 0.0f)
                waitLeft = 0.0f;
        }
    }

    void settle() noexcept {
        bgFade.settle();
        eventFade.settle();
        screenFade.settle();
        cameraShake.settle();
        for (int i = 0; i < kMaxActors; ++i)
            actors[i].settle();
        waitLeft = 0.0f;
    }
};

} // namespace ocha::unity
