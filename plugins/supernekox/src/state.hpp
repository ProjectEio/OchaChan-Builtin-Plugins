#pragma once
#include "profile.hpp"
#include "buffers.hpp"

namespace supernekox {
struct Frame {
    const Module *module = nullptr;
    size_t pc = 0;
    array<int, 32> params{};
    map<int, int> locals;
    vector<size_t> returns;
    map<size_t,array<int,32>> parameterStack;
    explicit Frame(const Module &m) : module(&m), pc(m.first) {}
};

struct State {
    map<int,int> bits,integers,flags,global;
    Buffers buffers;
    SlotBank saves;
    map<int, string> strings;
    map<int, Program::Key> bindings;
    array<string,8> paths;
    bool setPath(int slot,string path) {
        if (u32(slot)>=paths.size() || path.size()>512) return false;
        replace(path.begin(),path.end(),'\\','/');
        if (!path.empty() && path.back()=='/') path.pop_back();
        if (!path.empty() && !ocha_valid_path(path.c_str())) return false;
        paths[slot]=path.empty()?string{}:lower(std::move(path))+"/";
        return true;
    }
    // SNX numbers individual GPC members starting at one. Row positions in
    // a bound table start at zero. The directory is an explicit operand.
    bool resource(const string &name,int member,int slot,Program::Key &key) const {
        if (member<1 || slot < -1 || slot>=int(paths.size()) ||
            !ocha_valid_path(name.c_str()) || name.find_first_of("/\\:")!=string::npos ||
            !lower(name).ends_with(".gpc")) return false;
        key={(slot<0?string{}:paths[slot])+lower(name),member-1};
        return true;
    }
    u32 random=1;
    map<int, u32> palette;
    vector<Frame> frames;
    size_t storage = 0;

    bool putString(int id, string value) {
        if (id < 0 || id >= 65536 || value.size() > 8192 || storage + value.size() > (512u << 10))
            return false;
        auto &dst = strings[id];
        storage = storage - dst.size() + value.size();
        dst = std::move(value);
        return true;
    }

