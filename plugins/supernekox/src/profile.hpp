#pragma once
#include "snx.hpp"
#include <charconv>

namespace supernekox {
// INI reads operate on files indexed next to START_UP.SNX. Each player
// keeps a private copy of its writes, so branch validation and bookmark
// replay never modify another instance or the installation.
struct Profile {
    using Name = pair<string, string>;
    map<string, map<Name,string>> files;
    string current;
    size_t used = 0;
    static string_view trim(string_view s) {
        auto first = s.find_first_not_of(" \t\r\n");
        if (first == string_view::npos) return {};
        return s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
    }
    static bool field(string_view value) {
        return !value.empty() && value.size() <= 256 &&
            value.find_first_of("\r\n=[]") == string_view::npos;
    }
    bool set(const string &section,const string &key,string value) {
        if (current.empty() || !field(section) || !field(key) || value.size()>8192 ||
            value.find_first_of("\r\n")!=string::npos) return false;
        auto &values=files.at(current);
        Name ref{lower(section),lower(key)};
        auto it=values.find(ref);
        size_t prior = it==values.end()?0:it->second.size();
        size_t growth=it==values.end()?section.size()+key.size():0;
        if (used-prior+growth+value.size() > 512*1024 ||
            (it==values.end() && values.size()>=4096)) return false;
        used = used-prior + growth + value.size();
        values.insert_or_assign(std::move(ref),std::move(value));
        return true;
    }
    bool get(const string &section,const string &key,string &out) const {
        if (current.empty() || !field(section) || !field(key)) return false;
        auto &data=files.at(current);
        auto i=data.find({lower(section),lower(key)});
        out=i==data.end()?string{}:i->second;
        return true;
    }
    bool open(const Program &program,string name) {
        name=lower(std::move(name));
        if (name.size()<=4 || name.size()>240 || !name.ends_with(".ini") ||
            name.find_first_of("/\\:")!=string::npos || name.front()=='.') return false;
        if (files.size()>=16 && !files.contains(name)) return false;
        current=name;
        if (!files.try_emplace(current).second) return true;
        auto file=program.files.find(current);
        if (file==program.files.end()) return true;
        if (file->second.size > 256*1024) return false;
        auto bytes=file->second.read(256*1024);
        if (bytes.size()!=file->second.size) return false;
        string section;
        string_view data(reinterpret_cast<const char *>(bytes.data()),bytes.size());
        while (!data.empty()) {
            auto end=data.find('\n');
            auto raw=trim(data.substr(0,end));
            data.remove_prefix(end==string_view::npos?data.size():end+1);
            if (raw.empty() || raw[0]==';' || raw[0]=='#') continue;
            string line;
            if (!decodeString(raw,line)) return false;
            if (line.front()=='[' && line.back()==']') {
                section=trim(string_view(line).substr(1,line.size()-2));
                if (!field(section)) return false;
            } else {
                auto eq=line.find('=');
                if (eq==string::npos || section.empty()) return false;
                auto key=trim(string_view(line).substr(0,eq));
                auto value=trim(string_view(line).substr(eq+1));
                if (value.size()>=2 && (value.front()=='"' || value.front()=='\'') &&
                    value.back()==value.front()) value=value.substr(1,value.size()-2);
                if (!set(section,string(key),string(value))) return false;
            }
        }
        return true;
    }
    static bool number(string_view text,int &value) {
        text=trim(text);
        if (text.starts_with('+')) text.remove_prefix(1);
        value=0;
        if (text.empty()) return true;
        auto [end,ec]=from_chars(text.data(),text.data()+text.size(),value);
        return ec!=errc::result_out_of_range;
    }
    // Lengths in SNX are measured in the source code page. A half-width
    // katakana, just like an ASCII character, occupies one source byte.
    // String offsets in SNX refer to bytes. The program tests lead bytes
    // directly after writing a string to a memory slot.
    static bool encode(string_view text,Bytes &bytes) {
        static const auto codes=[](){
            static constexpr uint16_t cp[]={
#include "cp932.inc"
            };
            array<uint16_t,65536> r{};
            for(size_t i=0;i<size(cp);i++) {
                unsigned c=cp[i],row=unsigned(i/189);
                if(c==0xfffd || !c || r[c])continue;
                r[c]=uint16_t(((row<31?row+0x81:row-31+0xe0)<<8)|(64+i%189));
            }
            return r;
        }();
        for(size_t i=0;i<text.size();) {
            unsigned c=u8(text[i++]);
            if(c<128){bytes.push_back(u8(c));continue;}
            if(c<0xc2 || c>=0xf0)return false;
            int n=c>=0xe0?2:1;
            c&=n==2?15:31;
            while(n--){
                if(i==text.size() || (u8(text[i])&0xc0)!=0x80)return false;
                c=(c<<6)|(u8(text[i++])&63);
            }
            if(c>=0xff61 && c<=0xff9f)bytes.push_back(u8(c-0xff61+0xa1));
            else {
                auto v=codes[c];
                if(!v)return false;
                bytes.push_back(u8(v>>8));bytes.push_back(u8(v));
            }
        }
        return true;
    }
    static bool slice(string_view text,int start,int count,string &result) {
        if(start<0 || count<0 || start>8192 || count>65535)return false;
        if(!count){result.clear();return true;}
        int pos=0;
        size_t begin=start?string_view::npos:0;
        for(size_t at=0;at<text.size();) {
            size_t next=at+1;
            while(next<text.size() && (u8(text[next])&0xc0)==0x80)++next;
            pos+=length(text.substr(at,next-at));
            if(pos==start)begin=next;
            if(pos>=start+count) {
                if(begin==string_view::npos)return false;
                // A byte prefix can end midway through a double-byte
                // character, e.g. when checking for a two-byte control tag.
                result=text.substr(begin,(pos==start+count?next:at)-begin);
                return true;
            }
            at=next;
        }
        if(begin==string_view::npos)return false;
        result=text.substr(begin);
        return true;
    }
    static int length(string_view text) {
        int count=0;
        for (size_t i=0;i<text.size();++i) {
            auto c=u8(text[i]);
            if ((c&0xc0)==0x80) continue;
            bool kana=c==0xef && i+2<text.size() &&
                ((u8(text[i+1])==0xbd && u8(text[i+2])>=0xa1) ||
                 (u8(text[i+1])==0xbe && u8(text[i+2])<=0x9f));
            count+=c<128 || kana ? 1:2;
        }
        return count;
    }
};
} // namespace supernekox
