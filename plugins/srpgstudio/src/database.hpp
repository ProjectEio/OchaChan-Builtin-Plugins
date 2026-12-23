#pragma once
#include "config.hpp"

namespace srpgstudio {
// Editor records in the uncompressed SRPG project. Layouts and map prefixes
// follow the project, event and map_list descriptions from CrySirror.
struct Database {
    using Cursor = Config::Cursor;
    struct Command {
        u32 visible, action, condition, kind, id;
        string name;
    };
    struct Switch {
        u32 id, value;
        string name, description;
    };
    struct Action {
        u32 code;
        vector<u32> args;
        string label, script;
    };
    struct Event {
        u32 id, kind, enabled, turn = 0, comparison = 0, unitType = 0;
        string name;
        vector<array<u32, 3>> conditions;
        vector<Action> actions;
    };
    struct Unit {
        vector<Event> events;
        vector<array<u32, 3>> patterns;
        u32 id, x, y, level, type, importance, jobId;
        string name, description, custom;
        u32 sprite = 0, face = 0;
        array<u32, 21> values;
        array<u32, 20> items;
    };
    static bool zero(Cursor &c) {
        u32 count;
        return c.word(count) && count == 0;
    }
    // Class 0 placements in the 1.21 editor. Refuse unsupported subrecords
    // before exposing any of the three rosters to the scene.
    static bool placement(Cursor &c, Unit &v) {
        u32 flag, count;
        if (!c.word(v.id) || !c.word(v.x) || !c.word(v.y) || !c.word(v.level) || !c.word(v.jobId))
            return false;
        for (auto &item : v.items)
            if (!c.word(item))
                return false;
        if (!c.skip(48) || !c.word(v.type) || !c.word(v.importance) || !c.skip(30) ||
            !c.word(v.sprite) || !c.skip(8) || !c.word(v.face) || !c.text(&v.name) ||
            !c.text(&v.description))
            return false;
        for (auto &word : v.values)
            if (!c.word(word))
                return false;
        if (!c.word(flag) || (!flag && !c.skip(44)) || !c.text(&v.custom) || !pairs(c) ||
            !c.count(count))
            return false;
        for (u32 i = 0; i < count; i++)
            if (!c.skip(36) || !zero(c))
                return false;
        if (!zero(c) || !pairs(c))
            return false;
        for (int i = 0; i < 5; i++)
            if (!zero(c))
                return false;
        if (!c.skip(4) || !c.text(nullptr) || !c.skip(4) || !c.count(count))
            return false;
        for (u32 i = 0; i < count; i++) {
            Event e{};
            if (!readEvent(c, e))
                return false;
            v.events.push_back(std::move(e));
        }
        if (!c.count(count))
            return false;
        for (u32 i = 0; i < count; i++) {
            u32 kind, option, disable;
            if (!c.skip(4) || !c.word(kind) || kind > 2 || !zero(c) || !c.word(option) ||
                (kind == 2 && !c.skip(16)) || !c.word(disable) || !zero(c) || !c.skip(4) ||
                !c.word(flag) || (flag >> 16) || !zero(c) || !c.skip(4) || !zero(c))
                return false;
            v.patterns.push_back({kind, option, disable});
        }
        return zero(c);
    }
    struct Job {
        u32 id, type;
        array<u32, 11> bonus{}, growth{}, maximum{};
        string name, description;
    };
    vector<Job> jobs;
    vector<Unit> players;
    static bool pairs(Cursor &c) {
        u32 count;
        return c.count(count) && c.skip(count * 8);
    }
    static bool parameters(Cursor &c, array<u32, 11> &dest) {
        u32 absent;
        if (!c.word(absent))
            return false;
        if (!absent)
            for (auto &v : dest)
                if (!c.word(v))
                    return false;
        return true;
    }
    static bool references(Cursor &c) {
        u32 n;
        if (!c.count(n))
            return false;
        array<u32, 11> values{};
        for (u32 i = 0; i < n; i++)
            if (!c.skip(4) || !parameters(c, values))
                return false;
        return true;
    }
    // Class templates follow the player definitions in the 1.21 editor.
    static bool job(Cursor &c, Job &j) {
        if (!c.word(j.id) || !c.word(j.type) || !c.skip(24) || !pairs(c) || !c.skip(4) ||
            !pairs(c) || !pairs(c) || !parameters(c, j.bonus) || !parameters(c, j.growth) ||
            !c.skip(4) || !pairs(c) || !pairs(c) || !pairs(c) || !references(c) || !c.skip(8) ||
            !c.text(nullptr) || !c.text(nullptr) || !c.skip(44) || !references(c))
            return false;
        for (auto &m : j.maximum)
            if (!c.word(m))
                return false;
        array<u32, 11> params{};
        u32 n;
        if (!c.skip(20) || !parameters(c, params) || !c.count(n))
            return false;
        for (u32 i = 0; i < n; ++i)
            if (!c.skip(16) || !c.text(nullptr) || !c.skip(4) || !pairs(c))
                return false;
        return c.skip(4) && c.text(nullptr) && c.text(nullptr) && c.skip(8) && c.text(&j.name) &&
               !j.name.empty() && c.text(&j.description);
    }
    bool party(Cursor c) {
        u32 count;
        if (!c.count(count) || !count || count > 512)
            return false;
        vector<Unit> team;
        for (u32 i = 0; i < count; i++) {
            Unit u{};
            if (!placement(c, u) || u.name.empty() || u.type != 0)
                return false;
            team.push_back(std::move(u));
        }
        if (!c.count(count) || !count || count > 1024)
            return false;
        vector<Job> classes;
        for (u32 i = 0; i < count; i++) {
            Job j{};
            if (!job(c, j))
                return false;
            classes.push_back(std::move(j));
        }
        players = std::move(team);
        jobs = std::move(classes);
        return true;
    }
    static bool switchArgs(Cursor &c, vector<array<u32, 3>> &items) {
        for (u32 group = 0; group < 3; group++) {
            u32 count;
            if (!c.count(count))
                return false;
            for (u32 i = 0; i < count; i++) {
                u32 id, mode;
                if (!c.skip(4) || !c.word(id) || !c.word(mode))
                    return false;
                items.push_back({group, id, mode});
            }
        }
        return true;
    }
    static bool readAction(Cursor &c, Action &a) {
        u32 flags, n = 0;
        if (!c.skip(4) || !c.word(a.code) || !c.word(flags) ||
            (flags >> 16 == 1 && !c.text(nullptr)) || !zero(c) || !c.skip(4))
            return false;
        switch (a.code) {
        case 0:
        case 100:
            return c.skip(16) && c.text(&a.label);
        case 1000:
        case 1001:
            n = 7;
            break;
        case 500:
        case 502:
            n = 1;
            break;
        case 501: {
            u32 mode, gate, bytes;
            if (!c.word(mode) || !c.text(&a.label) || !c.text(&a.script) || !c.skip(52) ||
                !c.word(gate) || (gate >> 16) || !zero(c) || !c.word(bytes) || !c.skip(bytes) ||
                ((mode >> 16) == 1 && !c.skip(4)))
                return false;
            a.args.push_back(mode);
            break;
        }
        case 503: {
            vector<array<u32, 3>> items;
            if (!switchArgs(c, items))
                return false;
            for (auto &item : items)
                a.args.insert(a.args.end(), item.begin(), item.end());
            break;
        }
        case 102:
            if (!c.word(flags) || !c.text(&a.label))
                return false;
            a.args.push_back(flags);
            n = 7;
            break;
        default:
            return false;
        }
        for (u32 i = 0; i < n; i++) {
            u32 value;
            if (!c.word(value))
                return false;
            a.args.push_back(value);
        }
        return true;
    }
    // Only expose complete single-page events. Never drop an unhandled
    // instruction and continue to the next page.
    static bool readEvent(Cursor &c, Event &e) {
        u32 pages, condition, count;
        if (!c.word(e.id) || !c.word(e.kind) ||
            (e.kind != 1 && e.kind != 3 && e.kind != 4 && e.kind != 5) || !c.word(e.enabled) ||
            (e.kind == 3 &&
             (!c.word(e.unitType) || !c.skip(4) || !c.text(nullptr) || !c.text(nullptr))) ||
            !zero(c) || !c.skip(4) || !c.word(pages) || pages != 1 || !c.skip(4) ||
            !c.word(condition))
            return false;
        if (condition) {
            u32 flags;
            if (!c.word(flags) || (flags & ~10u) || ((flags & 2) && !switchArgs(c, e.conditions)) ||
                ((flags & 8) && (!c.word(e.turn) || !c.word(e.comparison))))
                return false;
        }
        if (!c.count(count))
            return false;
        for (u32 i = 0; i < count; i++) {
            Action action{};
            if (!readAction(c, action))
                return false;
            e.actions.push_back(std::move(action));
        }
        return c.text(nullptr) && c.skip(8) && c.text(&e.name) && c.text(nullptr);
    }
    static bool readEvents(Cursor &c, array<vector<Event>, 6> &groups) {
        for (int i = 0; i < 3; i++)
            if (!zero(c))
                return false;
        for (auto &group : groups) {
            u32 n;
            if (!c.count(n))
                return false;
            for (u32 j = 0; j < n; j++) {
                Event e{};
                if (!readEvent(c, e))
                    return false;
                group.push_back(std::move(e));
            }
        }
        return true;
    }
    struct MapInfo {
        array<vector<Event>, 6> events;
        bool hasEvents = false;
        array<u32, 7> music;
        vector<Switch> switches;
        array<vector<Unit>, 3> units;
        bool hasRoster = false;
        u32 id, width, height, chapter, color, setup, type, scroll;
        string name, text, custom;
        vector<u32> base, overlay, positions;
    };
    struct Ground {
        u32 id;
        array<u32, 4> stats;
        string name, description, custom;
    };
    struct Terrain {
        u32 id, width;
        string name;
        vector<u32> cells;
        vector<Ground> records;
    };
    vector<Terrain> terrain;
    static bool terrainList(Cursor c, vector<Terrain> &tables) {
        u32 count;
        set<u32> ids;
        if (!c.count(count) || !count)
            return false;
        for (u32 i = 0; i < count; ++i) {
            Terrain t{};
            u32 bytes, records;
            if (!c.word(t.id) || !ids.insert(t.id).second || !c.word(t.width) || !t.width ||
                t.width > 256 || !c.skip(4) || !c.text(&t.name) || t.name.empty() ||
                !c.word(bytes) || !bytes || (bytes & 1) || bytes > 32768 || !c.skip(2 * bytes))
                return false;
            for (u32 j = 0; j < bytes; j += 2)
                t.cells.push_back(le16(c.p - 2 * bytes + j));
            if (!c.count(records) || !records)
                return false;
            for (u32 j = 0; j < records; j++) {
                Ground r{};
                if (!c.word(r.id))
                    return false;
                for (auto &stat : r.stats)
                    if (!c.word(stat))
                        return false;
                if (!c.skip(8) || !c.text(&r.custom) || !c.skip(4) || !pairs(c) ||
                    !c.text(nullptr) || !c.skip(4) || !pairs(c) || !c.skip(104) ||
                    !c.text(&r.name) || !c.text(&r.description))
                    return false;
                t.records.push_back(std::move(r));
            }
            tables.push_back(std::move(t));
        }
        return true;
    }
    struct Resource {
        u32 group, id, format;
        string name;
    };
    vector<Resource> resources;
    static bool pictures(Cursor c, vector<Resource> &out) {
        // 16 Graphics lists, two media lists, then 15 UI lists.
        for (u32 group = 0; group < 33; group++) {
            u32 count;
            if (!c.count(count) || out.size() + count > 4096)
                return false;
            set<u32> ids;
            for (u32 j = 0; j < count; j++) {
                Resource r{};
                u32 type;
                r.group = group;
                if (!c.word(r.id) || !ids.insert(r.id).second || !c.word(r.format) ||
                    r.format > 3 || !c.text(&r.name) || r.name.empty() || r.name.size() > 512 ||
                    r.name.find_first_of("/\\:") != string::npos || !c.word(type) ||
                    type != (group >= 18   ? group - 18
                             : group >= 16 ? group - 16
                                           : group))
                    return false;
                out.push_back(std::move(r));
            }
        }
        return !out.empty();
    }
    struct Difficulty {
        u32 id, map;
        string name, text;
        vector<array<u32, 3>> conditions;
    };
    vector<Difficulty> difficulties;
    vector<Switch> globals;
    bool readDifficulties(Cursor c) {
        u32 n;
        if (!c.count(n) || !n || n > 256)
            return false;
        set<u32> seen;
        for (u32 i = 0; i < n; i++) {
            Difficulty d{};
            u32 flag;
            if (!c.word(d.id) || !seen.insert(d.id).second || !c.word(d.map) ||
                none_of(maps.begin(), maps.end(), [&](auto &m) { return m.id == d.map; }) ||
                !c.skip(16) || !c.word(flag) || flag > 1)
                return false;
            if (flag) {
                u32 type;
                if (!c.word(type) || type != 2 || !switchArgs(c, d.conditions))
                    return false;
            }
            if (!c.skip(16) || !c.text(&d.name) || d.name.empty() || !c.text(&d.text))
                return false;
            difficulties.push_back(std::move(d));
        }
        return true;
    }
    static bool switchList(Cursor &c, vector<Switch> &dest) {
        u32 n;
        if (!c.count(n))
            return false;
        set<u32> seen;
        for (u32 i = 0; i < n; i++) {
            Switch v{};
            if (!c.word(v.id) || !seen.insert(v.id).second || !c.skip(8) || !c.text(&v.name) ||
                !c.text(&v.description) || !c.word(v.value) || v.value > 2)
                return false;
            dest.push_back(std::move(v));
        }
        return true;
    }
    static bool classes(Cursor c) {
        u32 count;
        if (!c.count(count) || !count)
            return false;
        for (u32 i = 0; i < count; i++) {
            u32 id;
            string name;
            if (!c.word(id) || id != i || !c.skip(28) || !c.text(&name) || name.empty() ||
                (unsigned char)name[0] < 32 || !c.text(nullptr))
                return false;
        }
        return true;
    }
    void choices(Cursor c) {
        unsigned candidates = 0;
        bool conflict = false;
        for (auto p = c.p + 8; c.end - p >= 52; ++p) {
            if (!*p || le(p) > 256 || le(p + 4))
                continue;
            if (++candidates > 65536)
                return;
            if (terrain.empty() && le(p + 8) > 0 && le(p + 8) <= 256 && le(p + 16) > 0 &&
                le(p + 16) <= 1024) {
                vector<Terrain> tables;
                if (terrainList({p, c.end}, tables))
                    terrain = std::move(tables);
            }
            if (players.empty() && c.end - p >= 210 && le(p + 16) > 0 && le(p + 16) <= 999 &&
                le(p + 206) > 0 && le(p + 206) <= 512)
                party({p, c.end});
            if (le(p + 8) <= 3 && le(p + 12) >= 4 && le(p + 12) <= 1024 && resources.empty()) {
                vector<Resource> assets;
                if (pictures({p, c.end}, assets))
                    resources = std::move(assets);
            }
            if (!le(p - 4) && le(p - 8) > 0 && le(p - 8) <= 3 && le(p + 16) >= 4 &&
                le(p + 16) <= 2048) {
                vector<Switch> entries;
                Cursor q{p, c.end};
                // The global table is immediately followed by editor class types.
                if (switchList(q, entries) && !entries.front().name.empty() && classes(q)) {
                    if (!globals.empty())
                        conflict = true;
                    globals = std::move(entries);
                }
            }
            if (le(p + 12) == UINT32_MAX && le(p + 16) == UINT32_MAX) {
                Database test;
                test.maps.swap(maps);
                bool valid = test.readDifficulties({p, c.end});
                test.maps.swap(maps);
                if (valid)
                    difficulties = std::move(test.difficulties);
            }
        }
        if (conflict)
            globals.clear();
    }
    struct Style {
        u32 id, font, color, group, image, option;
        string key;
    };
    array<vector<Command>, 5> menus;
    vector<MapInfo> maps;
    vector<Style> styles;
    u32 start = 0;
    bool menusReady = false;
    bool commands(Cursor cur) {
        for (u32 group = 0; group < menus.size(); ++group) {
            u32 count;
            if (!cur.word(count) || !count || count > 256)
                return false;
            auto &menu = menus[group];
            for (u32 i = 0; i < count; ++i) {
                u32 index, layout;
                Command r{};
                if (!cur.word(index) || index != i || !cur.word(r.visible) || r.visible > 3 ||
                    !cur.word(r.action) || r.action > 255 || !cur.word(layout) || layout != group ||
                    !cur.word(r.condition))
                    return false;
                if (r.condition && (!cur.word(r.kind) || !cur.word(r.id)))
                    return false;
                if (!cur.text(&r.name))
                    return false;
                menu.push_back(std::move(r));
            }
        }
        return true;
    }
    static bool key(Cursor &c, string &value) {
        if (!c.text(&value) || value.empty() || value.size() > 128)
            return false;
        for (unsigned char b : value)
            if (!((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') ||
                  b == '_'))
                return false;
        return true;
    }
    struct Alias {
        u32 id, group;
        string key;
    };
    array<vector<Alias>, 3> aliases;
    vector<pair<string, string>> labels;
    bool dictionary(Cursor cur) {
        u32 count;
        if (!cur.count(count) || !count)
            return false;
        for (u32 i = 0; i < count; i++) {
            u32 id;
            string label, name;
            if (!cur.word(id) || id != i || !cur.text(&label) || !key(cur, name))
                return false;
            labels.emplace_back(std::move(name), std::move(label));
        }
        return true;
    }
    bool ui(Cursor cur) {
        u32 count;
        for (auto &group : aliases) {
            if (!cur.count(count) || !count)
                return false;
            for (u32 i = 0; i < count; i++) {
                u32 id;
                Alias r{};
                if (!cur.word(id) || id != i || !cur.skip(4) || !cur.word(r.id) ||
                    !cur.word(r.group) || r.group > 15 || !cur.text(nullptr) || !key(cur, r.key))
                    return false;
                group.push_back(std::move(r));
            }
        }
        if (!cur.count(count) || !count)
            return false;
        for (u32 i = 0; i < count; ++i) {
            Style s{};
            if (!cur.word(s.id) || s.id != i || !cur.word(s.font) || !cur.word(s.color) ||
                !cur.word(s.group) || !cur.word(s.image) || !cur.word(s.option) ||
                !cur.text(nullptr) || !key(cur, s.key))
                return false;
            styles.push_back(std::move(s));
        }
        return true;
    }
    static bool roster(Cursor &cur, MapInfo &m) {
        u32 count;
        for (int n = 0; n < 2; n++) {
            if (!cur.count(count))
                return false;
            for (u32 j = 0; j < count; j++)
                if (!cur.skip(4) || !cur.text(nullptr))
                    return false;
        }
        if (!switchList(cur, m.switches))
            return false;
        for (auto &group : m.units) {
            if (!cur.count(count) || count > 1024)
                return false;
            for (u32 i = 0; i < count; i++) {
                Unit u{};
                if (!placement(cur, u))
                    return false;
                group.push_back(std::move(u));
            }
        }
        return true;
    }
    static bool mapPrefix(Cursor &cur, MapInfo &m) {
        u32 slots;
        if (!cur.word(m.id) || m.id > 65535 || !cur.word(m.width) || !cur.word(m.height) ||
            m.width < 1 || m.height < 1 || m.width > 512 || m.height > 512 || !cur.count(slots) ||
            !cur.skip(8 * slots))
            return false;
        for (u32 i = 0; i < slots * 2; ++i)
            m.positions.push_back(le(cur.p - 8 * slots + i * 4));
        if (!cur.word(m.chapter) || !cur.word(m.color) || !cur.word(m.setup) || m.setup > 1 ||
            !cur.word(m.type) || m.type > 8 || !cur.word(m.scroll) || !cur.skip(72))
            return false;
        for (size_t i = 0; i < 7; i++)
            m.music[i] = le(cur.p - 52 + 8 * i);
        size_t n = size_t(m.width) * m.height;
        const u8 *tiles = cur.p;
        if (!cur.skip(n * 8) || !cur.text(nullptr) || !cur.text(&m.custom) || !cur.skip(8) ||
            !cur.text(&m.name) || m.name.empty() || m.name.size() > 512 || !cur.text(&m.text))
            return false;
        for (unsigned char c : m.name)
            if (c < 32)
                return false;
        m.base.resize(n);
        m.overlay.resize(n);
        for (size_t j = 0; j < n; ++j) {
            m.base[j] = le(tiles + 4 * j);
            m.overlay[j] = le(tiles + 4 * (j + n));
        }
        return true;
    }
    bool readMaps(Cursor cur) {
        u32 files, count;
        bool v121 = cur.end - cur.p >= 12 && le(cur.p + 8) < 1300;
        if (!cur.skip(56) || !cur.text(nullptr) || !cur.count(files) || !cur.skip(8 * files + 8) ||
            !cur.count(count) || !count || count > 512)
            return false;
        set<u32> ids;
        u32 total = 0;
        // Variable-size event and unit lists separate the editor map records.
        // Require the entire ordered list, unique IDs and valid title strings.
        unsigned candidates = 0;
        for (u32 i = 0; i < count; ++i) {
            bool found = false;
            while (cur.end - cur.p >= 108) {
                if (le(cur.p) <= 65535 && le(cur.p + 4) > 0 && le(cur.p + 4) <= 512 &&
                    le(cur.p + 8) > 0 && le(cur.p + 8) <= 512) {
                    if (++candidates > 16384)
                        return false;
                    auto next = cur;
                    MapInfo m{};
                    if (mapPrefix(next, m)) {
                        if (!ids.insert(m.id).second)
                            return false;
                        total += m.width * m.height;
                        if (total > 1024u * 1024)
                            return false;
                        if (v121) {
                            auto tail = next;
                            m.hasRoster = roster(tail, m);
                            if (m.hasRoster) {
                                next = tail;
                                m.hasEvents = readEvents(tail, m.events) && zero(tail);
                                if (m.hasEvents)
                                    next = tail;
                            }
                        }
                        maps.push_back(std::move(m));
                        cur = next;
                        found = true;
                        break;
                    }
                }
                if (!i)
                    return false;
                cur.p += 2;
            }
            if (!found)
                return false;
        }
        return true;
    }
    void read(string_view bytes, const Config &config) {
        if (!config.present)
            return;
        start = config.startMap;
        auto first = reinterpret_cast<const u8 *>(bytes.data()), end = first + bytes.size();
        if (!readMaps({first, end}))
            maps.clear();
        else
            choices({first, end});
        unsigned candidates = 0;
        for (auto p = first + config.sectionOffset; end - p >= 32; ++p) {
            if (!*p || le(p) > 4096 || le(p + 4) != 0)
                continue;
            if (++candidates > 32768)
                return;
            if (!menusReady && le(p + 8) <= 3 && le(p + 16) == 0) {
                Database candidate;
                if (candidate.commands({p, end})) {
                    menus = std::move(candidate.menus);
                    menusReady = true;
                }
            }
            if (styles.empty()) {
                Database candidate;
                if (candidate.ui({p, end})) {
                    styles = std::move(candidate.styles);
                    aliases = std::move(candidate.aliases);
                }
            }
            if (labels.empty() && le(p + 8) >= 4 && le(p + 8) <= 1024) {
                Database candidate;
                if (candidate.dictionary({p, end}) && candidate.labels.size() > 1)
                    labels = std::move(candidate.labels);
            }
            if (menusReady && !styles.empty() && !labels.empty())
                break;
        }
    }
};
} // namespace srpgstudio
