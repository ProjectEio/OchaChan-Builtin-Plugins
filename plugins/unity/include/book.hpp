#pragma once
#include "anim.hpp"
#include "resources.hpp"

namespace ocha::unity {

struct Row {
    const char *cmd = "";
    const char *a = "";
    const char *b = "";
    const char *layer = "";
    const char *arg4 = "";
    const char *arg5 = "";
    const char *arg6 = "";
    const char *waitType = "";
    const char *text = "";
    const char *voice = "";
    const char *window = "";
};

struct AlbumEntry {
    u32 group = 0;
    const Ref *picture = nullptr;
    const Ref *thumb = nullptr;
};

struct Columns {
    u32 arg1 = 64, arg2 = 64, arg3 = 64, arg4 = 64, arg5 = 64, arg6 = 64, waitType = 64;
    u32 text = 64, language = 64, voice = 64, window = 64;
    u32 file = 64, type = 64, x = 64, y = 64, scale = 64, scaleX = 64, order = 64;
    u32 pattern = 64, speaker = 64, thumb = 64, volume = 64;

    static u32 find(char **header, u32 n, const char *name) noexcept {
        for (u32 i = 0; i < n; ++i)
            if (ocha_equal(header[i], name))
                return i;
        return 64;
    }

    void bind(char **header, u32 n) noexcept {
        arg1 = find(header, n, "Arg1");
        arg2 = find(header, n, "Arg2");
        arg3 = find(header, n, "Arg3");
        arg4 = find(header, n, "Arg4");
        arg5 = find(header, n, "Arg5");
        arg6 = find(header, n, "Arg6");
        waitType = find(header, n, "WaitType");
        text = find(header, n, "Text");
        language = find(header, n, "Chinese");
        voice = find(header, n, "Voice");
        window = find(header, n, "WindowType");
        file = find(header, n, "FileName");
        type = find(header, n, "Type");
        x = find(header, n, "X");
        y = find(header, n, "Y");
        scale = find(header, n, "Scale");
        scaleX = find(header, n, "ScaleX");
        order = find(header, n, "Order");
        pattern = find(header, n, "Pattern");
        speaker = find(header, n, "NameText");
        thumb = find(header, n, "Thumbnail");
        volume = find(header, n, "Volume");
    }
};

struct ScriptBook {
    static constexpr int kAlbumSize = 512;
    static constexpr int kMaxRows = 100000;

    enum class Grid { None = 0, Command, Localize, Character, Layer, Texture };

    Buffer script{};
    Row *rows = nullptr;
    int rowCount = 0;
    int sheetCount = 0;
    u32 checksum = 0;
    const char *character = nullptr;
    AlbumEntry album[kAlbumSize]{};
    int albumCount = 0;

    void reset() noexcept {
        script.reset();
        rows = nullptr;
        rowCount = 0;
        sheetCount = 0;
        checksum = 0;
        character = nullptr;
        albumCount = 0;
    }

    static Grid gridType(const u8 *p, u32 n) noexcept {
        if (equalBytes(p, "Command", n))
            return Grid::Command;
        if (equalBytes(p, "Key", n))
            return Grid::Localize;
        if (equalBytes(p, "CharacterName", n))
            return Grid::Character;
        if (equalBytes(p, "LayerName", n))
            return Grid::Layer;
        if (equalBytes(p, "Label", n))
            return Grid::Texture;
        return Grid::None;
    }

    void applySetting(ResourceTable &res, Grid kind, char **cells, const Columns &c) noexcept {
        if (kind == Grid::Texture && c.x != 64) {
            const float sc = c.scale != 64 ? parseFloat(cells[c.scale], 1.0f) : 1.0f;
            res.aliasImage(cells[0], "", cells[c.file], parseInt(cells[c.x]), parseInt(cells[c.y]),
                           sc);
        }
        if (kind == Grid::Texture && c.x == 64 && c.file != 64 && *cells[0] && *cells[c.file]) {
            if (Ref *r = res.add(cells[0], "sound")) {
                r->file = cells[c.file];
                r->lo = static_cast<u32>(c.volume != 64 ? parseInt(cells[c.volume]) : 100);
            }
        }
        if (kind == Grid::Texture && *cells[c.thumb] && ocha_equal(cells[c.type], "Event") &&
            albumCount < kAlbumSize) {
            if (const Ref *pic = res.lookup(cells[0], "")) {
                album[albumCount].group = keyHash(cells[c.thumb]);
                album[albumCount].thumb =
                    res.slot(ResourceTable::stemHash(cells[c.thumb], ocha_len(cells[c.thumb])),
                             keyHash("texture"), false);
                album[albumCount++].picture = pic;
            }
        }
        if (kind == Grid::Localize && *cells[c.language]) {
            if (Ref *r = res.add(cells[0], "speaker"))
                r->file = cells[c.language];
        }
        if (kind == Grid::Character) {
            if (*cells[0]) {
                character = cells[0];
                const Ref *label = res.lookup(cells[c.speaker], "speaker");
                if (Ref *alias = res.add(character, "speaker"))
                    alias->file = (label && label->file) ? label->file : cells[c.speaker];
            }
            if (character && *cells[c.file]) {
                const float sc = c.scale != 64 ? parseFloat(cells[c.scale], 1.0f) : 1.0f;
                res.aliasImage(character, cells[c.pattern], cells[c.file], parseInt(cells[c.x]),
                               parseInt(cells[c.y]), sc);
            }
        }
        if (kind == Grid::Layer && (ocha_equal(cells[c.type], "Character") || ocha_equal(cells[c.type], "Bg"))) {
            if (Ref *r = res.add(cells[0], "layer")) {
                r->x = parseInt(cells[c.x]);
                r->y = parseInt(cells[c.y]);
                r->lo = static_cast<u32>(r->x);
                r->order = c.order != 64 ? parseInt(cells[c.order]) : 0;
                const float sc = c.scaleX != 64 ? parseFloat(cells[c.scaleX], 1.0f) : 1.0f;
                r->scale = sc > 0.0f ? sc : 1.0f;
            }
        }
    }

