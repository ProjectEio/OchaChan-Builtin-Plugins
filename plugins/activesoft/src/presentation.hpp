#pragma once
#include "context.hpp"

namespace activesoft {
struct Presentation : Context {
    string text;
    bool lineBreak = false, shown = false, awaitingClear = false;
    int waitMs = 0;
    size_t bytes = 0;
    u32 waits = 0;
    enum class Modal { None, Save, Load };
    Modal request = Modal::None;
    bool arguments(unsigned count, vector<int> &out) {
        auto &f = calls.back();
        while (count--) {
            if (f.pc >= f.end)
                return false;
            Value v;
            if (!eval(f.module->code[f.pc++], v) || v.isString)
                return false;
            out.push_back(v.number);
        }
        return true;
    }
    bool nextExpr() const {
        auto &f = calls.back();
        return f.pc < f.end && f.module->code[f.pc].op == 0x101;
    }
    bool delay(int ms) {
        if (ms < 0 || ms > 3600000)
            return false;
        if (!ms)
            return true;
        waitMs = ms;
        elapsed += u32(ms);
        shown = true;
        ++waits;
        return true;
    }
    bool transition(int code, bool clear) {
        if (code < -255 || code > 65535)
            return false;
        if (clear) {
            scene.setBackground({});
            scene.clearColor = 0xff000000;
        }
        if (code == -255 || !code)
            return true;
        int ms = code < 0 ? max(16, 4080 / -code) : 400;
        scene.fadeMs = ms;
        return delay(ms);
    }
    bool control(int command) {
        vector<int> a;
        switch (command) {
        case 0x10:
            lineBreak = true;
            return true;
        case 0x11:
            if (text.empty() || awaitingClear)
                return false;
            awaitingClear = shown = true;
            return true;
        case 0x12:
            text.clear();
            lineBreak = false;
            scene.voice.clear();
            scene.face.clear();
            awaitingClear = false;
            return true;
        case 0x17:
            return arguments(1, a) && delay(a[0]);
        case 0x18: {
            auto &f = calls.back();
            if (f.pc + 1 >= f.end)
                return false;
            Value s;
            if (!eval(f.module->code[f.pc++], s) || !arguments(1, a))
                return false;
            return line(s.str());
        }
        case 0x1b:
        case 0x1c:
            if (!arguments(4, a))
                return false;
            screen.layout[command] = a;
            if (command == 0x1b)
                screen.fontSize = a[0];
            else if (a[0] >= 0)
                screen.color = a[0];
            return true;
        default:
            return false;
        }
    }
    bool line(const string &value) {
        bytes += value.size();
        if (bytes > (128u << 20) || text.size() + value.size() + 1 > 16384)
            return false;
        if (lineBreak && !text.empty())
            text += '\n';
        text += value;
        lineBreak = false;
        return true;
    }
    bool media(const Token &t) {
        string key;
        if (!operand(t, key))
            return false;
        vector<int> a;
        switch (t.op) {
        case 0x1304:
            return arguments(1, a) && delay(a[0]);
        case 0x1305:
            if (!scene.voice.empty() || !program->sound(key, true))
                return false;
            scene.voice = key;
            return true;
        case 0x1306:
            scene.voice.clear();
            return true;
        case 0x1307:
        case 0x130e: {
            auto &table = t.op == 0x1307 ? screen.voiceGroups : screen.musicTracks;
            table.clear();
            for (const auto &item : t.args)
                table[item.text] = item.args[0].args[0].number;
            return true;
        }
        case 0x1308:
            if (!program->sound(key))
                return false;
            if (nextExpr() && (!arguments(1, a) || a[0] != 0))
                return false;
            scene.effect = key;
            scene.stopEffect = false;
            return true;
        case 0x1309:
            scene.effect.clear();
            scene.stopEffect = true;
            return true;
        case 0x130b:
            if (!program->sound(key))
                return false;
            scene.music = key;
            return true;
        case 0x130c:
            scene.music.clear();
            return true;
        case 0x1311:
            scene.voice.clear();
            return true;
        case 0x1501:
            return arguments(4, a) && screen.pages.create(a[0], a[1], a[2]);
        case 0x1502:
            if (!arguments(1, a))
                return false;
            screen.pages.erase(a[0]);
            return true;
        case 0x1505:
            return arguments(2, a) && screen.pages.mask(a[0], a[1]);
        case 0x1509:
        case 0x200f: {
            Value id;
            if (!eval(t.args[0], id) || id.isString)
                return false;
            if (t.op == 0x200f && !arguments(2, a))
                return false;
            if (!screen.pages.load(id.number, *program, key, a.empty() ? -1 : a[0],
                                   a.empty() ? -1 : a[1]))
                return false;
            return true;
        }
        case 0x1603:
            if (!arguments(1, a))
                return false;
            screen.objects.erase(a[0]);
            return true;
        case 0x1606: {
            if (!arguments(6, a) || !screen.pages.find(a[1]) || screen.objects.size() >= 2048)
                return false;
            auto &obj = screen.objects[a[0]];
            obj.bitmap = a[1];
            obj.x = a[2];
            obj.y = a[3];
            obj.w = a[4];
            obj.h = a[5];
            return true;
        }
        case 0x1614: {
            if (!arguments(3, a) || u32(a[1]) > 255 || u32(a[2]) > 60000)
                return false;
            auto it = screen.objects.find(a[0]);
            if (it == screen.objects.end())
                return false;
            auto &obj = it->second;
            obj.oldAlpha = obj.alpha;
            obj.alpha = 255 - a[1];
            obj.fadeMs = a[2];
            scene.motionMs = max(scene.motionMs, a[2]);
            return true;
        }
        case 0x1607:
        case 0x1609:
        case 0x160a:
        case 0x1611:
        case 0x1612: {
            if (!arguments(t.op == 0x1609 ? 4 : t.op == 0x1611 || t.op == 0x1612 ? 2 : 1, a))
                return false;
            auto it = screen.objects.find(a[0]);
            if (it == screen.objects.end())
                return false;
            auto &obj = it->second;
            if (t.op == 0x1609) {
                if (u32(a[3]) > 60000)
                    return false;
                obj.oldX = obj.x;
                obj.oldY = obj.y;
                obj.x = a[1];
                obj.y = a[2];
                obj.moveMs = a[3];
                scene.motionMs = max(scene.motionMs, a[3]);
            } else if (t.op == 0x1611)
                obj.priority = a[1];
            else if (t.op == 0x1612)
                obj.bitmap = a[1];
            else
                obj.visible = t.op == 0x1607;
            return true;
        }
        case 0x160d: {
            array<int, 6> region{};
            array<string, 4> cb;
            for (unsigned i = 0; i < 6; ++i) {
                Value field;
                if (!eval(t.args[i], field) || field.isString)
                    return false;
                region[i] = field.number;
            }
            for (unsigned i = 0; i < 4; ++i)
                cb[i] = t.args[i + 6].text;
            if (screen.objects.size() >= 2048)
                return false;
            auto &obj = screen.objects[region[0]];
            if (obj.regions.size() >= 256)
                return false;
            obj.regions.push_back(region);
            obj.callbacks.push_back(std::move(cb));
            return true;
        }
        case 0x2002:
            screen.refresh = false;
            return true;
        case 0x2003:
            screen.refresh = true;
            return true;
        case 0x2004:
        case 0x2005: {
            if (!arguments(t.op == 0x2004 ? 5 : 4, a))
                return false;
            int start = t.op == 0x2004;
            if (a[start] < 0 || a[start + 1] < 0 || a[start + 2] <= 0 || a[start + 3] <= 0 ||
                int64_t(a[start]) + a[start + 2] > 640 ||
                int64_t(a[start + 1]) + a[start + 3] > 480)
                return false;
            copy_n(a.begin() + start, 4, screen.clip.begin());
            if (!start || !a.front())
                return screen.flip(11);
            return true;
        }
        case 0x2008:
            return arguments(8, a) && screen.pages.blit(a);
        case 0x200b:
            return arguments(6, a) && screen.pages.fill(a);
        case 0x2016:
        case 0x2018:
        case 0x2019:
            return arguments(1, a) && transition(a[0], t.op != 0x2019);
        case 0x201c:
        case 0x201d: {
            if (nextExpr() && !arguments(2, a))
                return false;
            if (!(t.op == 0x201c && key.empty()) && !program->graphic(key))
                return false;
            if (t.op == 0x201d)
                scene.setBackground(key);
            else
                scene.actor = key;
            if (!a.empty()) {
                int id = t.op == 0x201d ? 11 : 12;
                if (!key.empty() && !screen.pages.load(id, *program, key, a[0], a[1]))
                    return false;
                if (key.empty())
                    screen.pages.erase(id);
            }
            return true;
        }
        case 0x201f:
            if (!program->graphic(key))
                return false;
            scene.face = key;
            return true;
        case 0x2022: {
            if (!arguments(2, a))
                return false;
            auto src = screen.pages.find(a[0]);
            auto dest = screen.pages.find(a[1]);
            return src && dest;
        }
        case 0x2023: {
            if (!arguments(1, a) || !screen.flip(11))
                return false;
            return transition(a[0], false);
        }
        case 0x2024:
        case 0x2025: {
            if (!arguments(1, a))
                return false;
            screen.previous = screen.visible;
            screen.visible.reset();
            screen.previousColor = scene.clearColor;
            screen.threshold.reset();
            scene.setBackground({});
            scene.clearColor = t.op == 0x2024 ? 0xff000000 : 0xffffffff;
            return transition(a[0], false);
        }
        case 0x202c: {
            if (!arguments(3, a) || !screen.pages.find(a[0]) || !screen.flip(11) || a[1] < -255 ||
                a[1] > 255 || !a[1] || a[2] < 0 || a[2] > 255)
                return false;
            screen.threshold = screen.pages.bitmaps.at(a[0]);
            screen.step = a[1];
            screen.weight = a[2];
            scene.fadeMs = clamp(((256 + a[2]) / abs(a[1])) * 16, 16, 8192);
            return delay(scene.fadeMs);
        }
        case 0x2026:
        case 0x202d:
            for (auto &v : t.args) {
                if (screen.gallery.size() >= 8192)
                    return false;
                screen.gallery.push_back(v.text);
            }
            return true;
        default:
            return false;
        }
    }
    bool settings(const Token &t) {
        vector<int> a;
        u32 count = 0;
        switch (t.op) {
        case 0x483:
            count = 4;
            break;
        case 0x484:
        case 0x485:
        case 0x486:
        case 0x494:
        case 0x495:
            count = 1;
            break;
        case 0x496:
        case 0x49a:
            count = 2;
            break;
        case 0x49b:
            screen.layout.erase(0x49a);
            return true;
        case 0x1002:
            screen.saveEnabled = true;
            return true;
        case 0x1003:
            screen.saveEnabled = false;
            return true;
        case 0x1108:
            screen.skip = false;
            return true;
        case 0x1115:
            screen.blockMenu = true;
            return true;
        case 0x1116:
            screen.blockMenu = false;
            return true;
        case 0x112a:
            screen.historyEnabled = false;
            return true;
        case 0x112b:
            screen.historyEnabled = true;
            return true;
        case 0x112c:
            return true;
        case 0x112d:
            return true;
        case 0x1201:
        case 0x1206:
            count = 4;
            break;
        case 0x1207:
        case 0x120d:
            count = 2;
            break;
        case 0x1205:
            text.clear();
            scene.face.clear();
            lineBreak = false;
            return true;
        case 0x120b:
        case 0x120c:
            count = 3;
            break;
        case 0x120e: {
            string s;
            if (!operand(t, s) || screen.lines.size() >= 512)
                return false;
            screen.lines.push_back({s, screen.originX, screen.originY, screen.fontSize,
                                    u32(screen.color), u32(screen.shadow)});
            return true;
        }
        case 0x1301:
        case 0x1302:
            shown = true;
            return true;
        case 0x1303:
            return true;
        case 0x1401:
            screen.hidden = true;
            return true;
        case 0x1402:
            screen.hidden = false;
            return true;
        case 0x1403:
            return true;
        case 0x1408:
            return true;
        case 0x1404:
        case 0x1405:
            request = t.op == 0x1404 ? Modal::Save : Modal::Load;
            shown = true;
            return true;
        case 0x1409:
        case 0x140a:
            count = 6;
            break;
        case 0x140b:
            count = 2;
            break;
        case 0x140c:
        case 0x140d:
        case 0x140f:
            count = 4;
            break;
        case 0x140e:
            count = 1;
            break;
        default:
            return media(t);
        }
        if (!arguments(count, a))
            return false;
        screen.layout[t.op] = a;
        if (t.op == 0x120b)
            screen.fontSize = a[0];
        if (t.op == 0x120c) {
            screen.originX = a[1];
            screen.originY = a[2];
        }
        if (t.op == 0x120d) {
            screen.color = a[0];
            screen.shadow = a[1];
        }
        return true;
    }
};
} // namespace activesoft
