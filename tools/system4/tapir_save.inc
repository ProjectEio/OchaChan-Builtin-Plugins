/* SPDX-License-Identifier: GPL-2.0-or-later
 * Supplemental AHQS chunk for standalone TapirEngine draw plugins. Ordinary SACT
 * snapshots deliberately skip draw plugins. PartsEngine saves its own 3D layers.
 * This runs on xsystem4's VM/GL thread at the existing quicksave safe point. */
#include "hll/iarray.h"
#include "sprite.h"
#include "reign.h"

static bool tapir_legacy_map(struct rsave *save)
{
    if (!game_rance8 || !save)
        return false;
    for (int i = 0; i < save->nr_return_records; ++i) {
        const char *name = save->return_records[i].caller_func;
        if (name && (!strcmp(name, "T_Map@run") || !strcmp(name, "T_Map@exec")))
            return true;
    }
    return false;
}

static bool tapir_pack(struct qs_chunk *chunks, int *count)
{
    struct iarray_writer w;
    iarray_init_writer(&w, "TAP2");
    unsigned start = w.size;
    for (int i = 0; i < RE_MAX_PLUGINS; i++) {
        struct RE_plugin *p = RE_get_plugin(i);
        if (!p || p->version != RE_TAPIR_PLUGIN)
            continue;
        struct sact_sprite *sp = p->renderer ? sact_try_get_sprite(p->sprite) : NULL;
        if (p->renderer && (!sp || sp->plugin != &p->plugin)) {
            iarray_free_writer(&w);
            return false;
        }
        iarray_write(&w, i);
        iarray_write(&w, p->resume_show_sprite);
        iarray_write(&w, p->thread_loading_mode);
        iarray_write(&w, !!sp);
        if (sp) {
            iarray_write(&w, sp->no);
            iarray_write_rectangle(&w, &sp->rect);
            iarray_write_rectangle(&w, &sp->surface_area);
            iarray_write(&w, sp->sp.z);
            iarray_write(&w, sp->sp.z2);
            iarray_write(&w, sp->sp.hidden);
            iarray_write(&w, sp->blend_rate);
            iarray_write(&w, sp->draw_method);
            iarray_write_color(&w, &sp->multiply_color);
            iarray_write_color(&w, &sp->add_color);
        }
        RE_plugin_save(p, &w);
        for (int j = 0; j < 4; j++)
            iarray_write_float(&w, p->glare_params[j]);
        for (int j = 0; j < p->nr_instances; j++) {
            struct RE_instance *inst = p->instances[j];
            if (!inst || (inst->advance_blend && inst->fresnel_rate == 0.f))
                continue;
            iarray_write(&w, j);
            iarray_write(&w, inst->advance_blend);
            iarray_write_float(&w, inst->fresnel_rate);
        }
        iarray_write(&w, -1);
    }
    if (w.size == start) {
        iarray_free_writer(&w);
        return true;
    }
    size_t size;
    uint8_t *data = iarray_to_buffer(&w, &size);
    iarray_free_writer(&w);
    return qs_add_chunk(chunks, count, "TAPR", data, size);
}

static void tapir_clear(void)
{
    for (int i = 0; i < RE_MAX_PLUGINS; i++) {
        struct RE_plugin *p = RE_get_plugin(i);
        if (p && p->version == RE_TAPIR_PLUGIN)
            ReignEngine_ReleasePlugin(i);
    }
}

static bool tapir_unpack(const uint8_t *data, size_t length, bool restore)
{
    if (!data)
        return length == 0;
    if (!length || length > 32 * 1024 * 1024 || length % 4)
        return false;
    struct page *page = qs_bytes_to_page(data, length);
    struct iarray_reader r;
    bool extended = length >= 20 && data[12] == '2';
    bool ok = iarray_init_reader(&r, page, extended ? "TAP2" : "TAP1");
    int previous = -1;
    int ids[RE_MAX_PLUGINS], used = 0;
    while (ok && !iarray_end(&r)) {
        int handle = iarray_read(&r);
        if (handle <= previous || handle >= RE_MAX_PLUGINS) {
            ok = false;
            break;
        }
        previous = handle;
        bool visible = iarray_read(&r);
        bool threaded = iarray_read(&r);
        bool bound = iarray_read(&r);
        struct RE_plugin *p = NULL;
        if (restore) {
            if (RE_get_plugin(handle) ||
                    ReignEngine_create_plugin_at(handle, RE_TAPIR_PLUGIN) != handle) {
                ok = false;
                break;
            }
            p = RE_get_plugin(handle);
            p->resume_show_sprite = visible;
            p->thread_loading_mode = threaded;
        }
        if (bound) {
            int id = iarray_read(&r);
            Rectangle rect, area;
            iarray_read_rectangle(&r, &rect);
            iarray_read_rectangle(&r, &area);
            int z = iarray_read(&r), z2 = iarray_read(&r);
            bool hidden = iarray_read(&r);
            int blend = iarray_read(&r), method = iarray_read(&r);
            SDL_Color multiply, add;
            iarray_read_color(&r, &multiply);
            iarray_read_color(&r, &add);
            for (int j = 0; j < used; j++)
                if (ids[j] == id) ok = false;
            if (!ok || r.error || id < 0 || id > 65536 ||
                    rect.w <= 0 || rect.w > 4096 || rect.h <= 0 || rect.h > 4096) {
                ok = false;
                break;
            }
            ids[used++] = id;
            if (restore) {
                struct sact_sprite *sp = sact_try_get_sprite(id);
                if ((sp && sp->plugin) ||
                        !(sp = sact_create_sprite(id, rect.w, rect.h, 0, 0, 0, 255)) ||
                        !ReignEngine_BindPlugin(handle, id)) {
                    ok = false;
                    break;
                }
                sprite_set_pos(sp, rect.x, rect.y);
                sprite_set_surface_area(sp, area.x, area.y, area.w, area.h);
                sprite_set_z2(sp, z, z2);
                sprite_set_blend_rate(sp, blend);
                sprite_set_draw_method(sp, method);
                sp->multiply_color = multiply;
                sp->add_color = add;
                sprite_set_show(sp, !hidden);
            }
        }
        // Passing NULL to the engine's reader consumes and validates without
        // allocating models or making any changes to the current GL scene.
        ok = !r.error && RE_plugin_load(p, &r) && !r.error;
        if (ok && extended) {
            for (int j = 0; j < 4; ++j) {
                float glare = iarray_read_float(&r);
                if (p) p->glare_params[j] = glare;
            }
            int last = -1;
            while (!r.error) {
                int j = iarray_read(&r);
                if (j == -1) break;
                if (j <= last || j >= 65536 ||
                        (p && (j >= p->nr_instances || !p->instances[j]))) {
                    ok = false;
                    break;
                }
                last = j;
                bool advance = iarray_read(&r);
                float rate = iarray_read_float(&r);
                if (p) {
                    p->instances[j]->advance_blend = advance;
                    p->instances[j]->fresnel_rate = rate;
                }
            }
            ok = ok && !r.error;
        }
    }
    ok = ok && previous >= 0 && r.pos == r.size;
    qs_free_temp_page(page);
    if (!ok && restore)
        tapir_clear();
    return ok;
}