    u32 parseGrid(ResourceTable &res, u32 pos, Grid kind) noexcept {
        u8 *data = script.data;
        const u32 count = le(data + pos);
        const u32 size = script.size;
        pos += 4;
        Columns cols{};
        for (u32 i = 0; i < count; ++i) {
            if (pos + 8 > size)
                return 0;
            const u32 n = le(data + pos + 4);
            pos += 8;
            if (n > 64)
                return 0;
            char *cells[65];
            u32 ends[64];
            for (u32 j = 0; j <= 64; ++j)
                cells[j] = const_cast<char *>("");
            for (u32 j = 0; j < n; ++j) {
                if (pos + 4 > size)
                    return 0;
                const u32 len = le(data + pos);
                pos += 4;
                if (len > size - pos)
                    return 0;
                cells[j] = reinterpret_cast<char *>(data + pos);
                ends[j] = pos + len;
                pos += aligned4(len);
            }
            if (pos + 8 > size)
                return 0;
            const bool skip = !n || data[pos] || data[pos + 4];
            pos += 8;
            if (skip && !i)
                return 0;
            if (skip)
                continue;
            for (u32 j = 0; j < n; ++j)
                data[ends[j]] = 0;
            if (!i) {
                cols.bind(cells, n);
                if (kind == Grid::Command) {
                    if (cols.text == 64)
                        return 0;
                    ++sheetCount;
                }
                if (kind == Grid::Character)
                    character = nullptr;
            } else if (kind == Grid::Command) {
                if (rowCount >= kMaxRows)
                    return 0;
                Row &r = rows[rowCount++];
                r.cmd = cells[0];
                r.a = cells[cols.arg1];
                r.b = cells[cols.arg2];
                r.layer = cells[cols.arg3];
                r.arg4 = cells[cols.arg4];
                r.arg5 = cells[cols.arg5];
                r.arg6 = cells[cols.arg6];
                r.waitType = cells[cols.waitType];
                r.text = *cells[cols.language] ? cells[cols.language] : cells[cols.text];
                r.voice = cells[cols.voice];
                r.window = cells[cols.window];
            } else {
                applySetting(res, kind, cells, cols);
            }
        }
        return pos;
    }

    static const char *findBundle(const FileIndex &files, const Project &proj) noexcept {
        const FileIndex::Entry *best = nullptr;
        for (u32 i = 0; i < files.count; ++i) {
            const auto &e = files.entries[i];
            if (proj.contains(e.rel) && ocha_suffix(e.rel, ".scenarios.asset") &&
                prefixEquals(e.abs, "UnityFS")) {
                if (!best || e.relLen < best->relLen)
                    best = &e;
            }
        }
        return best ? best->abs : nullptr;
    }

    bool load(Arena &arena, const FileIndex &files, const Project &proj, ResourceTable &res,
              LzmaLibrary &lzma, ocha_session h) noexcept {
        const char *bundleAbs = findBundle(files, proj);
        if (bundleAbs) {
            if (!unpackUnityFs(arena, bundleAbs, script, lzma, h))
                return false;
        } else {
            script = res.shared.view;
        }
        checksum = fnv1a(script.data, script.size);
        rows = static_cast<Row *>(arena.alloc(kMaxRows * sizeof(Row)));
        if (!rows)
            return false;
        albumCount = rowCount = sheetCount = 0;
        for (u32 p = 0; p + 32 < script.size;) {
            const u8 *b = script.data + p;
            const u32 n = le(b);
            const u32 cols = le(b + 8);
            const u32 len = le(b + 12);
            if (n > 1 && n <= kMaxRows && le(b + 4) == 0 && cols > 0 && cols <= 64 && len > 0 &&
                len <= 16) {
                const Grid kind = gridType(b + 16, len);
                if (kind != Grid::None) {
                    const u32 end = parseGrid(res, p, kind);
                    if (!end)
                        return false;
                    p = end;
                    continue;
                }
            }
            p += 4;
        }
        return rowCount > 0 && sheetCount > 0;
    }
};

} // namespace ocha::unity
