#pragma once
#include "runtime/scene_state.hpp"
#include <charconv>

namespace livemaker {
using namespace ocha::playback;
struct Input {
    const u8 *p, *end;
    bool good = true;
    size_t left() const { return size_t(end - p); }
    bool skip(size_t n) {
        if (n > left())
            return good = false;
        p += n;
        return true;
    }
    int byte() { return skip(1) ? p[-1] : 0; }
    int integer() { return skip(4) ? int32_t(le(p - 4)) : 0; }
    int count(int limit = 4096) {
        auto n = integer();
        if (n < 0 || n > limit) {
            good = false;
            return 0;
        }
        return n;
    }
    string text() {
        int n = count(1 << 18);
        if (!skip(n) || memchr(p - n, 0, n)) {
            good = false;
            return {};
        }
        return utf8({(const char *)p - n, size_t(n)});
    }
};
struct Value {
    int kind = 1, number = 0;
    string s;
    bool read(Input &in) {
        kind = in.byte();
        if (kind == 0 || kind == 4)
            s = in.text();
        else if (kind == 1)
            number = in.integer();
        else if (kind == 3)
            number = in.byte();
        else
            return false;
        return in.good;
    }
};
struct Expr {
    struct Operation {
        int op;
        string name;
        vector<Value> args;
    };
    vector<Operation> ops;
    bool read(Input &in) {
        int n = in.count(128);
        for (int i = 0; i < n; ++i) {
            Operation op{in.byte(), in.text(), {}};
            int size = in.count(2);
            if (op.name.empty() || op.name.size() > 512 || op.op < 1 || op.op > 20 || op.op == 10 ||
                op.op == 11 || size != (op.op == 1 ? 1 : 2))
                return false;
            op.args.resize(size);
            for (auto &arg : op.args)
                if (!arg.read(in))
                    return false;
            ops.push_back(std::move(op));
        }
        return in.good;
    }
    using Vars = unordered_map<string, Value>;
    bool eval(Vars &vars, Value &v) const {
        v = {};
        for (auto &op : ops) {
            auto get = [&](Value &a) {
                if (a.kind != 0)
                    return true;
                auto i = vars.find(a.s);
                if (i == vars.end())
                    return false;
                a = i->second;
                return true;
            };
            v = op.args[0];
            if (!get(v))
                return false;
            if (op.op != 1) {
                auto second = op.args[1];
                if (!get(second))
                    return false;
                if (v.kind == 4 || second.kind == 4) {
                    if (v.kind != second.kind)
                        return false;
                    if (op.op == 19 && v.s.size() + second.s.size() <= 65536)
                        v.s += second.s;
                    else if (op.op == 12 || op.op == 20) {
                        int result = (v.s == second.s) == (op.op == 12);
                        v = {};
                        v.number = result;
                    } else
                        return false;
                } else {
                    int64_t x = v.number, y = second.number;
                    switch (op.op) {
                    case 2:
                        x += y;
                        break;
                    case 3:
                        x -= y;
                        break;
                    case 4:
                        x *= y;
                        break;
                    case 5:
                        if (!y)
                            return false;
                        x /= y;
                        break;
                    case 6:
                        if (!y)
                            return false;
                        x %= y;
                        break;
                    case 7:
                        x |= y;
                        break;
                    case 8:
                        x &= y;
                        break;
                    case 9:
                        x ^= y;
                        break;
                    case 12:
                        x = x == y;
                        break;
                    case 13:
                        x = x > y;
                        break;
                    case 14:
                        x = x < y;
                        break;
                    case 15:
                        x = x >= y;
                        break;
                    case 16:
                        x = x <= y;
                        break;
                    case 17:
                        if (y < 0 || y >= 32)
                            return false;
                        x = u32(x) << y;
                        break;
                    case 18:
                        if (y < 0 || y >= 32)
                            return false;
                        x >>= y;
                        break;
                    case 20:
                        x = x != y;
                        break;
                    default:
                        return false;
                    }
                    v.number = int32_t(x);
                }
            }
            if (vars.size() >= 1024 || v.s.size() > 65536)
                return false;
            vars[op.name] = v;
        }
        return true;
    }
};

struct Page {
    string text, image;
    u32 color = 0;
    int fade = 0;
};
struct Scenario {
    vector<Page> pages;
    size_t pausedAt = 0;
    bool pause(Page &page) {
        if (!page.text.empty() && pausedAt != page.text.size()) {
            if (pages.size() >= 4096)
                return false;
            pages.push_back(page);
            pausedAt = page.text.size();
            page.fade = 0;
        }
        return true;
    }
    bool event(string data, Page &page) {
        if (!data.empty() && data.front() == 1)
            data.erase(0, 1);
        vector<string> args;
        for (size_t start = 0; start < data.size();) {
            auto end = data.find("\r\n", start);
            args.push_back(data.substr(start, end - start));
            if (end == string::npos)
                break;
            start = end + 2;
        }
        if (args.empty())
            return true;
        auto &name = args[0];
        if (name == "PAUSE")
            return pause(page);
        if (name == "MESON" && args.size() == 2) {
            auto begin = args[1].data(), end = begin + args[1].size();
            auto r = from_chars(begin, end, page.fade);
            return r.ec == errc{} && r.ptr == end && page.fade >= 0 && page.fade <= 10000;
        }
        if (name == "CREATECG" && args.size() >= 4 && lower(args[1]) == "background" &&
            args[3] == "NORMAL") {
            auto &src = args[2];
            if (src.size() == 7 && src.front() == '$') {
                u32 bgr = 0;
                auto end = src.data() + 7;
                auto r = from_chars(src.data() + 1, end, bgr, 16);
                if (r.ec != errc{} || r.ptr != end)
                    return false;
                page.color = 0xff000000 | (bgr & 0xff00) | ((bgr & 0xff) << 16) | (bgr >> 16);
                page.image.clear();
            } else {
                page.image = resourceName(src);
                page.color = 0;
                if (!ocha_valid_path(page.image.c_str()) ||
                    !(page.image.ends_with(".png") || page.image.ends_with(".bmp") ||
                      page.image.ends_with(".jpg")))
                    return false;
            }
            return true;
        }
        return name == "MESEND" || name == "MENUENABLED";
    }
    bool read(Input &source) {
        int bytes = source.count(4 << 20);
        if (bytes < 9 || !source.skip(bytes))
            return false;
        Input r{source.p - bytes, source.p};
        if (memcmp(r.p, "TpWord105", 9))
            return false;
        r.skip(9);
        int n = r.count();
        for (int i = 0; i < n && r.good; ++i) {
            r.skip(22);
            r.text();
            r.text();
            r.skip(8);
        }
        n = r.count();
        for (int i = 0; i < n && r.good; ++i) {
            r.integer();
            if (!r.text().empty())
                return false;
        }
        n = r.count();
        for (int i = 0; i < n && r.good; ++i) {
            r.integer();
            if (!r.text().empty() || !r.text().empty())
                return false;
        }
        int glyphs = r.count(200000);
        Page page;
        for (int i = 0; i < glyphs && r.good; ++i) {
            int kind = r.byte();
            if (r.integer() > 0)
                return false;
            if (kind == 1) {
                if (r.integer() > 0)
                    return false;
                r.integer();
                int lo = r.byte(), hi = r.byte();
                r.integer();
                if (!lo)
                    return false;
                char encoded[] = {char(hi), char(lo)};
                page.text += utf8({encoded + (hi ? 0 : 1), size_t(hi ? 2 : 1)});
            } else if (kind == 2)
                r.skip(10);
            else if (kind == 3) {
                int action = r.byte();
                if (!action)
                    page.text += '\n';
                else if (action <= 3) {
                    if (!pause(page))
                        return false;
                    // The pause marker waits for input inside the same text box.
                    if (action != 2) {
                        page.text.clear();
                        pausedAt = 0;
                    }
                } else
                    return false;
            } else if (kind == 6) {
                if (!event(r.text(), page))
                    return false;
            } else if (kind != 4 && kind != 5)
                return false;
            if (page.text.size() > 16384 || pages.size() > 4096)
                return false;
        }
        if (!pause(page))
            return false;
        return r.good && !r.left() && !pages.empty();
    }
};

struct Command {
    int op = 0, line = 0, target = 0;
    bool muted = false;
    string file, name;
    Expr expr;
    Scenario scenario;
    bool read(Input &r) {
        op = r.byte();
        if (r.integer() != 0)
            return false;
        muted = r.byte() != 0;
        r.byte();
        line = r.integer();
        Expr aux;
        switch (op) {
        case 3:
            name = r.text();
            break;
        case 4:
        case 5:
            file = resourceName(r.text());
            target = r.integer();
            if (op == 5 && !r.text().empty())
                return false;
            if (!expr.read(r))
                return false;
            if (op == 5 && r.integer() != 0)
                return false;
            break;
        case 6:
        case 14:
        case 28:
            if (!expr.read(r))
                return false;
            break;
        case 7: {
            Expr time, stop;
            if (!expr.read(r) || !time.read(r) || !stop.read(r))
                return false;
            Expr::Vars vars;
            Value v;
            if (!time.eval(vars, v) || v.number || !stop.eval(vars, v) || v.number)
                return false;
            break;
        }
        case 15:
            name = r.text();
            r.byte();
            if (!expr.read(r) || r.byte() != 0)
                return false;
            break;
        case 20:
            if (!scenario.read(r))
                return false;
            for (int i = 0; i < 4; ++i) {
                Expr option;
                if (!option.read(r))
                    return false;
            }
            break;
        case 45:
            break;
        default:
            return false;
        }
        return r.good;
    }
};
struct Chart {
    vector<Command> code;
    unordered_map<int, size_t> labels;
    int bad = -1;
    bool load(const Bytes &data) {
        if (data.size() < 17)
            return false;
        Input r{data.data(), data.data() + data.size()};
        if (r.integer() != 117)
            return false;
        r.byte();
        auto commands = r.count(256), size = r.count(2048);
        if (!commands || !r.skip(size_t(commands) * size))
            return false;
        int n = r.count(32768);
        for (int i = 0; i < n && r.good; ++i) {
            Command c;
            if (!c.read(r)) {
                bad = c.op;
                return false;
            }
            if (c.op == 3 && !labels.emplace(c.line, code.size()).second)
                return false;
            code.push_back(std::move(c));
        }
        return r.good && !r.left() && !code.empty();
    }
};
} // namespace livemaker
