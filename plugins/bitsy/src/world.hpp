#pragma once
#include "runtime/io.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace ocha::bitsy {
using namespace std;
using runtime::u32;
using runtime::u8;

inline int number(const string &s) {
    unsigned v = 0;
    auto r = from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == errc{} && r.ptr == s.data() + s.size() && v <= 65535 ? int(v) : -1;
}
inline int cell(const string &pair) {
    auto sep = pair.find(',');
    if (sep == string::npos) return -1;
    int x = number(pair.substr(0, sep)), y = number(pair.substr(sep + 1));
    return x < 0 || x > 15 || y < 0 || y > 15 ? -1 : y * 16 + x;
}
inline vector<string> split(const string &raw, char delim = ' ') {
    vector<string> values;
    istringstream input(raw);
    for (string s; getline(input, s, delim);)
        if (!s.empty()) values.push_back(s);
    return values;
}

struct Drawing {
    vector<array<u8, 64>> frames;
    int color = 1;
    int solid = -1;
    string dialog;
};
struct Door { string target; int destination; };
struct Pickup { string type; unsigned index; };
struct Room {
    string id, palette;
    array<string, 256> tiles;
    map<int, Door> exits;
    map<int, string> actors, endings;
    map<int, Pickup> items;
    set<string> walls;
};
struct State {
    u32 signature = 0, room = 0, cell = 0;
    array<u8, 512> collected{};
};
struct World {
    string title, message;
    map<string, vector<u32>> palettes{{"default", {0xff000000, 0xff808080, 0xffffffff}}};
    map<string, Drawing> tiles, actors, items;
    map<string, string> dialogs;
    map<string, unsigned> roomIds;
    vector<Room> rooms;
    State state{}, start{};
    bool ending = false, animated = false;
    unsigned tick = 0;
    static constexpr size_t maxItems = 4096;

    bool parse(const string &data) {
        *this = {};
        if (data.size() > (4u << 20) || data.find("# BITSY VERSION") == string::npos ||
            data.find('\0') != string::npos) return false;
        istringstream input(data);
        vector<string> lines;
        for (string s; getline(input, s);) {
            if (lines.size() >= 100000 || s.size() > 8192) return false;
            if (s.ends_with('\r')) s.pop_back();
            lines.push_back(s);
        }
        size_t i = 0;
        while (i < lines.size() && lines[i].empty()) ++i;
        if (i == lines.size()) return false;
        auto readText = [&]() {
            if (i >= lines.size()) return string{};
            if (lines[i] != "\"\"\"") return lines[i++];
            ++i;
            string text;
            while (i < lines.size() && lines[i] != "\"\"\"") {
                if (text.size() < 8192) text += (text.empty() ? "" : "\n") + lines[i];
                ++i;
            }
            if (i < lines.size()) ++i;
            return text;
        };
        title = readText();
        map<string, pair<string, int>> positions;
        unsigned itemCount = 0;
        while (i < lines.size()) {
            auto header = split(lines[i++]);
            if (header.size() < 2 || header[0] == "#" || header[0] == "!") continue;
            const auto &type = header[0], &id = header[1];
            if (id.size() > 128) return false;
            if (type == "DLG" || type == "END") {
                dialogs[type + " " + id] = readText();
            } else if (type == "PAL") {
                vector<u32> palette;
                while (i < lines.size() && !lines[i].empty()) {
                    auto line = lines[i++];
                    if (line.starts_with("NAME ")) continue;
                    auto rgb = split(line, ',');
                    if (rgb.size() != 3 || palette.size() >= 256) return false;
                    u32 color = 0xff000000;
                    for (int j = 0; j < 3; ++j) {
                        int n = number(rgb[j]);
                        if (n < 0 || n > 255) return false;
                        color |= u32(n) << (8 * j);
                    }
                    palette.push_back(color);
                }
                if (palette.size() < 3) return false;
                palettes[id] = std::move(palette);
            } else if (type == "ROOM" || type == "SET") {
                if (rooms.size() >= 1024 || !roomIds.emplace(id, rooms.size()).second) return false;
                auto &room = rooms.emplace_back();
                room.id = id;
                for (int row = 0; row < 16; ++row) {
                    if (i >= lines.size()) return false;
                    auto &line = lines[i++];
                    vector<string> cells;
                    if (line.find(',') != string::npos) cells = split(line, ',');
                    else for (char c : line) cells.emplace_back(1, c);
                    if (cells.size() != 16) return false;
                    copy(cells.begin(), cells.end(), room.tiles.begin() + row * 16);
                }
                while (i < lines.size() && !lines[i].empty()) {
                    auto args = split(lines[i++]);
                    if (args.size() < 2) continue;
                    if (args[0] == "PAL") room.palette = args[1];
                    if (args[0] == "WAL")
                        for (auto &key : split(args[1], ',')) room.walls.insert(key);
                    if (args[0] == "EXT") {
                        if (args.size() < 4 || cell(args[1]) < 0 || cell(args[3]) < 0) return false;
                        room.exits[cell(args[1])] = {args[2], cell(args[3])};
                    }
                    if (args.size() < 3) continue;
                    int at = cell(args[2]);
                    if (args[0] == "ITM") {
                        if (at < 0 || itemCount == maxItems) return false;
                        room.items[at] = {args[1], itemCount++};
                    }
                    if (args[0] == "END" && at >= 0) room.endings[at] = args[1];
                    if (args[0] == "SPR" && at >= 0) positions[args[1]] = {id, at};
                }
            } else if (type == "TIL" || type == "SPR" || type == "ITM") {
                auto &store = type == "SPR" ? actors : type == "ITM" ? items : tiles;
                if (store.size() >= 8192 || store.count(id)) return false;
                auto &drawing = store[id];
                drawing.color = type == "TIL" ? 1 : 2;
                do {
                    if (!drawing.frames.empty()) ++i;
                    if (drawing.frames.size() >= 128) return false;
                    auto &frame = drawing.frames.emplace_back();
                    for (int y = 0; y < 8; ++y) {
                        // Legacy drawings sometimes contain trailing digits. Only the
                        // first eight columns are part of an 8 by 8 frame.
                        if (i >= lines.size() || lines[i].size() < 8) return false;
                        for (int x = 0; x < 8; ++x) {
                            char v = lines[i][x];
                            if (v != '0' && v != '1') return false;
                            frame[y * 8 + x] = v - '0';
                        }
                        ++i;
                    }
                } while (i < lines.size() && lines[i] == ">");
                animated |= drawing.frames.size() > 1;
                while (i < lines.size() && !lines[i].empty()) {
                    auto args = split(lines[i++]);
                    if (args.size() < 2) continue;
                    if (args[0] == "POS" && args.size() > 2) positions[id] = {args[1], cell(args[2])};
                    if (args[0] == "DLG") drawing.dialog = args[1];
                    if (args[0] == "WAL") drawing.solid = args[1] == "true";
                    if (args[0] == "COL") drawing.color = number(args[1]);
                }
            } else {
                while (i < lines.size() && !lines[i].empty()) ++i;
            }
        }
        if (!actors.count("A") || !positions.count("A") || rooms.empty()) return false;
        for (auto &[actor, pos] : positions) {
            if (!roomIds.count(pos.first) || pos.second < 0 || !actors.count(actor)) return false;
            unsigned r = roomIds.at(pos.first);
            if (actor == "A") {
                state.room = r;
                state.cell = pos.second;
            } else rooms[r].actors[pos.second] = actor;
        }
        for (auto &room : rooms) {
            if (room.palette.empty()) room.palette = palettes.contains(room.id) ? room.id : "default";
            if (!palettes.contains(room.palette)) return false;
            for (const auto &[at, door] : room.exits)
                if (!roomIds.count(door.target)) return false;
            // Older exports can retain a deleted tile id. Bitsy treats it as floor.
            for (auto &tile : room.tiles)
                if (tile != "0" && !tiles.count(tile)) tile = "0";
        }
        state.signature = runtime::fnv1a(reinterpret_cast<const u8 *>(data.data()), data.size());
        start = state;
        message = title;
        return true;
    }

