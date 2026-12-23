#pragma once
#include "player.hpp"
#include "runtime/native_output.hpp"
namespace djsystem {
struct Screen {
    ocha::runtime::Output output;
    int width = 800, height = 600;
    float dx = 160, dy = 0, scale = 1.2f;
    struct Cached {
        Image pic;
        unsigned stamp;
    };
    map<string, Cached> cache;
    size_t budget = 0;
    unsigned stamp = 0;
    void clear() {
        output.detach();
        output.pixels.clear();
        cache.clear();
        budget = stamp = 0;
    }
    bool setup(const Program &game) {
        size_t area = 0;
        for (auto &c : game.code) {
            if (c.op != Op::SetImage || game.types[c.slot] != Kind::Graphic)
                continue;
            auto [w, h] = game.images.at(c.data);
            if (w * h > area) {
                width = int(w);
                height = int(h);
                area = w * h;
            }
        }
        if (!area) {
            width = 800;
            height = 600;
        }
        scale = min(1280.f / width, 720.f / height);
        dx = (1280 - width * scale) * .5f;
        dy = (720 - height * scale) * .5f;
        return output.resize(width, height);
    }
    const Image *get(const Program &game, const string &key) {
        auto it = cache.find(key);
        if (it == cache.end()) {
            auto src = game.files.find(key);
            if (src == game.files.end())
                return nullptr;
            Image image;
            if (!picture(src->second.read(), image))
                return nullptr;
            size_t pixels = image.rgba.size();
            while (!cache.empty() && budget + pixels > 16u << 20) {
                auto oldest =
                    min_element(cache.begin(), cache.end(), [](const auto &a, const auto &b) {
                        return a.second.stamp < b.second.stamp;
                    });
                budget -= oldest->second.pic.rgba.size();
                cache.erase(oldest);
            }
            budget += pixels;
            it = cache.emplace(key, Cached{std::move(image), 0}).first;
        }
        it->second.stamp = ++stamp;
        return &it->second.pic;
    }
    static u32 blend(u32 dst, u32 src, unsigned alpha) {
        if (alpha == 0)
            return dst;
        if (alpha >= 255)
            return src | 0xff000000u;
        auto mix = [=](int shift) {
            return ((((src >> shift) & 255) * alpha + ((dst >> shift) & 255) * (255 - alpha) +
                     127) /
                    255)
                   << shift;
        };
        return 0xff000000u | mix(0) | mix(8) | mix(16);
    }
    void box(int x, int y, int w, int h, u32 color, int opacity) {
        for (int j = max(0, y); j < min(height, y + h); ++j) {
            for (int i = max(0, x); i < min(width, x + w); ++i) {
                auto &dst = output.pixels[j * width + i];
                dst = blend(dst, color, opacity);
            }
        }
    }
    void blit(const Image &pic, int x, int y, int opacity, bool key = false, int blind = 0,
              double phase = 0, int sx = 0, int sy = 0, int w = 0, int h = 0) {
        if (opacity <= 0)
            return;
        if (!w)
            w = int(pic.w) - sx;
        if (!h)
            h = int(pic.h) - sy;
        if (sx < 0 || sy < 0 || sx + w > int(pic.w) || sy + h > int(pic.h))
            return;
        for (int j = max(0, -y); j < min(h, height - y); ++j) {
            auto src = pic.rgba.data() + (sy + j) * pic.w + sx;
            int cutoff = 0;
            if (blind) {
                double wave = .14 * sin(6.2831853 * j / max(1, blind));
                cutoff = int(clamp(phase * 1.28 - .14 + wave, 0., 1.) * blind);
            }
            for (int i = max(0, -x); i < min(w, width - x); ++i) {
                if (blind && i % blind < cutoff)
                    continue;
                auto rgba = src[i];
                if (key && !(rgba & 0xffffffu))
                    continue;
                auto &dst = output.pixels[(j + y) * width + i + x];
                dst = blend(dst, rgba, ((rgba >> 24) * opacity + 127) / 255);
            }
        }
    }
    struct Pose {
        int x, y, a;
    };
    static Pose pose(const Layer &l, double t) {
        auto mix = [&](int a, int b) { return int(lround(a + (b - a) * t)); };
        return {mix(l.fromX, l.x), mix(l.fromY, l.y), mix(l.fromAlpha, l.opacity)};
    }
    static string visibleText(const Layer &l, double time) {
        if (!l.scroll)
            return l.text;
        size_t end = 0, count = size_t(max(0., time - l.since) / l.scroll);
        while (end < l.text.size() && count) {
            ++end;
            while (end < l.text.size() && (u8(l.text[end]) & 192) == 128)
                ++end;
            --count;
        }
        return l.text.substr(0, end);
    }
    bool stage(const Player &vm, ocha_session env, bool pixels) {
        if (pixels)
            fill(output.pixels.begin(), output.pixels.end(), 0xff000000u);
        auto &data = *vm.game;
        vector<int> order;
        for (size_t i = 0; i < vm.layers.size(); ++i)
            if (vm.layers[i].visible)
                order.push_back(int(i));
        stable_sort(order.begin(), order.end(),
                    [&](int a, int b) { return vm.layers[a].z < vm.layers[b].z; });
        double t = vm.fraction();
        for (size_t j = 0; j < order.size(); ++j) {
            int i = order[j];
            const auto &l = vm.layers[i];
            auto [x, y, alpha] = pose(l, t);
            if (data.types[i] == Kind::Text) {
                // Text is submitted after the native surface. Apply the alpha of
                // covering panels first so the title also fades under the curtain.
                for (size_t k = j + 1; k < order.size(); ++k) {
                    auto &over = vm.layers[order[k]];
                    if (over.asset.empty())
                        continue;
                    auto [ox, oy, a] = pose(over, t);
                    auto dim = data.images.at(over.asset);
                    if (x >= ox && y >= oy && x < ox + int(dim.first) && y < oy + int(dim.second))
                        alpha = alpha * (255 - a) / 255;
                }
                auto visible = visibleText(l, vm.time);
                if (env && alpha && !visible.empty())
                    label(env, visible, x, y, l.size, l.edge - x, (u32(alpha) << 24) | 0xffffffu);
                continue;
            }
            if (!pixels || !alpha)
                continue;
            auto image = get(data, l.asset);
            if (!image)
                return false;
            blit(*image, x, y, alpha, data.types[i] == Kind::Object, l.blind, t);
        }
        return true;
    }
    void label(ocha_session env, const string &s, int x, int y, int size, int w,
               u32 color = 0xffffffff, bool center = false) const {
        if (!s.empty() && w > 0)
            ocha_draw_text(env, center, dx + x * scale, dy + y * scale, size * scale, w * scale,
                           color, s.c_str());
    }
};
} // namespace djsystem
