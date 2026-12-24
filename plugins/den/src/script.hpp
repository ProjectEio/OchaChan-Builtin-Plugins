#pragma once
#include "media.hpp"
#include "runtime/scene_state.hpp"

namespace den {
// Signed integer expressions in tag arguments. Lexing is intentionally
// independent of the leading zeroes in file IDs and variable subscripts.
inline bool expression(string_view s, int &result) {
    if (s.empty() || s.size() > 63)
        return false;
    int64_t sum = 0, term = 0;
    char op = '+';
    if (s.front() == '-') {
        op = '-';
        s.remove_prefix(1);
    }
    for (;;) {
        auto j = s.find_first_not_of("0123456789");
        int v;
        if (!decimal(s.substr(0, j), v) || v > 1000000)
            return false;
        if (op == '*')
            term *= v;
        else if (op == '/') {
            if (!v)
                return false;
            term /= v;
        } else {
            sum += term;
            term = op == '-' ? -v : v;
        }
        if (term < -1000000 || term > 1000000)
            return false;
        if (j == s.npos)
            break;
        op = s[j];
        if (op != '+' && op != '-' && op != '*' && op != '/')
            return false;
        s.remove_prefix(j + 1);
    }
    sum += term;
    if (sum < -1000000 || sum > 1000000)
        return false;
    result = int(sum);
    return true;
}

enum class Op {
    Passage,
    Label,
    Jump,
    If,
    EndIf,
    Calc,
    MenuStart,
    MenuAdd,
    MenuEnd,
    Exit,
    Name,
    Voice,
    Text,
    PW,
    Wait,
    SnapShot,
    Create,
    Load,
    LoadBG2,
    LoadAnimation,
    LayerSkip,
    LayerState,
    LayerReset,
    Erase,
    Offset,
    Scroll,
    ScrollEx,
    Alpha,
    Rotate,
    Scale,
    BltMode,
    EyeBlink,
    Blur,
    BlurAlpha,
    Camera,
    Yugami,
    YugamiEnd,
    Effect,
    ThreadLoad,
    ThreadWait,
    ThreadClear,
    BGMPlay,
    BGMFade,
    BGMVolume,
    BGMStop,
    SELoad,
    SEPlay,
    SEFadeIn,
    SEFadeOut,
    SEStop,
    Font,
    TextSpeed,
    Hanko
};
struct Syntax {
    Op op;
    string_view counts;
};
inline const map<string, Syntax> grammar = {{"label", {Op::Label, "12"}},
                                            {"jump", {Op::Jump, "1"}},
                                            {"if", {Op::If, "1"}},
                                            {"endif", {Op::EndIf, "0"}},
                                            {"calc", {Op::Calc, "2"}},
                                            {"menustart", {Op::MenuStart, "0"}},
                                            {"menuadd", {Op::MenuAdd, "2"}},
                                            {"menuend", {Op::MenuEnd, "0"}},
                                            {"exit", {Op::Exit, "0"}},
                                            {"name", {Op::Name, "01"}},
                                            {"voice", {Op::Voice, "2"}},
                                            {"text", {Op::Text, "48"}},
                                            {"pw", {Op::PW, "0"}},
                                            {"wait", {Op::Wait, "1"}},
                                            {"snapshot", {Op::SnapShot, "1"}},
                                            {"create", {Op::Create, "6"}},
                                            {"load", {Op::Load, "2"}},
                                            {"loadbg2", {Op::LoadBG2, "2"}},
                                            {"loadanimation", {Op::LoadAnimation, "3"}},
                                            {"layerskip", {Op::LayerSkip, "2"}},
                                            {"layerstate", {Op::LayerState, "3"}},
                                            {"layerreset", {Op::LayerReset, "1"}},
                                            {"erase", {Op::Erase, "34"}},
                                            {"offset", {Op::Offset, "34"}},
                                            {"scroll", {Op::Scroll, "34"}},
                                            {"scrollex", {Op::ScrollEx, "34"}},
                                            {"alpha", {Op::Alpha, "3"}},
                                            {"rotate", {Op::Rotate, "56"}},
                                            {"scale", {Op::Scale, "34"}},
                                            {"bltmode", {Op::BltMode, "2"}},
                                            {"eyeblink", {Op::EyeBlink, "1"}},
                                            {"blur", {Op::Blur, "13"}},
                                            {"bluralpha", {Op::BlurAlpha, "2"}},
                                            {"camera", {Op::Camera, "15"}},
                                            {"yugami", {Op::Yugami, "4"}},
                                            {"yugamiend", {Op::YugamiEnd, "1"}},
                                            {"effect", {Op::Effect, "234"}},
                                            {"threadload", {Op::ThreadLoad, "1"}},
                                            {"threadwait", {Op::ThreadWait, "0"}},
                                            {"threadclear", {Op::ThreadClear, "0"}},
                                            {"bgmplay", {Op::BGMPlay, "1"}},
                                            {"bgmfade", {Op::BGMFade, "12"}},
                                            {"bgmvolume", {Op::BGMVolume, "2"}},
                                            {"bgmstop", {Op::BGMStop, "0"}},
                                            {"seload", {Op::SELoad, "2"}},
                                            {"seplay", {Op::SEPlay, "2"}},
                                            {"sefadein", {Op::SEFadeIn, "2"}},
                                            {"sefadeout", {Op::SEFadeOut, "2"}},
                                            {"sestop", {Op::SEStop, "1"}},
                                            {"font", {Op::Font, "2"}},
                                            {"textspeed", {Op::TextSpeed, "1"}},
                                            {"hanko", {Op::Hanko, "1"}}};

struct Instruction {
    Op op = Op::Passage;
    unsigned row = 0;
    size_t destination = 0;
    int argc = 0;
    array<int, 6> n{};
    string value;
    struct Speaker {
        string name, text, voice;
        int layer = -1;
    };
    vector<Speaker> speakers;
};
struct Unit {
    string entry;
    vector<Instruction> code;
    map<string, size_t> labels;
    vector<size_t> conditions;
    bool menu = false;
    set<int> options;
    bool add(Instruction in) {
        if (code.size() >= 200000)
            return false;
        switch (in.op) {
        case Op::Label:
            if (!labels.emplace(lower(in.value), code.size()).second)
                return false;
            break;
        case Op::If:
            if (conditions.size() >= 64)
                return false;
            conditions.push_back(code.size());
            break;
        case Op::EndIf:
            if (conditions.empty())
                return false;
            code[conditions.back()].destination = code.size() + 1;
            conditions.pop_back();
            break;
        case Op::MenuStart:
            if (menu)
                return false;
            menu = true;
            options.clear();
            break;
        case Op::MenuAdd:
            if (!menu || options.size() >= 16 || !options.insert(in.n[0]).second)
                return false;
            break;
        case Op::MenuEnd:
            if (!menu || options.empty())
                return false;
            menu = false;
            break;
        default:
            if (menu)
                return false;
            break;
        }
        code.push_back(std::move(in));
        return true;
    }
    bool parseTag(const string &tag, unsigned row) {
        auto w = words(tag);
        if (w.empty())
            return false;
        auto name = lower(w.front());
        auto it = grammar.find(name);
        if (it == grammar.end())
            return false;
        Instruction in;
        in.row = row;
        in.op = it->second.op;
        if (in.op == Op::Text)
            w = words(tag, true);
        in.argc = int(w.size() - 1);
        if (in.argc > 8 || it->second.counts.find(char('0' + in.argc)) == string::npos)
            return false;
        auto &n = in.n;
        switch (in.op) {
        case Op::Label:
        case Op::Jump:
            in.value = w[1];
            if (in.argc == 2)
                in.value += " " + w[2];
            break;
        case Op::Name:
            if (in.argc)
                in.value = w[1];
            break;
        case Op::Text:
            for (int j = 1; j <= in.argc; j += 4) {
                Instruction::Speaker s;
                s.name = w[j];
                s.text = w[j + 1];
                s.voice = w[j + 3];
                if (lower(w[j + 2]) != "none" && !decimal(w[j + 2], s.layer))
                    return false;
                if (s.layer < -1 || s.layer > 255 || (s.voice != "-1" && !digits(s.voice)))
                    return false;
                in.speakers.push_back(std::move(s));
            }
            break;
        case Op::If: {
            string_view t = w[1];
            auto b = t.find(']');
            if (!t.starts_with('[') || b == t.npos || !decimal(t.substr(1, b - 1), n[0]) ||
                n[0] < 0 || n[0] >= 4096)
                return false;
            t.remove_prefix(b + 1);
            if (!t.starts_with("!=") && !t.starts_with("=="))
                return false;
            n[2] = t.starts_with("!=");
            if (!expression(t.substr(2), n[1]))
                return false;
            break;
        }
        case Op::ThreadLoad:
            in.value = lower(w[1]);
            break;
        case Op::Load:
        case Op::LoadBG2:
        case Op::SELoad:
        case Op::MenuAdd:
        case Op::Voice:
            if (!decimal(w[1], n[0]))
                return false;
            in.value = in.op == Op::MenuAdd ? w[2] : lower(w[2]);
            break;
        case Op::LayerState:
            if (!decimal(w[1], n[0]))
                return false;
            for (int j = 1; j <= 2; ++j) {
                auto state = lower(w[j + 1]);
                if (state != "play" && state != "stop")
                    return false;
                n[j] = state == "play";
            }
            break;
        default:
            if (in.argc > 6)
                return false;
            for (int j = 0; j < in.argc; ++j) {
                if (in.op == Op::Erase && j == 3) {
                    in.value = lower(w[j + 1]);
                    break;
                }
                if (!expression(w[j + 1], n[j]))
                    return false;
            }
        }
        return add(std::move(in));
    }
    bool parse(Media &game, const string &file) {
        entry = file;
        string pending;
        unsigned start = 0;
        if (!game.lines(file, [&](const string &line, unsigned row) {
                size_t at = 0;
                while (at < line.size()) {
                    if (!pending.empty() || line[at] == '<') {
                        if (pending.empty()) {
                            start = row;
                            ++at;
                        }
                        auto end = line.find('>', at);
                        if (line.find('<', at) < end)
                            return false;
                        pending += line.substr(at, end - at);
                        if (pending.empty() || pending.size() > 8192)
                            return false;
                        if (end == line.npos) {
                            if (!lower(pending).starts_with("text "))
                                return false;
                            pending += " ";
                            break;
                        }
                        if (!parseTag(pending, start))
                            return false;
                        pending.clear();
                        at = end + 1;
                    } else {
                        auto end = line.find('<', at);
                        auto body = trim(line.substr(at, end - at));
                        if (body.find('>') != body.npos)
                            return false;
                        if (!body.empty() && !words(body).empty()) {
                            Instruction in;
                            in.row = row;
                            in.value = std::move(body);
                            if (!add(std::move(in)))
                                return false;
                        }
                        if (end == line.npos)
                            break;
                        at = end;
                    }
                }
                return true;
            }))
            return false;
        if (!pending.empty() || !conditions.empty() || menu || code.empty())
            return game.fail("指令不完整 " + file);
        for (auto &in : code)
            if (in.op == Op::Jump) {
                auto it = labels.find(lower(in.value));
                if (it == labels.end())
                    return game.fail("跳转标签不存在 " + file + " #" + to_string(in.row));
                in.destination = it->second;
            }
        return true;
    }
};
struct Program : Media {
    vector<Unit> units;
    // Only an explicit mode menu before the first scene can partition a
    // release. Keep original answer indices for persisted bookmarks.
    map<pair<size_t, int>, string> unavailable;
    bool compile() {
        if (!tables())
            return false;
        map<int, string> scripts;
        size_t bytes = 0;
        for (auto &[k, e] : files) {
            if (!k.starts_with("script/script") || !k.ends_with(".txt"))
                continue;
            auto id = string_view(k).substr(13, k.size() - 17);
            int n;
            if (!digits(id) || !decimal(id, n) || !scripts.emplace(n, k).second ||
                scripts.size() > 16 || (bytes += e.size) > 16u << 20)
                return fail("剧本编号重复或容量超限");
        }
        for (auto &[id, k] : scripts) {
            Unit unit;
            if (!unit.parse(*this, k))
                return false;
            units.push_back(std::move(unit));
        }
        return !units.empty() || fail("未找到 scriptNNN.txt");
    }
};
} // namespace den