    bool collected(const Pickup &p) const {
        return (state.collected[p.index / 8] >> (p.index % 8)) & 1;
    }
    void talk(const string &id, bool end = false) {
        auto it = dialogs.find((end ? "END " : "DLG ") + id);
        if (it == dialogs.end()) return;
        const auto &raw = it->second;
        message.clear();
        for (size_t p = 0; p < raw.size() && message.size() < 8192; ++p) {
            if (raw[p] != '{') { message += raw[p]; continue; }
            auto close = raw.find('}', p + 1);
            if (close == string::npos) break;
            if (raw.substr(p, close - p + 1) == "{br}") message += '\n';
            p = close;
        }
    }
    void step(int dx, int dy) {
        if (!message.empty() || ending) {
            message.clear();
            if (ending) { state = start; ending = false; message = title; }
            return;
        }
        if (abs(dx) + abs(dy) != 1) return;
        int x = int(state.cell % 16) + dx, y = int(state.cell / 16) + dy;
        if (x < 0 || y < 0 || x >= 16 || y >= 16) return;
        int next = y * 16 + x;
        auto &room = rooms[state.room];
        if (auto it = room.actors.find(next); it != room.actors.end()) {
            talk(actors.at(it->second).dialog);
            return;
        }
        const auto &key = room.tiles[next];
        auto tile = tiles.find(key);
        if (tile != tiles.end() && (tile->second.solid < 0 ? room.walls.count(key) : tile->second.solid))
            return;
        state.cell = next;
        if (auto item = room.items.find(next); item != room.items.end() && !collected(item->second)) {
            unsigned n = item->second.index;
            state.collected[n / 8] |= u8(1u << (n % 8));
            if (auto it = items.find(item->second.type); it != items.end()) talk(it->second.dialog);
        }
        if (auto end = room.endings.find(next); end != room.endings.end()) {
            talk(end->second, true);
            ending = true;
        } else if (auto door = room.exits.find(next); door != room.exits.end()) {
            state.room = roomIds.at(door->second.target);
            state.cell = door->second.destination;
        }
    }
    void pixels(array<u32, 128 * 128> &out) const {
        const auto &room = rooms[state.room];
        const auto &colors = palettes.at(room.palette);
        out.fill(colors[0]);
        auto draw = [&](const auto &store, const string &id, int at) {
            auto it = store.find(id);
            if (it == store.end()) return;
            auto &drawing = it->second;
            auto &bits = drawing.frames[tick % drawing.frames.size()];
            auto color = colors[size_t(drawing.color) < colors.size() ? drawing.color : 1];
            int origin = at / 16 * 1024 + at % 16 * 8;
            for (int n = 0; n < 64; ++n)
                if (bits[n]) out[origin + n / 8 * 128 + n % 8] = color;
        };
        for (int i = 0; i < 256; ++i) draw(tiles, room.tiles[i], i);
        for (const auto &[at, item] : room.items) if (!collected(item)) draw(items, item.type, at);
        for (const auto &[at, actor] : room.actors) draw(actors, actor, at);
        draw(actors, "A", state.cell);
    }
};
} // namespace ocha::bitsy
