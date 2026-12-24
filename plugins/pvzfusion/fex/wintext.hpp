#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace fusion64 {
inline void appendUtf8(std::string &s,unsigned c) {
    if (c<0x80) s.push_back(char(c));
    else if(c<0x800) {
        s.push_back(char(0xc0|(c>>6)));
        s.push_back(char(0x80|(c&63)));
    } else {
        if(c>=0x10000) {
            s.push_back(char(0xf0|(c>>18)));
            s.push_back(char(0x80|((c>>12)&63)));
        } else s.push_back(char(0xe0|(c>>12)));
        s.push_back(char(0x80|((c>>6)&63)));
        s.push_back(char(0x80|(c&63)));
    }
}
inline std::string utf8(std::u16string_view text) {
    std::string s;
    for (size_t i=0;i<text.size();++i) {
        unsigned c=text[i];
        if(c>=0xd800 && c<0xe000) {
            if(c<0xdc00 && i+1<text.size() && (text[i+1]&0xfc00)==0xdc00)
                c=0x10000+((c-0xd800)<<10)+(text[++i]-0xdc00);
            else c=0xfffd;
        }
        appendUtf8(s,c);
    }
    return s;
}
inline std::string narrow(const char16_t *s) {
    return s ? utf8(s) : std::string();
}
inline std::u16string wide(std::string_view text) {
    std::u16string s;
    for(size_t i=0;i<text.size();) {
        unsigned c=uint8_t(text[i++]);
        if(c>=0x80) {
            unsigned n=(c>=0xc2 && c<=0xdf)?1:(c>=0xe0 && c<=0xef)?2:(c>=0xf0 && c<=0xf4)?3:0;
            const unsigned min=n==1?128:n==2?2048:65536;
            c &= 63>>n;
            while(n && i<text.size() && (uint8_t(text[i])&192)==128) {
                c=(c<<6)|(text[i++]&63);
                --n;
            }
            if (n || c<min || c>0x10ffff || (c>=0xd800 && c<0xe000)) c=0xfffd;
        }
        if(c>=65536) {
            c-=65536;
            s.push_back(char16_t(0xd800+(c>>10)));
            c=0xdc00+(c&1023);
        }
        s.push_back(char16_t(c));
    }
    return s;
}
template<class C> inline size_t copyName(C *p, size_t capacity, const std::basic_string<C> &text) {
    if (!p || capacity<=text.size()) return text.size()+1;
    std::memcpy(p,text.c_str(),(text.size()+1)*sizeof(C));
    return text.size();
}
inline std::string lower(std::string s) {
    for (auto &c : s) if(c>='A' && c<='Z') c+=32;
    return s;
}
} // namespace fusion64
