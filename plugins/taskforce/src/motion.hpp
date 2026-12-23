#pragma once
#include "variables.hpp"
#include "media.hpp"

namespace taskforce {
struct Point {
    double x = 0, y = 0;
    Point operator+(Point b) const { return {x + b.x, y + b.y}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y}; }
    Point operator*(double scalar) const { return {x * scalar, y * scalar}; }
};
struct Path {
    struct Knot {
        double time;
        Point value;
    };
    int type = 1;
    vector<Knot> knots;
    double duration() const { return knots.empty() ? 0 : knots.back().time; }
    bool add(int ms, int x, int y) {
        if (ms < 0 || ms > 600000 || knots.size() >= 256 || abs(x) > 100000 || abs(y) > 100000)
            return false;
        knots.push_back({duration() + ms, {double(x), double(y)}});
        return true;
    }
    Point sample(double time) const {
        if (knots.empty())
            return {};
        auto it = upper_bound(knots.begin(), knots.end(), time,
                              [](double ms, const Knot &k) { return ms < k.time; });
        if (it == knots.end())
            return knots.back().value;
        auto index = it - knots.begin();
        if (type == 0)
            return it->value;
        auto previous = index ? knots[index - 1] : Knot{0, {}};
        double interval = it->time - previous.time;
        double t = interval > 0 ? clamp((time - previous.time) / interval, 0., 1.) : 1.;
        Point a = previous.value, b = it->value;
        if (type == 1 || knots.size() == 1)
            return a + (b - a) * t;
        Point before = index > 1 ? knots[index - 2].value : a;
        Point after = it + 1 != knots.end() ? (it + 1)->value : b;
        if (type >= 2 && type <= 4) {
            // Three-point polynomial interpolation for the Newton/Neville passes.
            if (type == 4 || index == 0)
                return a * ((1 - t) * (2 - t) / 2) + b * (t * (2 - t)) + after * (t * (t - 1) / 2);
            return before * (t * (t - 1) / 2) + a * (1 - t * t) + b * (t * (1 + t) / 2);
        }
        if (type == 5 || type == 6) {
            Point c = type == 5 ? a : b;
            return a * ((1 - t) * (1 - t)) + c * (2 * t * (1 - t)) + b * (t * t);
        }
        // Zero-tension, zero-bias, continuous cubic tangent.
        Point m0 = (b - before) * .5, m1 = (after - a) * .5;
        return a * ((2 * t - 3) * t * t + 1) + m0 * ((t - 2) * t * t + t) +
               b * ((3 - 2 * t) * t * t) + m1 * ((t - 1) * t * t);
    }
};
struct Pass {
    map<int, Path> definitions;
    struct Animation {
        Path path;
        int mode;
    };
    vector<Animation> queue;
    double start = 0;
    void tween(double now, int ms, int x0, int y0, int x1, int y1, int type) {
        Path p;
        p.type = type;
        p.add(0, x0, y0);
        p.add(ms, x1, y1);
        queue = {{std::move(p), 1}};
        start = now;
    }
    bool play(double now, int slot, int mode, bool append) {
        auto it = definitions.find(slot);
        if (it == definitions.end() || it->second.knots.empty() || mode < 0 || mode > 3)
            return false;
        if (!append || queue.empty()) {
            queue.clear();
            start = now;
        }
        if (queue.size() >= 32 || (mode == 2 && !it->second.duration()))
            return false;
        if (mode)
            queue.push_back({it->second, mode});
        return true;
    }
    Point sample(double now) const {
        double time = max(now - start, 0.);
        for (auto &clip : queue) {
            double end = clip.path.duration();
            if (time < end || &clip == &queue.back()) {
                if (clip.mode == 2 && end > 0)
                    time = fmod(time, end);
                return clip.path.sample(time);
            }
            time -= end;
        }
        return {};
    }
    bool active(double now) const {
        double end = start;
        for (auto &clip : queue)
            end += clip.path.duration();
        return !queue.empty() && (now < end || queue.back().mode == 2);
    }
};
struct Layer {
    struct Patch {
        string key;
        int x, y;
        bool multiply;
    };
    vector<Patch> patches;
    string key;
    map<int, string> parts;
    int x = 0, y = 0, sx = 100, sy = 100, blend = 0, parent = -1;
    bool actor = false, video = false, loop = false, followPointer = false;
    int voicePass = -1;
    double movieSpeed = 1, passSpeed = 1, epoch = 0, offset = 0, videoStart = 0, videoOffset = 0;
    u32 generation = 0;
    Pass move, scale, alpha, frames;
    double clock(double now) const { return offset + (now - epoch) * passSpeed; }
    double movieClock(double now) const {
        return max(0., videoOffset + (now - videoStart) * movieSpeed);
    }
    bool active(double now) const {
        double t = clock(now);
        return video || move.active(t) || scale.active(t) || alpha.active(t) || frames.active(t);
    }
};
struct Costume {
    string folder, name, size, clothes;
    int x = 0, y = 0;
    string path(const string &face) const {
        return pathKey(folder + "/" + name + "/" + size + "/" + clothes + "/" + face);
    }
};
struct Layers : Variables {
    const Assets *game = nullptr;
    map<int, Layer> layers;
    map<int, Costume> costumes;
    string background;
    string missing;
    double time = 0;
    u32 generation = 0;
    bool resource(const string &file, Medium kind) {
        if (!file.empty() && game->inspect(file, kind))
            return true;
        missing = file;
        return false;
    }
    bool image(const string &file) { return resource(file, Medium::Image); }
    bool path(const string &src, string &name) {
        if (!quoted(src, name))
            return false;
        name = pathKey(std::move(name));
        return !name.empty();
    }
    bool layer(const string &op, const vector<string> &args) {
        if (args.empty())
            return false;
        int id;
        if (!integer(args[0], id, 0, 255))
            return false;
        size_t n = args.size();
        if (op == "layer_release" || op == "chara_off") {
            layers.erase(id);
            return n == 1;
        }
        int a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
        string name;
        if (op == "chara_name" || op == "chara_folder" || op == "chara_clothes" ||
            op == "chara_size") {
            if (n < 2 || !path(args[1], name))
                return false;
            auto &actor = costumes[id];
            if (op == "chara_name")
                actor.name = name;
            if (op == "chara_folder")
                actor.folder = name;
            if (op == "chara_clothes")
                actor.clothes = name;
            if (op == "chara_size") {
                actor.size = name;
                return n == 4 && numbers(args, 2, actor.x, actor.y) && abs(actor.x) <= 8192 &&
                       abs(actor.y) <= 8192;
            }
            return n == 2;
        }
        if (op == "layer_load" || op == "layer_movie_load" || op == "chara_auto" || op == "chara") {
            if (n < 2 || !path(args[1], name))
                return false;
            Layer layer;
            layer.actor = op == "chara_auto" || op == "chara";
            if (op == "chara_auto") {
                if (n != 2 || !costumes.contains(id))
                    return false;
                const auto &def = costumes.at(id);
                name = def.path(name);
                layer.x = def.x;
                layer.y = def.y;
            }
            if (op == "layer_movie_load") {
                if (n != 3 || !integer(args[2], a, 1, 2) || !resource(name, Medium::Movie))
                    return false;
                layer.video = true;
                layer.videoStart = time;
                layer.loop = a == 2;
            } else {
                if (n == 4) {
                    if (!numbers(args, 2, layer.x, layer.y) || abs(layer.x) > 8192 ||
                        abs(layer.y) > 8192)
                        return false;
                } else if (n != 2)
                    return false;
                if (!image(name))
                    return false;
            }
            layer.key = std::move(name);
            layer.generation = ++generation;
            layers[id] = std::move(layer);
            return true;
        }
        if (layers.size() >= 128 && !layers.contains(id))
            return false;
        auto &v = layers[id];
        double now = v.clock(time);
        if (op == "layer_load_parts") {
            if (n != 3 || !integer(args[1], a, 0, 255) || !path(args[2], name) || !image(name))
                return false;
            v.parts[a] = name;
            return true;
        }
        if (op == "layer_load_overlap" || op == "layer_load_paste" ||
            op == "layer_load_paste_mul") {
            if (n < 2 || !path(args[1], name) || !image(name) || v.patches.size() >= 128)
                return false;
            if (op == "layer_load_overlap") {
                if (n != 2)
                    return false;
            } else if (n != 4 || !numbers(args, 2, a, b) || abs(a) > 8192 || abs(b) > 8192)
                return false;
            v.patches.push_back({std::move(name), a, b, op == "layer_load_paste_mul"});
            return true;
        }
        if (op == "layer_position" || op == "layer_position_set")
            return n == 3 && numbers(args, 1, v.x, v.y) && abs(v.x) <= 65535 && abs(v.y) <= 65535;
        if (op == "layer_scale_set")
            return n == 3 && numbers(args, 1, v.sx, v.sy) && abs(v.sx) <= 4096 && abs(v.sy) <= 4096;
        if (op == "layer_drawmode_set")
            return n == 2 && integer(args[1], v.blend, 0, 2);
        if (op == "layer_lockmouse_set") {
            if (n != 2 || !integer(args[1], a, 0, 1))
                return false;
            v.followPointer = a != 0;
            return true;
        }
        if (op == "layer_anime_lipsync") {
            if (n != 3 || !integer(args[1], a, 0, 31) || !integer(args[2], b, 0, 1) ||
                !v.frames.definitions.contains(a))
                return false;
            v.voicePass = b ? a : -1;
            return true;
        }
        if (op == "layer_reference_set") {
            if (n != 2 || !integer(args[1], v.parent, -1, 255))
                return false;
            int j = v.parent;
            for (int depth = 0; j >= 0 && layers.contains(j); ++depth) {
                if (j == id || depth >= 32)
                    return false;
                j = layers.at(j).parent;
            }
            return true;
        }
        if (op == "layer_movie_speed_set" || op == "layer_allpass_speed") {
            if (n != 2 || !integer(args[1], a, 0, 1600))
                return false;
            if (op == "layer_movie_speed_set") {
                v.videoOffset = v.movieClock(time);
                v.videoStart = time;
                v.movieSpeed = a * .01;
            } else {
                v.offset = now;
                v.epoch = time;
                v.passSpeed = a * .01;
            }
            return true;
        }
        if (op == "layer_move" || op == "layer_scale") {
            if (n != 7 || !numbers(args, 1, a, b, c, d, e, f) || a < 0 || a > 600000 || f < 0 ||
                f > 7 || max({abs(b), abs(c), abs(d), abs(e)}) > 65535)
                return false;
            (op == "layer_move" ? v.move : v.scale).tween(now, a, b, c, d, e, f);
            return true;
        }
        if (op == "layer_alpha") {
            if (n != 5 || !numbers(args, 1, a, b, c, d) || a < 0 || a > 600000 || abs(b) > 255 ||
                abs(c) > 255 || d < 0 || d > 7)
                return false;
            v.alpha.tween(now, a, b, 0, c, 0, d);
            return true;
        }
        Pass *pass = nullptr;
        if (op.starts_with("layer_movepass_"))
            pass = &v.move;
        if (op.starts_with("layer_scalepass_"))
            pass = &v.scale;
        if (op.starts_with("layer_anime_"))
            pass = &v.frames;
        if (!pass || n < 2 || !integer(args[1], a, 0, 31))
            return false;
        auto mode = op.substr(op.rfind('_') + 1);
        if (mode == "init" && n == 2) {
            pass->definitions.erase(a);
            return true;
        }
        auto &clip = pass->definitions[a];
        if (mode == "type")
            return n == 3 && integer(args[2], clip.type, 0, 7);
        if (mode == "add") {
            if (pass == &v.frames) {
                clip.type = 0;
                return n == 4 && numbers(args, 2, b, c) && c >= 0 && c <= 255 && clip.add(b, c, 0);
            }
            return n == 5 && numbers(args, 2, b, c, d) && clip.add(b, c, d);
        }
        if (mode == "play" || mode == "push")
            return n == 3 && integer(args[2], b, 0, 3) && pass->play(now, a, b, mode == "push");
        return false;
    }
};
} // namespace taskforce
