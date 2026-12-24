#pragma once
#include "package.hpp"

namespace ocha::mages {
// Only the immediate-expression subset used by the PC scenario compiler.
// The last two bytes are the priority and end of expression.
struct Sc3 {
    Bytes bytes;
    u32 code = 0, strings = 0, heap = 0;
    bool open(Bytes data) {
        bytes = std::move(data);
        if (bytes.size() < 16 || memcmp(bytes.data(), "SC3\0", 4))
            return false;
        strings = le(&bytes[4]);
        heap = le(&bytes[8]);
        code = le(&bytes[12]);
        return code >= 16 && code % 4 == 0 && code <= strings && strings <= heap &&
               heap <= bytes.size() && (heap - strings) % 4 == 0;
    }
    u32 label(u32 id) const {
        if (id >= (code - 12) / 4)
            return 0;
        u32 p = le(&bytes[12 + 4 * id]);
        return p >= code && p < strings ? p : 0;
    }
    template <size_t N> bool at(u32 p, const char (&tag)[N]) const {
        return p < strings && N - 1 <= strings - p && !memcmp(&bytes[p], tag, N - 1);
    }
    bool number(u32 &p, u32 &value) const {
        if (p >= strings || bytes[p] < 0x80)
            return false;
        u8 tag = bytes[p];
        constexpr unsigned lengths[] = {1, 2, 3, 5};
        u32 n = lengths[(tag >> 5) - 4];
        if (strings - p < n + 2 || bytes[p + n] || bytes[p + n + 1])
            return false;
        if (n == 1)
            value = tag & 31;
        if (n == 2)
            value = (tag & 31) * 256 + bytes[p + 1];
        if (n == 3)
            value = le16(&bytes[p + 1]);
        if (n == 5)
            value = le(&bytes[p + 1]);
        p += n + 2;
        return true;
    }
    bool message(u32 &p, u32 id, u32 &voice) const {
        if (p >= strings)
            return false;
        u8 flags = bytes[p++];
        if ((flags != 0 && flags != 3) || !number(p, voice))
            return false;
        if (flags) {
            u32 actor;
            if (at(p, "\x28\x0a")) {
                p += 2;
                if (p >= strings || bytes[p] < 0x80 || bytes[p] >= 0xc0)
                    return false;
                p += bytes[p] < 0xa0 ? 1 : 2;
                if (!at(p, "\x14\0"))
                    return false;
                p += 2;
            } else if (!number(p, actor))
                return false;
            if (!number(p, actor))
                return false;
        } else if (voice)
            return false;
        if (!at(p + 2, "\x01\x0d\0") || le16(&bytes[p]) != id)
            return false;
        p += 5;
        return true;
    }
};

// MACROSYS uses aliases for several speeds. Read their arguments from the
// script so aliases sharing one code address produce exactly the same ramp.
struct VisualMacros {
    struct Preset {
        enum Kind { None, Cover, Reveal, Flash, Shake } kind = None;
        u32 ticks = 0, value = 0;
    };
    array<Preset, 888> table{};
    array<array<int, 4>, 12> order{};
    // MACROSYS 116 looks up Work[1] in the pairs at label 126.
    // RGB is a multiplier on the actor planes only, including lips.
    map<u32,u32> lighting;
    u32 actorTint(u32 bg) const {
        auto it = lighting.find(bg);
        return it == lighting.end() ? 0xffffff : it->second;
    }
    VisualMacros() {
        for (auto &row : order)
            row = {9,7,5,3};
    }
    void load(const Sc3 &code) {
        lighting.clear();
        u32 start=code.label(126), stop=code.label(127);
        if (start && stop > start && stop-start<=8*1024 && (stop-start)%8==0 &&
            le(&code.bytes[stop-8])==UINT32_MAX) {
            for (u32 i=start; i<stop-8; i+=8) {
                u32 bg=le(&code.bytes[i]), rgb=le(&code.bytes[i+4]);
                if (bg<32768 && rgb<=0xffffff) lighting.emplace(bg,rgb);
            }
        }
        for (u32 index = 147; index < 159; ++index) {
            auto p = code.label(index);
            if (!p) continue;
            for (int i = 0; i < 8 && code.at(p, "\xfe\x28\x0a\xc0") &&
                                code.at(p+6,"\x14\x14\0"); ++i) {
                u32 addr = le16(&code.bytes[p+4]), level;
                p += 9;
                if (!code.number(p,level) || level > 100) break;
                if (addr >= 5110 && addr <= 5230 && (addr-5110)%40==0)
                    order[index-147][(addr-5110)/40] = int(level);
            }
        }
        for (u32 index=658;index<797;++index) {
            u32 p=code.label(index), color=0, ticks;
            if (!p) continue;
            bool up = code.at(p, "\xfe\x2d\x0a\xa0\x2f\x14\x14\0");
            if (up && !code.number(p+=8, color)) continue;
            if (!code.at(p, "\xfe\x2d\x0a\xa0\x30\x14\x14\0") ||
                !code.number(p+=8,ticks) || ticks>512 ||
                !code.at(p,"\0\7") || code.strings-p<4 ||
                le16(&code.bytes[p+2])!=(up?775:797)) continue;
            table[index]={up?Preset::Cover:Preset::Reveal,ticks,color&0xffffffu};
        }
        for (u32 index=804;index<888;++index) {
            bool flash = index <= 816;
            if (!flash && index < 846) continue;
            u32 p=code.label(index),count,level;
            if (!p) continue;
            if (code.at(p,"\0\x0b")) p+=6;
            if (!code.at(p,"\xfe\x28\x0a\x81\x14\x14\0") ||
                !code.number(p+=7,count) || count>512 ||
                !code.at(p,"\xfe\x28\x0a\x82\x14\x14\0") ||
                !code.number(p+=7,level)) continue;
            table[index]={flash?Preset::Flash:Preset::Shake,count,level};
        }
    }
};

enum class Op {
    Say,
    Background,
    EntryBackground,
    CloseWindow,
    CopyBackground,
    Handset,
    LensFade,
    VisualMacro,
    Wait,
    ColorField,
    Defocus,
    FocusRamp,
    FocusActor,
    Camera,
    Move,
    BeginGroup,
    EndGroup,
    Transition,
    Swap,
    Visibility,
    LoadActor,
    ActorField,
    HideActors,
    Music,
    Effect,
    StopEffect,
    Jump,
    Phone,
    Route,
    Macro,
    Date,
    MailWork,
    MailFlag,
    MailTest,
    MailCase,
    MailVisit,
    MailVisited,
    MailRepeat,
    Expire,
    Dial,
    Address,
    ContactCase,
    Timer,
    Retry,
    Tip,
    Forum,
    BoardFade,
    Movie,
    MovieLayer,
    Illustration,
    Award
};
struct Cue {
    Op op;
    u32 a, b = 0;
};
// The SC3 display commands address the compact glyph stream. Keep
// them beside the readable text, so the backlog, mail search and
// speaker lookup never treat a coordinate byte as a character.
struct TextDirective {
    enum Kind : u8 { Wait=8, Size=12, Center=15, Down=17, Left=18, Position=19 };
    u32 offset;
    Kind kind;
    u32 value;
};
struct Chapter {
    u32 firstLine = 0;
    u32 start = 0, next = 0, alternate = 0, condition = 0, mail = 999;
    u64 completion = 0;
    u32 addContacts=0,removeContacts=0;
    vector<Cue> cues;
    // The PC checks a phone trigger at the end of each
    // eligible line. Repeated tests all lead to the same branch.
    map<u32,vector<u32>> phoneTests;
    map<u32,u32> phoneRetry;
    map<u32,vector<TextDirective>> typography;
    vector<string> lines;
};

// MAIN00 selects scripts with Load(3, file) / CallFar(3, label). Its switch
// cases, phone tests and jumps join paths or return to the clear-flag script.
inline bool routes(const Sc3 &main, const map<u32, string> &names, map<u32, Chapter> &out) {
    struct Call {
        u32 pos, end, script, start;
    };
    vector<Call> calls;
    for (u32 i = main.code; i < main.strings; ++i) {
        if (!main.at(i, "\0\4\x83\0\0"))
            continue;
        u32 p = i + 5, id;
        if (!main.number(p, id) || !main.at(p, "\0\x0d\x83\0\0") || main.strings - p < 9)
            return false;
        auto it = names.find(id);
        if (it == names.end() || calls.size() >= 512)
            return false;
        if (it->second == "clrflg.scx")
            id = 0;
        else if (!it->second.starts_with("sg"))
            return false;
        calls.push_back({i, p + 9, id, le16(&main.bytes[p + 5])});
    }
    if (calls.empty() || calls.back().script)
        return false;
    for (size_t n = 0; n + 1 < calls.size(); ++n) {
        auto [pos, end, id, start] = calls[n];
        if (!id)
            continue;
        if (out.contains(id))
            return false;
        auto &part = out[id];
        part.start = start;
        part.next = calls[n + 1].script;
        for (u32 address = end; address < calls[n + 1].pos; ++address) {
            if (main.at(address,"\x10\x37\x0f") || main.at(address,"\x10\x37\x10")) {
                u32 p=address+3, who;
                if (main.number(p,who) && who<13) {
                    auto &bits=main.bytes[address+2]==15?part.addContacts:part.removeContacts;
                    bits|=1u<<who;
                }
            }
            if (!main.at(address, "\0\x2f\1"))
                continue;
            u32 at = address + 3, award;
            if (main.number(at, award) && award < 48)
                part.completion |= u64(1) << award;
        }
        auto target = [&](u32 address) -> u32 {
            if (address + 2 > main.strings)
                return 0;
            u32 dest = main.label(le16(&main.bytes[address]));
            if (dest <= pos)
                return 0;
            for (size_t j = n + 1; j < calls.size(); ++j)
                if (calls[j].pos >= dest)
                    return calls[j].script;
            return 0;
        };
        if (main.at(end, "\0\7")) {
            part.next = target(end + 2);
        } else if (main.at(end, "\0\x1f\x28\x0a\xa3\xff\x14\0")) {
            u32 p = end + 8;
            for (auto dest : {&part.next, &part.alternate}) {
                if (!main.at(p, "\0\x20"))
                    return false;
                p += 2;
                if (!main.number(p, *dest) || !*dest || target(p) != *dest)
                    return false;
                p += 2;
            }
        } else if (main.at(end, "\x10\x37\2")) {
            u32 p = end + 4, mail;
            if (!main.number(p, mail) || mail >= 999)
                return false;
            part.condition = main.bytes[end + 3];
            part.mail = mail;
            part.alternate = target(p);
            if (main.at(p + 2, "\0\7"))
                part.next = target(p + 4);
        }
    }
    return !out.empty();
}

// The display stream has two-byte glyphs and one-byte controls. Store ruby
// and color only for the renderer, keeping a plain mode for text consumers.
inline bool glyphs(const u8 *p, const u8 *end, string &line, bool rich = false,
                   vector<TextDirective> *layout=nullptr) {
    bool ruby = false;
    auto directive=[&](u8 tag,u32 value=0) {
        if (layout)
            layout->push_back({u32(line.size()),TextDirective::Kind(tag),value});
    };
    while (p < end) {
        u8 c = *p++;
        if (c == 0xff)
            return p == end && !line.empty();
        if (c >= 0x80) {
            if (p == end || c >= 0x92)
                return false;
            if (!ruby || rich) {
                line += char(c);
                line += char(*p);
            }
            ++p;
        } else if (c <= 2) {
            if (!ruby)
                line += char(c);
        } else if (c >= 9 && c <= 11) {
            if (rich)
                line += char(c);
            ruby = c == 10;
        } else if (c == 12 || c == 17 || c == 18 || c == 19) {
            if (end - p < 2)
                return false;
            directive(c,(u32(p[0])<<8)|p[1]);
            p += 2;
        } else if (c==8 || c==15) {
            directive(c);
        } else if (c == 4 || c == 21) {
            if (rich && c == 4 && end - p >= 3 && *p >= 128 && *p < 160) {
                line += char(4);
                line += char(*p & 31);
            }
            // Color and inline-expression controls include a priority byte.
            while (p < end && *p) {
                u8 token = *p++;
                int extra = token < 0xa0 ? 1 : token < 0xc0 ? 2 : token < 0xe0 ? 3 : 5;
                if (end - p < extra)
                    return false;
                p += extra;
            }
            if (p == end)
                return false;
            ++p;
        } else if (c != 3)
            return false;
    }
    return false;
}

inline bool compile(const Sc3 &s, Chapter &part) {
    u32 count = (s.heap - s.strings) / 4;
    if (count > 8192 || !s.label(part.start))
        return false;
    for (u32 i = 0; i < count; ++i) {
        auto ptr = &s.bytes[s.strings + i * 4];
        u32 from = le(ptr), to = i + 1 == count ? u32(s.bytes.size()) : le(ptr + 4);
        vector<TextDirective> layout;
        if (from < s.heap || to <= from || to > s.bytes.size() || to - from > 1024 ||
            !glyphs(s.bytes.data() + from, s.bytes.data() + to, part.lines.emplace_back(), true,&layout))
            return false;
        if (!layout.empty()) part.typography.emplace(i,std::move(layout));
    }

    // Label zero sets up a stand-alone chapter. A continuation may
    // use this fallback, but an explicit clear in the caller wins.
    auto &cues = part.cues;
    u32 start = s.label(part.start);
    for (u32 i = s.code; i < start; ++i) {
        u32 p = i + 5, bg;
        if (s.at(i, "\x10\1\x81\0\0") && s.number(p, bg) && bg < 32768) {
            cues.push_back({Op::EntryBackground, 1, bg});
            break;
        }
    }
    // Only compile cues we can identify. Do not interpret the label tables,
    // the return-address table, or the string heap as VM instructions.
    vector<u32> addresses(cues.size(), s.code);
    set<u32> joins;
    map<u32,u32> windows;
    set<u32> labels;
    for (u32 off = 12; off < s.code; off += 4)
        labels.insert(le(&s.bytes[off]));
    u32 line = 0, param = UINT32_MAX, thread = UINT32_MAX, timer = UINT32_MAX, retry = 0;
    u32 frames = UINT32_MAX, moveTicks=0, group=0;
    bool lens = false, bright = false;
    for (u32 i = start; i < s.strings;) {
        u32 p = i + 2, a, b;
        if (cues.size() >= 32768)
            return false;
        auto before = cues.size();
        if (s.at(i, "\1\x0b\1\x0c")) {
            p = i + 4;
            if (!s.message(p, line, a))
                return false;
            cues.push_back({Op::Say, line++, a});
        } else if (s.at(i, "\x01\x11\x05\x80\0\0\x01\x11\x03")) {
            // Wait for the message window to close before changing
            // the stage. The normal line break alone leaves it open.
            cues.push_back({Op::CloseWindow,0});
            p=i+9;
        } else if (s.at(i, "\xfe\x28\x0a\xc0\x9d\x1a\x14\x20\0\0") &&
                   s.at(i+10,"\0\x0a\x01\x28\x1e\xc0\x9d\x1a\x28\x0c\x15\x28\x32\xc0\x9e\x1a") &&
                   s.at(i+47,"\0\x15\x03\x85\0\0\x80\0\0") &&
                   s.number(p=i+62,a) && a && a<=120 && s.at(p,"\0\x07")) {
            // The script increments Work[6813] while fewer than twelve
            // rows fit, waiting 20 or 30 ticks between successive rows.
            cues.push_back({Op::Handset,6813,a});
            p+=4;
        } else if (s.at(i, "\0\x33") && s.number(p,a) && s.number(p,b) &&
                   b==0 && a>1 && a<=1800) {
            cues.push_back({Op::Wait,a});
        } else if (s.at(i, "\x01\x09\0")) {
            p = i + 5; // page number
        } else if (s.at(i, "\0\x0d") && s.strings - i >= 9 && s.bytes[i + 2] >= 0x80 &&
                   s.bytes[i + 2] <= 0x8f && s.at(i + 3, "\0\0")) {
            // Skip the complete far call, including its return-address index.
            // A label such as 0x21 in MACROSYS2 is not a BGMplay instruction.
            // MACROSYS uses groups of six fade variants for each actor mask.
            u32 macro = le16(&s.bytes[i + 5]);
            constexpr u32 masks[] = {1, 2, 4, 8, 3, 5, 9, 6, 10, 12, 7, 11, 13, 14, 15};
            if (s.bytes[i+2]==0x86 && macro==1142) {
                group=0;
                cues.push_back({Op::BeginGroup,0});
            } else if (s.bytes[i+2]==0x86 && macro==1144) {
                cues.push_back({Op::EndGroup,group,frames});
                frames=UINT32_MAX;
            } else if (s.bytes[i + 2] == 0x86 &&
                ((macro >= 495 && macro <= 510) || (macro >= 517 && macro <= 532) || macro == 420 ||
                 macro == 425 || macro == 431 || macro == 436 || macro == 441)) {
                // MACROSYS fades a single background slot, or swaps the
                // staging plane into the foreground on completion.
                cues.push_back({Op::Transition, macro, frames});
                // 6836 identifies the desktop article. The Lab website
                // (slot 1) covers the newly populated browser until 526.
                if (macro==526 && thread>=1023 && thread<=1026)
                    cues.push_back({Op::BoardFade,145,frames});
                frames = UINT32_MAX;
            } else if (s.bytes[i + 2] == 0x86 &&
                       (macro == 116 || (macro >= 127 && macro <= 134))) {
                cues.push_back({Op::VisualMacro, macro, param});
            } else if (s.bytes[i + 2] == 0x86 &&
                       ((macro >= 6 && macro < 14) || macro == 29 ||
                        (macro >= 63 && macro <= 70) || (macro >= 95 && macro <= 98) ||
                        (macro >= 147 && macro <= 236) ||
                        macro==373 || macro==374 || macro==800 ||
                        (macro >= 658 && macro <= 796) || (macro >= 804 && macro <= 816) ||
                        (macro >= 846 && macro <= 887))) {
                cues.push_back({Op::VisualMacro, macro, frames});
                if (macro >= 159 && macro <= 236)
                    frames = UINT32_MAX;
            } else if (s.bytes[i+2]==0x86 && macro==935 && param>0 && param<=1800)
                cues.push_back({Op::Wait,param,1});
            else if (s.bytes[i + 2] == 0x87 && (macro == 141 || macro == 145)) {
                if (macro==145) thread=param;
                cues.push_back({Op::BoardFade,macro,frames});
                frames=UINT32_MAX;
            }
            else if (s.bytes[i + 2] == 0x87 && macro == 149 && thread >= 1023 && thread <= 1026)
                cues.push_back({Op::Forum, thread - 1000, thread});
            else if (s.bytes[i + 2] == 0x87 && macro == 154 && thread < 27)
                cues.push_back({Op::Forum, thread});
            else if (s.bytes[i + 2] == 0x87 && macro == 377 && param < 37)
                cues.push_back({Op::Movie, param});
            else if (s.bytes[i + 2] == 0x87 && macro == 365)
                cues.push_back({Op::Movie, 36});
            else if (s.bytes[i + 2] == 0x87 &&
                     (macro == 9 || (macro >= 12 && macro <= 18) || macro==30 || macro==31 || macro==33 || macro==34 ||
                      macro==392 || macro==403 || macro == 51 ||
                      (macro >= 55 && macro <= 59) || macro == 61 || macro == 62 || macro == 63 || macro == 65 || macro == 66 || macro == 75 || macro == 87 || macro == 109 || macro == 110 || macro == 117 || macro == 212 || macro == 213 ||
                      macro == 121 || macro == 123 || macro == 124 || macro == 125 || macro == 127 || macro == 129 || macro == 130 ||
                      macro == 132 || macro == 140 || macro == 210 ||
                      (macro >= 241 && macro <= 286) || (macro >= 303 && macro <= 323) ||
                      (macro >= 351 && macro <= 364) || (macro >= 405 && macro <= 411)))
                cues.push_back({Op::Macro, macro});
            else if (s.bytes[i + 2] == 0x86 && macro >= 248 && macro <= 337) {
                u32 ticks=(macro-248)%6==2 ? 0 : frames==UINT32_MAX ? 16 : frames;
                cues.push_back({Op::HideActors, masks[(macro - 248) / 6],ticks});
                frames=UINT32_MAX;
            }
            p = i + 9;
        } else if (s.at(i, "\1\x22") && i + 4 < s.strings && s.bytes[i + 3] <= 2 &&
                   s.bytes[i + 2] && s.bytes[i + 2] <= 25 && s.number(p += 2, a) &&
                   s.number(p, b) && a < 37 && b <= 1) {
            cues.push_back({Op::Movie, a, s.bytes[i + 2]});
        } else if (s.at(i, "\1\x24") && s.number(p, a) && a < 37 &&
                   (s.at(p, "\1\x26\5") || s.at(p, "\1\x26\x0d")) && s.at(p + 4, "\x80\0\0")) {
            // Alternate video path uses Prepare followed by Play. This is
            // the same composited effect as the immediate Play instruction.
            cues.push_back({Op::MovieLayer, a});
            p += 7;
        } else if (s.at(i, "\1\x23") && i + 2 < s.strings && s.bytes[i + 2] <= 3) {
            cues.push_back({Op::MovieLayer, UINT32_MAX});
            ++p;
        } else if (s.at(i, "\x10\x29") && s.number(p, a) && a && a <= 109) {
            cues.push_back({Op::Illustration, a});
        } else if (s.at(i, "\x10\x27\0") && s.number(++p, a) && a < 224) {
            cues.push_back({Op::Tip, a});
        } else if (s.at(i, "\x10\x37") && i + 4 < s.strings && s.bytes[i + 2] < 4 &&
                   s.bytes[i + 3] <= 4 && s.number(p += 2, a) && a < 999) {
            u32 type = s.bytes[i + 2], flag = s.bytes[i + 3];
            if (type < 2)
                cues.push_back({Op::MailFlag, a, flag + 8 * type});
            else if (p + 2 <= s.strings) {
                u32 dest = s.label(le16(&s.bytes[p]));
                p += 2;
                if (dest > p) {
                    cues.push_back({Op::MailTest, dest, a * 16 + flag + 8 * (type - 2)});
                    if (s.at(dest - 4, "\0\7"))
                        joins.insert(dest - 4);
                }
            }
        } else if ((s.at(i,"\x10\x37\x0f") || s.at(i,"\x10\x37\x10")) &&
                   s.number(++p,a) && a<13) {
            cues.push_back({Op::Address,a,u32(s.bytes[i+2]==15)});
        } else if (s.at(i, "\x10\x37\x13")) {
            cues.push_back({Op::Expire, 0});
            ++p;
        } else if (s.at(i, "\x10\x37\x14") || s.at(i, "\x10\x37\x15")) {
            ++p;
            u32 contacts = 0;
            for (int k = 0; k < 4; ++k) {
                if (!s.number(p, a) || a > 255)
                    return false;
                contacts |= a << (k * 8);
            }
            cues.push_back({Op::Dial, contacts, s.bytes[i + 2]});
        } else if (s.at(i, "\0\x08\x28\x0a\xc0\xb1\x1a\x14\0") && s.strings - i >= 11) {
            u32 table = s.label(le16(&s.bytes[i + 9]));
            if (table != i + 11 || table + 6 > s.strings)
                return false;
            auto result = [&](int k) { return s.label(le16(&s.bytes[table + k * 2])); };
            if (result(0) != table + 6 || result(2) <= result(0) || result(1) <= result(2))
                return false;
            timer = u32(cues.size());
            retry = s.label(le16(&s.bytes[result(2) - 2]));
            if (!retry || retry >= i)
                return false;
            cues.push_back({Op::Timer, result(1), result(2)});
            p = table + 6;
        } else if (s.at(i, "\0\x0a\x01\x28\x1e\xc0\x97\x1a\x28\x0c\x15\xa0") &&
                   s.at(i+13,"\x15\0") && s.strings-i>=17) {
            // if Work[6807] == id. The first letter chosen determines
            // which of the other messages will be displayed next.
            p=i+17;
            u32 dest=s.label(le16(&s.bytes[i+15]));
            if (dest>p) cues.push_back({Op::MailCase,dest,s.bytes[i+12]});
        } else if (s.at(i,"\xfe\x28\x0a\xa3\xe8\x14\x1d\0") &&
                   s.number(p=i+8,a) && (a==1 || a==2 || a==4)) {
            // Work[1000] |= bit, one bit for each completed read.
            cues.push_back({Op::MailVisit,a});
        } else if (s.at(i,"\0\x0a\x01\x28\x1e\xa3\xe8\x28\x0f\x15\x87\x15\0") &&
                   s.strings-i>=15) {
            p=i+15;
            u32 dest=s.label(le16(&s.bytes[i+13]));
            if (dest>p) cues.push_back({Op::MailVisited,dest,0});
        } else if (s.at(i,"\0\x0a\x01\x28\x32\xa3\xe8\x3c\x08\x2d") &&
                   s.at(i+11,"\x2d\x0c\x15\x80\x15\0") && s.strings-i>=19) {
            // if (Work[1000] & bit) == 0.
            p=i+19;
            u32 dest=s.label(le16(&s.bytes[i+17]));
            if (dest>p) cues.push_back({Op::MailVisited,dest,u32(s.bytes[i+10]&31)});
        } else if (s.at(i, "\0\x1f\x28\x0a\xc0\xa6\x1a\x14\0") ||
                   s.at(i, "\0\x1f\x28\x0a\xc0\x97\x1a\x14\0")) {
            bool mail=s.bytes[i+5]==0x97;
            p = i + 9;
            while (s.at(p, "\0\x20")) {
                p += 2;
                if (!s.number(p, a) || p + 2 > s.strings)
                    return false;
                u32 dest = s.label(le16(&s.bytes[p]));
                p += 2;
                if (dest > p) {
                    cues.push_back({mail?Op::MailCase:Op::ContactCase, dest, a});
                    addresses.push_back(i);
                }
            }
            i = p;
            continue;
        } else if (s.at(i, "\0\x2f\1") && s.number(++p, a) && a < 64) {
            cues.push_back({Op::Award, a});
        } else if (s.at(i, "\x10\1") && s.number(p, a) && s.at(p, "\x28\x0a\xc0") &&
                   s.at(p + 5, "\x14\0")) {
            b = le16(&s.bytes[p + 3]);
            if (b >= 4507 && b < 4820 && (b - 4507) % 40 == 0)
                cues.push_back({Op::CopyBackground, a, (b - 4507) / 40});
            p += 7;
        } else if ((s.at(i, "\x10\1") || s.at(i, "\x10\2")) && s.number(p = i + 2, a) &&
                   s.number(p, b)) {
            cues.push_back({s.bytes[i + 1] == 1 ? Op::Background : Op::Swap, a, b});
            if (s.bytes[i + 1] == 1 && b == 340)
                lens = true;
        } else if (s.at(i, "\x10\5\0") && s.number(++p, a) && s.number(p, b)) {
            cues.push_back({Op::LoadActor, a, b});
        } else if (s.at(i,"\x01\x05\x06") && moveTicks &&
                   s.number(p=i+3,a) && (a==4550 || a==12) &&
                   s.number(p,b) && b && b<=256 &&
                   s.at(p,"\x28\x0a\x81\x14\0\x28\x0a\x82\x14\0") &&
                   (a==4550 || s.at(p+10,"\xfe\x28\x0a\xc0\xc6\x11\x14\x14\0"))) {
            // Work[4550] moves the edge of a masked black plane while
            // Work[4411] dims the scene. On exit the same easing writes
            // to temporary Work[12], subtracted from both amounts.
            cues.push_back({Op::FocusRamp,moveTicks,b|(a==12?65536u:0u)});
            p+=10;
        } else if (s.strings-i>=3 && s.at(i,"\x01\x05") && (s.bytes[i+2]==5 || s.bytes[i+2]==6) &&
                   moveTicks && s.number(p=i+3,a) && a>=2400 && a<2580) {
            // Interpolation is written into a temporary Work row. The
            // compiler commits the exact destination immediately after
            // the loop, so only the start and the easing mode are needed.
            u32 first=p;
            u32 n=p<s.strings && s.bytes[p]>=0x80 ?
                (s.bytes[p]<0xa0?1:s.bytes[p]<0xc0?2:s.bytes[p]<0xe0?3:5) : 0;
            if (n && s.at(first+n,"\x1b\x04\x1b\x28\x1e\xc0") &&
                s.at(first+n+8,"\x28\0\x28\x0a\x81\x14\0\x28\x0a\x82\x14\0")) {
                u32 src=le16(&s.bytes[first+n+6]);
                u32 expected=(a<2500?4500:5100)+(a%100)/10*40+a%10;
                if (src==expected)
                    cues.push_back({Op::Move,a,moveTicks|(s.bytes[i+2]==6?65536u:0u)});
                p=first+n+20;
            }
        } else if (s.at(i,"\xfe\x28\x0a\xa0\x33\x14\x14\0") && s.number(p+=6,a)) {
            group=a;
        } else if (s.at(i, "\xfe\x28\x0a\xa3\xfe\x14\x14\0") && s.number(p += 6, a)) {
            frames = a;
        } else if (s.at(i, "\xfe\x28\x0a\x81\x14\x14\0") && s.number(p += 5, a)) {
            param = a;
        } else if (lens && bright && s.at(i, "\xfe\x28\x0a\x82\x14\x14\0") &&
                   s.number(p += 5, a) && a > 0 && a <= 512) {
            // IBG001 and the white mask share an SC3 loop counter. This
            // also occurs when the story returns to the station.
            cues.push_back({Op::LensFade, a, 340});
            lens = bright = false;
        } else if (s.at(i,"\xfe\x28\x0a\x82\x14\x14\0") && s.number(p+=5,a)) {
            moveTicks = a<=600 ? a : 0;
        } else if (s.at(i, "\xfe\x28\x0a\xa5\x8e\x14\x14\0\x28\x1e\xc0\xa1\x1a\x28\x03\x1b\x81\x1b\0")) {
            // Work[1422] = Work[6817] + 1. Some conversations advance
            // through a multi-part draft one field at a time.
            cues.push_back({Op::MailWork, 1422, UINT32_MAX});
            p = i+19;
        } else if (s.at(i, "\xfe\x28\x0a\xa5") && s.at(i + 5, "\x14\x14\0") &&
                   s.number(p += 6, b)) {
            a = s.bytes[i + 4] + 1280;
            if (a == 1430 && b >= 728 && b <= 926)
                cues.push_back({Op::Date, b});
            if (a >= 1420 && a <= 1423)
                cues.push_back({Op::MailWork, a, b});
        } else if (s.at(i, "\xfe\x28\x0a\xc0") && s.at(i + 6, "\x14\x14\0")) {
            p = i + 9;
            a = le16(&s.bytes[i + 4]);
            // Work[6303] can copy the current priority of a character
            // plane. This selects the depth boundary, not a sprite ID.
            if (a==6303 && s.at(p,"\x28\x0a\xc0") && s.at(p+5,"\x14\0")) {
                u32 ref=le16(&s.bytes[p+3]);
                if (ref>=5110 && ref<=5230 && (ref-5110)%40==0) {
                    cues.push_back({Op::FocusActor,(ref-5110)/40});
                    addresses.push_back(i);
                    i=p+7;
                    continue;
                }
            }
            if (!s.number(p, b)) {
                ++i;
                continue;
            }
            // Work positions use signed 5- and 13-bit literals. The
            // length matters: 9B = -5, A0 1B = +27. Keep ids, bit masks
            // and the unrelated 0xffff sentinel unsigned.
            if ((a>=4500 && a<4820 && (a-4500)%40<=3) ||
                (a>=5100 && a<5420 && (a-5100)%40<=1)) {
                if (p==i+12 && b>=16) b-=32;
                if (p==i+13 && b>=4096) b-=8192;
            }
            if (a == 4410)
                bright = b == 0xffffff;
            if (a >= 5100 && a < 5420)
                cues.push_back({Op::ActorField, a - 5100, b});
            if (a >= 4500 && a < 4820 && (a - 4500) % 40 <= 18)
                cues.push_back({Op::Camera, a - 4500, b});
            if (a >= 4400 && a <= 4422 && a % 10 <= 2)
                cues.push_back({Op::ColorField, a - 4400, b});
            if (a==6302 || a==6303)
                cues.push_back({Op::Defocus,a,b});
            if (((a == 6802 || a == 6842 || a==6812 || a==6815 || a==6821 || a==6803) && b < 256) || (a==6851 && b<=256) ||
                (a==6856 && b<=4))
                cues.push_back({Op::Handset, a, b});
            if (a == 6817 || a == 6807 || (a==6813 && !b))
                cues.push_back({Op::MailWork, a, b});
            if (a == 6836)
                thread = b;
        } else if ((s.at(i, "\0\x12") || s.at(i, "\0\x13")) && s.number(p, a)) {
            if (a >= 2400 && a < 2414)
                cues.push_back({Op::Visibility, a - 2400, u32(s.bytes[i + 1] == 0x12)});
            if (a == 2600 || a == 2612 || a == 2616)
                cues.push_back({Op::Handset, a, u32(s.bytes[i + 1] == 0x12)});
        } else if (s.at(i, "\0\x21") && s.strings - i > 3 && s.bytes[i + 2] <= 1 &&
                   s.number(++p, a)) {
            cues.push_back({Op::Music, a});
        } else if (s.at(i, "\0\x22\0")) {
            cues.push_back({Op::Music, UINT32_MAX});
            p = i + 3;
        } else if (s.at(i, "\0\x23") && s.strings - i > 4 && s.bytes[i + 2] <= 3 &&
                   !s.bytes[i + 3] && s.number(p += 2, a) && s.number(p, b)) {
            cues.push_back({Op::Effect, a, u32(s.bytes[i + 2]) + (b == 1 ? 4u : 0u)});
        } else if (s.at(i, "\0\x24") && i + 2 < s.strings && s.bytes[i + 2] <= 3) {
            cues.push_back({Op::StopEffect, s.bytes[i + 2]});
            p = i + 3;
        } else if (s.at(i, "\0\x10\1\xaa") && s.strings - i >= 9 && s.at(i + 5, "\0\0")) {
            u32 flag = s.bytes[i + 4];
            u32 dest = s.label(le16(&s.bytes[i + 7]));
            p = i + 9;
            if ((flag == 46 || flag == 47 || flag == 54 || flag == 55) && dest > p) {
                auto [request,first]=windows.try_emplace(dest,u32(cues.size()));
                if (first) {
                    cues.push_back({Op::Phone, dest, flag});
                    if (s.at(dest - 4, "\0\7")) {
                        joins.insert(dest - 4);
                        u32 loop=s.label(le16(&s.bytes[dest-2]));
                        if (flag>=54 && loop && loop<dest)
                            part.phoneRetry[request->second]=loop;
                    }
                }
                if (line)
                    part.phoneTests[line-1].push_back(request->second);
            }
        } else if (s.at(i, "\0\7") && s.strings - i >= 4) {
            p = i + 4;
            u32 dest = s.label(le16(&s.bytes[i + 2]));
            if (retry && dest == retry && timer < cues.size() &&
                (p == cues[timer].a || p == cues[timer].b))
                cues.push_back({Op::Retry, timer});
            else if ((joins.contains(i) || labels.contains(p)) && dest > p)
                cues.push_back({Op::Jump, dest});
            else if (dest && dest<i && s.at(dest,"\xfe\x28\x0a\xa3\xe8\x14\x1d\0")) {
                // Only allow a return to an unvisited bit, never a
                // general backwards jump in the dialogue interpreter.
                u32 at=dest+8;
                if (s.number(at,a) && (a==1 || a==2 || a==4))
                    cues.push_back({Op::MailRepeat,dest,a});
            }
        } else if (part.alternate && s.at(i, "\xfe\x28\x0a\xa3\xff\x14\x14\0")) {
            p = i + 8;
            if (!s.number(p, a)) {
                ++i;
                continue;
            }
            if (a == part.next || a == part.alternate)
                cues.push_back({Op::Route, a});
        } else {
            ++i;
            continue;
        }
        if (cues.size() != before)
            addresses.push_back(i);
        i = p;
    }
    if (line != count)
        return false;
    for (auto &[key,address]:part.phoneRetry)
        address=u32(lower_bound(addresses.begin(),addresses.end(),address)-addresses.begin());
    for (size_t i = cues.size(); i-- > 0;) {
        auto &cue = cues[i];
        if (cue.op == Op::Timer) {
            cue.a = u32(lower_bound(addresses.begin(), addresses.end(), cue.a) - addresses.begin());
            cue.b = u32(lower_bound(addresses.begin(), addresses.end(), cue.b) - addresses.begin());
            if (cue.b <= i || cue.a <= cue.b || cue.a >= cues.size())
                return false;
            continue;
        }
        if (cue.op==Op::MailRepeat) {
            cue.a=u32(lower_bound(addresses.begin(),addresses.end(),cue.a)-addresses.begin());
            if (cue.a>=i || cues[cue.a].op!=Op::MailVisit || cues[cue.a].a!=cue.b) return false;
            continue;
        }
        if (cue.op != Op::Phone && cue.op != Op::Jump && cue.op != Op::MailTest &&
            cue.op != Op::MailCase && cue.op != Op::MailVisited && cue.op != Op::ContactCase)
            continue;
        cue.a = u32(lower_bound(addresses.begin(), addresses.end(), cue.a) - addresses.begin());
        if (cue.a <= i)
            return false;
    }
    return true;
}
} // namespace ocha::mages
