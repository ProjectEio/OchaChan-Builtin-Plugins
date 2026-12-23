#pragma once
#include "json_mini.hpp"
#include <deque>
#include <random>

namespace construct {
using namespace ocha::playback;
using Json = json_mini::Value;
inline const Json &get(const Json &o, string_view key) {
    static const Json nil;
    auto v = o.get(key);
    return v ? *v : nil;
}
inline string str(const Json &o, string_view key) { return get(o, key).str(); }
inline double number(const Json &o, string_view key) { return get(o, key).n; }
inline u32 rgb(const Json &v) {
    if (v.arr.size() < 3)
        return 0xffffffff;
    auto byte = [](double c) { return u32(clamp(c, 0., 1.) * 255 + .5); };
    return 0xff000000 | (byte(v.arr[0].n) << 16) | (byte(v.arr[1].n) << 8) | byte(v.arr[2].n);
}
struct Point {
    double x = 0, y = 0;
};
struct Object : Point {
    string type, image, text, target;
    double width = 0, height = 0, ox = 0, oy = 0, angle = 0, delay = 0, limit = 0;
    double flash = 0, on = 0, off = 0, font = 12;
    u32 color = 0xffffffff;
    int layer = 0, z = 0;
    bool visible = true, dead = false;
    deque<Point> track;
    bool overlaps(const Object &b) const {
        double dx = x - ox * width - b.x + b.ox * b.width,
               dy = y - oy * height - b.y + b.oy * b.height;
        return dx < b.width - 1e-6 && dx > -width + 1e-6 && dy < b.height - 1e-6 &&
               dy > -height + 1e-6;
    }
    void follow(const Object &b) {
        if (track.empty() || track.front().x != b.x || track.front().y != b.y)
            track.push_front({b.x, b.y});
        if (track.size() > 2048)
            track.pop_back();
        double distance = 0;
        Point p = track.front(), next = p;
        for (size_t i = 1; i < track.size(); ++i) {
            auto q = track[i];
            auto step = hypot(q.x - p.x, q.y - p.y);
            if (distance < delay && step > 0) {
                auto t = min(1., (delay - distance) / step);
                next = {p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t};
            }
            distance += step;
            p = q;
            if (distance >= max(delay, limit)) {
                track.resize(i + 1);
                break;
            }
        }
        x = next.x;
        y = next.y;
    }
};
struct Layout {
    int width = 0, height = 0;
    u32 background = 0xff000000;
    vector<Object> initial, objects;
    unordered_map<string, double> defaults, variables;
    Json sheet;
    mt19937 random{random_device{}()};
    bool valid = true;
    Object *first(const string &type) {
        for (auto &o : objects)
            if (!o.dead && o.type == type)
                return &o;
        return nullptr;
    }
    struct Expression {
        Layout &layout;
        const Object *self;
        const char *p;
        void spaces() {
            while (*p == ' ' || *p == '\t')
                ++p;
        }
        bool eat(char c) {
            spaces();
            if (*p != c)
                return false;
            ++p;
            return true;
        }
        double error() {
            layout.valid = false;
            return 0;
        }
        double atom(int depth) {
            if (depth > 32)
                return error();
            if (eat('-'))
                return -atom(depth + 1);
            if (eat('(')) {
                double n = expr(depth + 1);
                return eat(')') ? n : error();
            }
            if (isdigit((unsigned char)*p) || *p == '.') {
                char *end = nullptr;
                auto n = strtod(p, &end);
                if (end == p || !isfinite(n))
                    return error();
                p = end;
                return n;
            }
            auto start = p;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '.')
                ++p;
            string name = lower(string(start, p));
            if (name.empty())
                return error();
            if (eat('(')) {
                double a = expr(depth + 1);
                bool two = eat(',');
                double b = two ? expr(depth + 1) : 0;
                if (!eat(')'))
                    return error();
                if (name == "random")
                    return (two ? a : 0) +
                           (two ? b - a : a) * generate_canonical<double, 32>(layout.random);
                if (name == "min" && two)
                    return min(a, b);
                if (name == "max" && two)
                    return max(a, b);
                if (name == "floor")
                    return floor(a);
                if (name == "ceil")
                    return ceil(a);
                if (name == "round")
                    return round(a);
                if (name == "abs")
                    return fabs(a);
                return error();
            }
            if (name == "true")
                return 1;
            if (name == "false")
                return 0;
            if (name == "layoutwidth")
                return layout.width;
            if (name == "layoutheight")
                return layout.height;
            auto it = layout.variables.find(name);
            if (it != layout.variables.end())
                return it->second;
            auto dot = name.find('.');
            if (dot == string::npos)
                return error();
            auto type = name.substr(0, dot), field = name.substr(dot + 1);
            auto obj = type == "self" ? self : layout.first(type);
            if (!obj)
                return error();
            if (field == "x")
                return obj->x;
            if (field == "y")
                return obj->y;
            if (field == "angle")
                return obj->angle;
            if (field == "width")
                return obj->width;
            if (field == "height")
                return obj->height;
            if (field == "follow.delay")
                return obj->delay;
            if (field == "follow.maxdelay")
                return obj->limit;
            return error();
        }
        double product(int depth) {
            double n = atom(depth);
            for (;;) {
                if (eat('*'))
                    n *= atom(depth);
                else if (eat('/')) {
                    auto d = atom(depth);
                    if (!d)
                        return error();
                    n /= d;
                } else
                    return n;
            }
        }
        double expr(int depth = 0) {
            double n = product(depth);
            for (;;) {
                if (eat('+'))
                    n += product(depth);
                else if (eat('-'))
                    n -= product(depth);
                else
                    return n;
            }
        }
    };
    double eval(const string &source, const Object *self = nullptr) {
        if (source.size() > 1024) {
            valid = false;
            return 0;
        }
        Expression parser{*this, self, source.c_str()};
        auto n = parser.expr();
        parser.spaces();
        return *parser.p || !isfinite(n) || fabs(n) > 1e8 ? parser.error() : n;
    }
    bool load(const Resources &arc, const string &entry) {
        auto read = [&](const string &file, Json &out) {
            auto data = arc.read(file, 2u << 20);
            return !data.empty() && json_mini::parse({(const char *)data.data(), data.size()}, out);
        };
        Json project, layout;
        if (!read(entry, project) || str(project, "runtime") != "c3")
            return false;
        auto name = str(project, "firstLayout");
        auto &layouts = get(get(project, "layouts"), "items");
        if (name.empty() && layouts.at(0))
            name = layouts.at(0)->str();
        if (name.empty() || !read("layouts/" + name + ".json", layout) ||
            !read("eventSheets/" + str(layout, "eventSheet") + ".json", sheet))
            return false;
        width = int(clamp(number(layout, "width"), 0., 16385.));
        height = int(clamp(number(layout, "height"), 0., 16385.));
        if (!width || !height || width > 16384 || height > 16384)
            return false;
        unordered_map<string, string> types;
        int layerIndex = 0;
        for (auto &layer : get(layout, "layers").arr) {
            if (layer.get("isInitiallyVisible") && !get(layer, "isInitiallyVisible").b)
                continue;
            if (!get(layer, "isTransparent").b)
                background = rgb(get(layer, "backgroundColor"));
            for (auto &instance : get(layer, "instances").arr) {
                if (initial.size() >= 512)
                    return false;
                auto &w = get(instance, "world"), &p = get(instance, "properties");
                Object o;
                o.type = lower(str(instance, "type"));
                if (o.type.empty())
                    return false;
                if (!types.count(o.type)) {
                    Json info;
                    if (!read("objectTypes/" + o.type + ".json", info))
                        return false;
                    types[o.type] = str(info, "plugin-id");
                }
                o.layer = layerIndex;
                o.z = int(initial.size());
                o.x = number(w, "x");
                o.y = number(w, "y");
                o.ox = number(w, "originX");
                o.oy = number(w, "originY");
                o.width = number(w, "width");
                o.height = number(w, "height");
                o.angle = number(w, "angle") * 180 / 3.141592653589793;
                if (!(o.width > 0 && o.width <= 65536 && o.height > 0 && o.height <= 65536 &&
                      abs(o.x) < 1e7 && abs(o.y) < 1e7 && abs(o.ox) <= 10 && abs(o.oy) <= 10 &&
                      abs(o.angle) < 1e7))
                    return false;
                o.visible = !p.get("initially-visible") || get(p, "initially-visible").b;
                if (types[o.type] == "Sprite") {
                    auto frame = number(p, "initial-frame");
                    if (frame < 0 || frame > 999)
                        return false;
                    auto file = o.type + "-" + lower(str(p, "initial-animation")) + "-" +
                                to_string(int(frame) + 1000).substr(1);
                    for (auto ext : {".png", ".webp", ".jpg", ".bmp"})
                        if (arc.find("images/" + file + ext)) {
                            o.image = "images/" + file + ext;
                            break;
                        }
                    if (o.image.empty())
                        return false;
                    o.color = rgb(get(w, "color"));
                } else if (types[o.type] == "Text") {
                    o.text = str(p, "text");
                    if (auto size = p.get("size")) {
                        if (size->type != Json::Number) return false;
                        o.font = clamp(size->n, 1., 256.);
                    }
                    o.font *= 4. / 3.;
                    o.color = rgb(get(p, "color"));
                } else
                    return false;
                for (auto &[behavior, settings] : get(instance, "behaviors").obj) {
                    if (behavior == "Follow") {
                        auto &props = get(settings, "properties");
                        if (str(props, "mode") != "distance")
                            return false;
                        o.delay = number(props, "delay");
                        o.limit = number(props, "max-delay");
                    } else if (behavior != "Flash")
                        return false;
                }
                initial.push_back(std::move(o));
            }
            ++layerIndex;
        }
        return !initial.empty() && !get(sheet, "events").arr.empty();
    }
};
} // namespace construct