    // SNX postfix expressions carry a reference until an arithmetic operator
    // turns it into a value. A write is legal only in a statement expression.
    bool expr(Cursor &in, int &result, bool statement = false) {
        struct Cell {
            int value;
            int *ref = nullptr;
            Buffers::Address memory{};
            bool store(Buffers &buffers,int v) {
                if(ref) *ref=v;
                else if(memory.slot<0 || !buffers.write(memory,v)) return false;
                value=v;
                return true;
            }
        };
        array<Cell, 64> stack;
        size_t size = 0;
        bool assigned = false;
        for (unsigned steps = 0; steps < 512 && in.valid; ++steps) {
            auto code = in.byte();
            if (code == 0x7f) {
                if (size != 1 || assigned != statement || !in.valid)
                    return false;
                result = stack[0].value;
                return true;
            }
            if (assigned)
                return false;
            if (code == 0 || code == 2 || code == 3) {
                if (size == stack.size())
                    return false;
                u32 v = code == 0 ? in.byte() : in.word();
                if (code == 3)
                    v |= in.word() << 16;
                stack[size++] = {int32_t(v)};
                continue;
            }
            if (!size)
                return false;
            if (code>=0x14 && code<=0x19) {
                auto &cell=stack[size-1];
                int index=cell.value;
                cell={};
                if(!buffers.read(int(code)-15,index,cell.value,cell.memory)) return false;
                continue;
            }
            if (code == 0x10 || code == 0x11 || code == 0x12 || code == 0x13 || code == 0x1a || code == 0x1b) {
                int id = stack[size - 1].value;
                if (id < 0 || id > 65535)
                    return false;
                auto &frame = frames.back();
                int *ref = nullptr;
                if (code == 0x1a) {
                    if (size_t(id) >= frame.params.size())
                        return false;
                    ref = &frame.params[id];
                } else {
                    auto &data = code == 0x10 ? bits : code == 0x11 ? integers :
                                 code == 0x12 ? flags : code == 0x13 ? global : frame.locals;
                    if (data.size() >= 8192 && !data.contains(id))
                        return false;
                    ref = &data[id];
                }
                stack[size - 1] = {*ref, ref};
                continue;
            }
            if (code==0x32) {
                auto bound=stack[size-1].value;
                if (bound<=0) return false;
                random=random*214013u+2531011u;
                stack[size-1]={int(((random>>16)&32767u)%u32(bound))};
                continue;
            }
            if (code==0x31) {
                stack[size-1]={int(!stack[size-1].value)};
                continue;
            }
            if (code == 0x30) {
                if (stack[size - 1].value == INT32_MIN)
                    return false;
                stack[size - 1] = {-stack[size - 1].value};
                continue;
            }
            if (code == 0x40 || code == 0x41) {
                auto &cell = stack[size - 1];
                int delta = code == 0x40 ? 1 : -1;
                if (!statement ||
                    (delta > 0 ? cell.value == INT32_MAX : cell.value == INT32_MIN))
                    return false;
                if(!cell.store(buffers,cell.value+delta)) return false;
                assigned = true;
                continue;
            }
            if (size < 2)
                return false;
            int64_t b = stack[--size].value, a = stack[size - 1].value, v = 0;
            switch (code) {
            case 0x50:
                v = a * b;
                break;
            case 0x51:
                if (!b)
                    return false;
                v = a / b;
                break;
            case 0x52:
                if (!b)
                    return false;
                v = a % b;
                break;
            case 0x53:
                v = a + b;
                break;
            case 0x54:
                v = a - b;
                break;
            case 0x55:
                v = a > b;
                break;
            case 0x56:
                v = a < b;
                break;
            case 0x57:
                v = a >= b;
                break;
            case 0x58:
                v = a <= b;
                break;
            case 0x59:
                v = a == b;
                break;
            case 0x5a:
                v = a != b;
                break;
            case 0x5b:
                v = a & b;
                break;
            case 0x5c:
                v = a | b;
                break;
            case 0x5d:
                v=a^b;
                break;
            case 0x5e:
                v = a && b;
                break;
            case 0x5f:
                v = a || b;
                break;
            case 0x70:
            case 0x71:
            case 0x72:
            case 0x73:
            case 0x74:
            case 0x75:
            case 0x76:
            case 0x77:
            case 0x78:
                if (!statement || ((code==0x74 || code==0x75) && !b)) return false;
                v = code==0x70 ? b : code==0x71 ? a+b : code==0x72 ? a-b :
                    code==0x73 ? a*b : code==0x74 ? a/b : code==0x75 ? a%b :
                    code==0x76 ? (a&b) : code==0x77 ? (a|b) : (a^b);
                if(v<INT32_MIN || v>INT32_MAX || !stack[size-1].store(buffers,int(v))) return false;
                assigned = true;
                break;
            default:
                return false;
            }
            if (v < INT32_MIN || v > INT32_MAX)
                return false;
            stack[size - 1] = {int(v)};
        }
        return false;
    }
    static bool decimal(string_view text, int &id) {
        if (text.empty() || text.size() > 5)
            return false;
        id = 0;
        for (char c : text) {
            if (c < '0' || c > '9')
                return false;
            id = id * 10 + c - '0';
        }
        return id < 65536;
    }
    bool literal(Cursor &in, string &out) {
        unsigned id = in.word();
        if (!in.valid)
            return false;
        if (id == 0xffff) {
            int key;
            if (!expr(in, key) || !strings.contains(key))
                return false;
            out = strings.at(key);
        } else {
            auto it = in.module.strings.find(id);
            if (it == in.module.strings.end())
                return false;
            out = it->second;
        }
        return true;
    }
    // Expand only the two typed SNX substitutions. Formatting
    // never passes a script-supplied format to the C variadic printf family.
    bool format(string_view s, string &out, bool display, int depth = 0) const {
        if (depth > 6)
            return false;
        string encoded;
        while (!s.empty()) {
            if(!encoded.empty() && !s.starts_with("@%"))return false;
            if (out.size() >= 8192)
                return false;
            if (s.front() != '@') {
                out.push_back(s.front());
                s.remove_prefix(1);
                continue;
            }
            s.remove_prefix(1);
            if (s.empty())
                return false;
            if (s.front() != '%' && s.front()!='#') {
                if (!display) {
                    out += '@';
                    if(s[0]!='@')out += s[0];
                    s.remove_prefix(1);
                    continue;
                }
                if (s.starts_with('n')) {
                    if (!out.empty())
                        out += '\n';
                    s.remove_prefix(1);
                } else if(s.size()>=2 && (s[0]=='X' || s[0]=='x') && s[1]>='0' && s[1]<='9') {
                    s.remove_prefix(2);
                } else if (s.starts_with("L15"))
                    s.remove_prefix(3);
                else if (s.front() == 'B' || s.front() == 'I') {
                    if (!Typeset::control(s, out))
                        return false;
                } else if (s.front() == '@') {
                    out += '@';
                    s.remove_prefix(1);
                } else
                    return false;
                continue;
            }
            size_t end = s.find('@', 1);
            if (end == string_view::npos || end < 7 || end > 32)
                return false;
            auto token = s.substr(0, end);
            char quote = token[1];
            if (quote != '"' && quote != '`')
                return false;
            auto close = token.find(quote, 2);
            if (close == string_view::npos || close + 3 >= token.size() ||
                (token[close + 1] != ',' && token[close + 1] != ';'))
                return false;
            string_view type = token.substr(2, close - 2);
            int key;
            if (!decimal(token.substr(close + 3), key))
                return false;
            if(!encoded.empty() && (token[close+2]!='b' || type!="%c"))return false;
            if (token[close + 2] == 's' && type.starts_with('%') && type.ends_with('s')) {
                bool left=type.starts_with("%-");
                int pad=0,limit=-1;
                auto fields=type.substr(left?2:1,type.size()-(left?3:2));
                auto dot=fields.find('.');
                auto width=fields.substr(0,dot);
                if(!width.empty() && (!decimal(width,pad) || pad>1024))return false;
                if(dot!=string_view::npos &&
                    (!decimal(fields.substr(dot+1),limit) || limit>8192))return false;
                size_t base=out.size();
                auto it = strings.find(key);
                if (it == strings.end() || !format(it->second, out, display, depth + 1))
                    return false;
                if(limit>=0) {
                    string part;
                    if(!Profile::slice(string_view(out).substr(base),0,limit,part))return false;
                    out.replace(base,out.size()-base,part);
                }
                if(pad) {
                    int n=pad-Profile::length(string_view(out).substr(base));
                    if(n>0)out.insert(left?out.size():base,size_t(n),' ');
                }
            } else if(token[close+2]=='b' && type=="%c") {
                Buffers::Address value;
                int byte;
                if(!buffers.read(6,key,byte,value) || byte<=0 || byte>255)return false;
                encoded+=char(byte);
                if(encoded.size()==2 || byte<128 || (byte>=161 && byte<=223)) {
                    string part;
                    if(!decodeString(encoded,part))return false;
                    out+=part;
                    encoded.clear();
                }
            } else if(token[close + 2]=='q' && type=="%c") {
                auto &q=frames.back().locals;
                auto it=q.find(key);
                if(it==q.end() || it->second<=0 || it->second>255)return false;
                string code=utf8(string(1,char(it->second)));
                if(code=="\xef\xbf\xbd")return false;
                out+=code;
            } else if (token[close + 2] == 'q' &&
                       (type == "%d" || (type.size()==3 && type.front()=='%' &&
                        type[1]>='1' && type[1]<='9' && type.back()=='d') ||
                       (type.size() == 4 && type.starts_with("%0") &&
                                         type[2] >= '1' && type[2] <= '9' && type[3] == 'd'))) {
                auto &q = frames.back().locals;
                auto it = q.find(key);
                string value = to_string(it == q.end() ? 0 : it->second);
                if(type.size()==3 && value.size()<size_t(type[1]-'0'))
                    value.insert(0,size_t(type[1]-'0')-value.size(),' ');
                if (type.size() == 4 && value.size() < size_t(type[2] - '0'))
                    value.insert(value.front() == '-' ? 1 : 0, size_t(type[2] - '0') - value.size(),
                                 '0');
                if(token.front()=='#') {
                    for(char digit:value) {
                        if(digit==' ')out+="\xe3\x80\x80";
                        else {
                            out+="\xef\xbc";
                            out+=char(0x80+(digit-' '));
                        }
                    }
                } else out+=value;
            } else
                return false;
            s.remove_prefix(end + 1);
        }
        return encoded.empty() && out.size() <= 8192;
    }
};
} // namespace supernekox
