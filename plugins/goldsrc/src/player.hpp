#pragma once
#include "level.hpp"
#include "runtime/native_output.hpp"
#include "runtime/inputs.hpp"

namespace goldsrc {
struct Raster {
    static constexpr int w = 480, h = 270;
    ocha::runtime::Output out;
    vector<float> depth;
    struct Point {
        float x, y, z, u, v;
        Point blend(Point b, float t) const {
            return {x + t * (b.x - x), y + t * (b.y - y), z + t * (b.z - z), u + t * (b.u - u),
                    v + t * (b.v - v)};
        }
        void project() {
            z = 1 / z;
            x = w * .5f * (1 + x * z);
            y = h * .5f - y * w * .5f * z;
            u *= z;
            v *= z;
        }
    };
    void triangle(const Texture &image, Point a, Point b, Point c) {
        float dx = b.x - a.x, dy = b.y - a.y, ex = c.x - a.x, ey = c.y - a.y;
        float det = dx * ey - ex * dy;
        if (abs(det) < .001f)
            return;
        int left = max(0, int(floorf(min({a.x, b.x, c.x})))),
            right = min(w, int(ceilf(max({a.x, b.x, c.x}))));
        int top = max(0, int(floorf(min({a.y, b.y, c.y})))),
            bottom = min(h, int(ceilf(max({a.y, b.y, c.y}))));
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                float px = x + .5f - a.x, py = y + .5f - a.y;
                float j = (px * ey - py * ex) / det, k = (py * dx - px * dy) / det, i = 1 - j - k;
                if (i < 0 || j < 0 || k < 0)
                    continue;
                float z = i * a.z + j * b.z + k * c.z;
                int offset = y * w + x;
                if (z <= depth[offset])
                    continue;
                depth[offset] = z;
                out.pixels[offset] = image.sample((i * a.u + j * b.u + k * c.u) / z,
                                                  (i * a.v + j * b.v + k * c.v) / z);
            }
        }
    }
    void render(const Level &level, const State &state) {
        if (!out.attached)
            return;
        depth.assign(w * h, 0);
        fill(out.pixels.begin(), out.pixels.end(), 0xff000000);
        const float yaw = state.yaw * .01745329252f;
        Vec forward{cosf(yaw), sinf(yaw), 0}, right{forward.y, -forward.x, 0},
            eye = state.pos + Vec{0, 0, 28};
        vector<Point> poly;
        for (auto &face : level.faces) {
            auto camera = [&](Vec v) {
                Vec r = v - eye;
                return Point{r.dot(right), r.z, r.dot(forward), v.dot(face.s) + face.su,
                             v.dot(face.t) + face.tv};
            };
            poly.clear();
            // Clip in camera space before dividing texture coordinates by depth.
            auto last = camera(face.points.back());
            for (auto vertex : face.points) {
                auto p = camera(vertex);
                if ((last.z >= 1) != (p.z >= 1)) {
                    auto hit = last.blend(p, (1 - last.z) / (p.z - last.z));
                    hit.z = 1;
                    poly.push_back(hit);
                }
                if (p.z >= 1)
                    poly.push_back(p);
                last = p;
            }
            for (auto &p : poly)
                p.project();
            for (size_t j = 2; j < poly.size(); ++j)
                triangle(level.textures[face.tex], poly[0], poly[j - 1], poly[j]);
        }
        out.present();
    }
};
struct Runtime {
    Level level;
    Raster view;
    State player;
    bool paused = false, finished = false;
    unsigned keys = 0, moved = 0;
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".bsp"))
            return ocha_index_only(env, "GoldSrc 的 WAD 是纹理库，需要 BSP30 地图");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        auto files = ocha_list_files(env, ".bsp");
        char file[1025];
        while (ocha_next_path(&files, file, sizeof(file)) > 0)
            if (entry != file && string_view(file).starts_with(base))
                return ocha_index_only(env, "需要单独的 BSP30 地图");
        level = {};
        auto path = string(ocha_data_dir(env)) + "/" + entry;
        auto bytes = fileSize(path);
        if (bytes > 64u << 20 || !level.load(Entry{path, 0, u32(bytes)}.read(64u << 20)))
            return ocha_index_only(env, "需要 BSP30 静态世界、内嵌纹理、站立碰撞树和单人出生点");
        ocha_set(env, OCHA_FIELD_RUNTIME, "GoldSrc BSP30");
        return OCHA_READY;
    }
    void restart(ocha_session env) {
        player = level.spawn;
        keys = moved = 0;
        finished = false;
        if (!level.title.empty())
            ocha_notify(env, OCHA_NOTICE_MESSAGE, level.title.c_str());
    }
    int onStart(ocha_session env, ocha_event) {
        paused = false;
        restart(env);
        ocha::runtime::navigationInputs(env);
        ocha_input(env, OCHA_ACT_UP, OCHA_DEV_KEY, "KeyW", "前进");
        ocha_input(env, OCHA_ACT_DOWN, OCHA_DEV_KEY, "KeyS", "后退");
        ocha_input(env, 20, OCHA_DEV_KEY, "KeyA", "左移");
        ocha_input(env, 21, OCHA_DEV_KEY, "KeyD", "右移");
        ocha_ui(env, {ocha_button(OCHA_ACT_LEFT, "左转"), ocha_button(OCHA_ACT_UP, "前进"),
                      ocha_button(OCHA_ACT_RIGHT, "右转"), ocha_button(OCHA_ACT_DOWN, "后退"),
                      ocha_button(OCHA_ACT_CONFIRM, "跳跃"), ocha_button(OCHA_ACT_QSAVE, "快存"),
                      ocha_button(OCHA_ACT_QLOAD, "快读")});
        if (!view.out.resize(Raster::w, Raster::h) ||
            !view.out.attach(env, ocha_window(env), false))
            return -1;
        view.render(level, player);
        return ocha_request_frames(env, true);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!view.out.attach(env, e->window, paused))
            return -1;
        view.render(level, player);
        return 0;
    }
    void move(ocha_session env, float dt, unsigned mask) {
        if (finished)
            return;
        auto down = [&](int action) { return int((mask >> action) & 1); };
        float turn = down(OCHA_ACT_LEFT) - down(OCHA_ACT_RIGHT);
        player.yaw = fmodf(player.yaw + turn * 150 * dt, 360.f);
        float yaw = player.yaw * .01745329252f;
        Vec forward{cosf(yaw), sinf(yaw), 0}, right{forward.y, -forward.x, 0};
        Vec dir = forward * float(down(OCHA_ACT_UP) - down(OCHA_ACT_DOWN)) +
                  right * float(down(21) - down(20));
        dir = dir * (240.f / sqrtf(max(1.f, dir.dot(dir))));
        // Small substeps keep the player from crossing thin walls and triggers.
        int steps = max(1, int(ceilf(dt * 1024)));
        dt /= steps;
        for (int i = 0; i < steps; ++i) {
            auto &p = player.pos;
            auto slide = [&](Vec delta) {
                if (!level.open(p + delta))
                    return false;
                p = p + delta;
                return true;
            };
            slide({dir.x * dt, 0, 0});
            slide({0, dir.y * dt, 0});
            player.vz = max(-1000.f, player.vz - 800 * dt);
            if (!slide({0, 0, player.vz * dt}))
                player.vz = 0;
            for (auto &e : level.exits) {
                if (p.x + 16 < e.low.x || p.x - 16 > e.high.x || p.y + 16 < e.low.y ||
                    p.y - 16 > e.high.y || p.z + 36 < e.low.z || p.z - 36 > e.high.z)
                    continue;
                finished = true;
                keys = moved = 0;
                ocha_notify(env, OCHA_NOTICE_MESSAGE, e.section.c_str());
                return;
            }
        }
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (!paused && !finished && e->dt > 0) {
            auto before = player;
            moved |= keys;
            move(env, min(.1f, e->dt), keys);
            if (before.pos.x != player.pos.x || before.pos.y != player.pos.y ||
                before.pos.z != player.pos.z || before.yaw != player.yaw)
                view.render(level, player);
        }
        return 0;
    }
    int action(ocha_session env, int id, bool press) {
        if (paused)
            return 0;
        if ((id >= OCHA_ACT_UP && id <= OCHA_ACT_RIGHT) || id == 20 || id == 21) {
            auto bit = 1u << id;
            if (press) {
                keys |= bit;
                return 0;
            }
            if (!(moved & bit))
                move(env, .1f, bit);
            keys &= ~bit;
            moved &= ~bit;
        } else if (!press) {
            if (id == OCHA_ACT_CONFIRM) {
                if (finished)
                    restart(env);
                else if (!level.open(player.pos - Vec{0, 0, 1}))
                    player.vz = 268;
            } else if (id == OCHA_ACT_QSAVE && !finished) {
                bool ok = ocha::runtime::writeSaveFile(ocha_save_dir(env), "goldsrc", &player,
                                                       sizeof(player));
                ocha_notify(env, OCHA_NOTICE_MESSAGE, ok ? "已保存位置" : "位置保存失败");
            } else if (id == OCHA_ACT_QLOAD) {
                State saved;
                if (ocha::runtime::loadSaveFile(ocha_save_dir(env), "goldsrc", &saved,
                                                sizeof(saved)) &&
                    saved.signature == level.spawn.signature && level.open(saved.pos) &&
                    abs(saved.yaw) <= 65536 && abs(saved.vz) <= 1000) {
                    player = saved;
                    finished = false;
                    keys = moved = 0;
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "已恢复位置");
                } else
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "没有匹配此地图的存档");
            }
        }
        view.render(level, player);
        return 0;
    }
    int onInput(ocha_session env, ocha_event e) {
        return action(env, e->action, e->phase != OCHA_PHASE_UP);
    }
    int onTouch(ocha_session env, ocha_event e) {
        int id = e->x < 400   ? OCHA_ACT_LEFT
                 : e->x > 880 ? OCHA_ACT_RIGHT
                 : e->y < 180 ? OCHA_ACT_CONFIRM
                 : e->y > 540 ? OCHA_ACT_DOWN
                              : OCHA_ACT_UP;
        return action(env, id, false);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        keys = moved = 0;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return ocha_request_frames(env, true);
    }
    int onStop(ocha_session env, ocha_event) {
        view.out.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace goldsrc
