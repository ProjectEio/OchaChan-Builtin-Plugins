#pragma once
#include "runtime/resources.hpp"

namespace wolf {
using namespace ocha::playback;

// BasicData tables and map events in loose WOLF RPG Editor projects.
struct Input {
    Bytes bytes;
    size_t pos = 0;
    bool unicode = false, ok = true;
    size_t left() const { return bytes.size() - pos; }
    bool skip(size_t n) {
        if (n > left())
            return ok = false;
        pos += n;
        return true;
    }
    int byte() {
        if (pos == bytes.size()) {
            ok = false;
            return 0;
        }
        return bytes[pos++];
    }
    int word() {
        if (!skip(4))
            return 0;
        return int32_t(le(bytes.data() + pos - 4));
    }
    int count(int cap) {
        int n = word();
        if (n < 0 || n > cap) {
            ok = false;
            return 0;
        }
        return n;
    }
    string text() {
        int n = count(1 << 20);
        if (!n || !skip(n) || bytes[pos - 1]) {
            ok = false;
            return {};
        }
        string s((char *)bytes.data() + pos - n, n - 1);
        if (s.find('\0') != string::npos)
            ok = false;
        return unicode ? s : utf8(s);
    }
    bool header(initializer_list<int> pattern) {
        for (int c : pattern) {
            int v = byte();
            if (c < 0 && (v == 0x55 || v == 0))
                unicode = v == 0x55;
            else if (v != c)
                return ok = false;
        }
        return ok;
    }
    bool unpack() {
        auto size = count(32 << 20), compressed = count(32 << 20);
        if (!ok || !size || !compressed || size_t(compressed) != left())
            return false;
        Bytes output;
        output.reserve(size);
        auto length = [&](int n) {
            if (n == 15) {
                int more;
                do {
                    more = byte();
                    n += more;
                } while (more == 255 && n <= size);
            }
            return n;
        };
        while (left() && ok) {
            int token = byte();
            auto literal = length(token >> 4);
            if (!ok || literal > size - int(output.size()) || size_t(literal) > left())
                return false;
            output.insert(output.end(), bytes.begin() + pos, bytes.begin() + pos + literal);
            pos += literal;
            if (!left())
                break;
            auto offset = byte();
            offset += byte() << 8;
            auto match = 4 + length(token & 15);
            if (!ok || !offset || size_t(offset) > output.size() ||
                match > size - int(output.size()))
                return false;
            for (int i = 0; i < match; ++i)
                output.push_back(output[output.size() - offset]);
        }
        if (!ok || output.size() != size_t(size))
            return false;
        bytes = std::move(output);
        pos = 0;
        return true;
    }
};

struct Command {
    int code = 0, indent = 0;
    vector<int> args;
    vector<string> strings;
    string file;
    string text() const { return strings.empty() ? "" : strings[0]; }
    bool read(Input &r, bool extended) {
        auto argc = r.byte();
        if (!argc)
            return false;
        code = r.word();
        for (int i = 1; i < argc; ++i)
            args.push_back(r.word());
        indent = r.byte();
        auto n = r.byte();
        for (int i = 0; i < n && r.ok; ++i)
            strings.push_back(r.text());
        if (r.byte() != 0)
            return false;
        if (extended && !r.skip(r.byte()))
            return false;
        return r.ok;
    }
};
struct Project {
    int width = 0, height = 0;
    string mapFile, error;
    vector<Command> commands;
    bool fail(string what) {
        error = std::move(what);
        return false;
    }
    bool settings(Input r) {
        if (!r.header({0, 'W', 0, 0, 'O', 'L', 0, 'F', 'M', -1}))
            return false;
        if (!r.skip(r.count(16384)))
            return false;
        auto n = r.count(4096);
        if (n < 2)
            return false;
        for (int i = 0; i < n && r.ok; ++i) {
            auto s = r.text();
            if (i == 1 && s != "0000-0000")
                return false;
        }
        r.word();
        r.word();
        int fields = r.count(4096);
        if (!r.ok || fields < 18 || size_t(fields) * 2 > r.left())
            return false;
        width = int(le16(r.bytes.data() + r.pos + 32));
        height = int(le16(r.bytes.data() + r.pos + 34));
        return width > 0 && height > 0 && width <= 8192 && height <= 8192;
    }
    bool database(Input db) {
        if (!db.header({0, 'W', 0, 0, 'O', 'L', -1, 'F', 'M', 0}))
            return false;
        int version = db.byte();
        if (version == 0xc4 && !db.unpack())
            return false;
        vector<string> maps;
        int start = -1;
        int tables = db.count(1024);
        for (int t = 0; t < tables && db.ok; ++t) {
            if (db.word() != -2)
                return false;
            db.word();
            int n = db.count(2000), nums = 0, strings = 0;
            vector<int> columns;
            for (int j = 0; j < n; ++j) {
                int index = db.word();
                if (index / 1000 == 1)
                    ++nums;
                else if (index / 1000 == 2)
                    ++strings;
                else
                    return false;
                columns.push_back(index);
            }
            int count = db.count(65536);
            if ((t == 0 && (!n || columns[0] < 2000 || columns[0] - 2000 >= strings)) ||
                (t == 7 && (n < 3 || columns[0] < 1000 || columns[0] - 1000 >= nums)))
                return false;
            for (int i = 0; i < count && db.ok; ++i) {
                if (t == 7 && !i) {
                    for (int j = 0; j < nums; ++j) {
                        int v = db.word();
                        if (columns[0] == 1000 + j)
                            start = v;
                    }
                } else if (!db.skip(4u * nums))
                    return false;
                for (int j = 0; j < strings && db.ok; ++j) {
                    auto s = db.text();
                    if (t == 0 && columns[0] == 2000 + j)
                        maps.push_back(resourceName(s));
                }
            }
        }
        if (start < 0 || size_t(start) >= maps.size() || db.byte() != version || db.left() ||
            !db.ok)
            return false;
        mapFile = maps[start];
        return mapFile.ends_with(".mps") && ocha_valid_path(mapFile.c_str());
    }
    bool page(Input &r, bool extended) {
        if (r.byte() != 0x79)
            return false;
        r.word();
        auto graphic = r.text();
        r.skip(4);
        int trigger = r.byte();
        bool conditional = false;
        for (int i = 0; i < 4; ++i)
            conditional |= (r.byte() & 1) != 0;
        if (!r.skip(32 + 6))
            return false;
        int routes = r.count(16384);
        for (int i = 0; i < routes && r.ok; ++i) {
            r.byte();
            int size = r.byte();
            if (!r.skip(4 * size) || !r.header({1, 0}))
                return false;
        }
        int n = r.count(65536);
        bool automatic = trigger == 1;
        if (trigger == 2 || conditional || !graphic.empty() || routes || (!automatic && n > 1))
            return fail("当前仅支持无条件自动执行的剧情地图");
        if (automatic && !commands.empty())
            return fail("尚未实现并发自动事件");
        for (int i = 0; i < n && r.ok; ++i) {
            Command c;
            if (!c.read(r, extended))
                return false;
            if (automatic)
                commands.push_back(std::move(c));
            else if (c.code)
                return false;
        }
        int features = r.word();
        return r.skip(features > 3 ? 4 : 3) && r.byte() == 0x7a && r.ok;
    }
    bool mapData(Input r) {
        if (!r.header({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'W', 'O', 'L', 'F', 'M', 0, -1, 0, 0, 0}))
            return false;
        int version = r.word();
        r.byte();
        if (version >= 0x65 && !r.unpack())
            return false;
        r.text();
        r.word();
        int w = r.count(4096), h = r.count(4096), n = r.count(8192), layers = 3;
        if (version >= 0x67) {
            r.word();
            layers = r.count(32);
        }
        if (!r.ok || !w || !h || !n || !layers)
            return false;
        bool tiles = true;
        if (r.unicode) {
            if (r.left() < 4)
                return false;
            if (r.word() == -1)
                tiles = false;
            else
                r.pos -= 4;
        }
        if (tiles) {
            auto cells = size_t(w) * h * layers;
            if (cells > r.left() / 4)
                return false;
            for (size_t i = 0; i < cells; ++i)
                if (r.word() != 0)
                    return fail("起始地图需要未实现的图块渲染");
        }
        for (int i = 0; i < n && r.ok; ++i) {
            if (r.byte() != 0x6f || r.word() != 12345)
                return false;
            r.word();
            r.text();
            r.word();
            r.word();
            int pages = r.count(512);
            if (r.word() != 0 || pages != 1 || !page(r, version >= 0x67) || r.byte() != 0x70)
                return false;
        }
        return r.byte() == 0x66 && r.ok && !r.left() && !commands.empty();
    }
    bool read(const Resources &arc) {
        if (!settings({arc.read("basicdata/game.dat", 8 << 20)}))
            return fail("无效的 Game.dat 或显示设置");
        if (!database({arc.read("basicdata/sysdatabase.dat", 16 << 20)}))
            return fail("无法从系统数据库确定起始地图");
        if (!arc.find(mapFile))
            return fail("找不到起始地图 " + mapFile);
        if (!mapData({arc.read(mapFile, 32 << 20)})) {
            if (error.empty())
                error = "无法读取地图事件 " + mapFile;
            return false;
        }
        return true;
    }
};
} // namespace wolf
