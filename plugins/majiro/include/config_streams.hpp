#pragma once
#include "archive.hpp"

namespace ocha::majiro {

// Configuration files are sequential records of comma-separated fields.
// Both line and field reads use the same cursor. Fields retain UTF-8 byte
// offsets in an immutable copy so a VM snapshot can advance independently.
struct RecordFile {
    struct Field {
        u32 begin, end, lineEnd, next;
    };
    string data;
    vector<Field> fields;
    static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }
    bool parse(string bytes) {
        data = std::move(bytes);
        fields.clear();
        if (data.size() > 1u << 20 || data.find('\0') != string::npos)
            return false;
        u32 size = u32(data.size());
        for (u32 at = 0; at < size;) {
            bool quote = false;
            u32 lo = at;
            while (lo < size && blank(data[lo]))
                ++lo;
            u32 begin = lo, last = u32(fields.size());
            while (lo < size && data[lo] != '\n') {
                if (data[lo] == '"')
                    quote = !quote;
                else if (!quote) {
                    if (data[lo] == '/' && lo + 1 < size && data[lo + 1] == '/')
                        break;
                    if (data[lo] == ',') {
                        fields.push_back({begin, lo, 0, 0});
                        if (fields.size() >= 65536)
                            return false;
                        begin = lo + 1;
                    }
                }
                ++lo;
            }
            if (quote)
                return false;
            u32 end = lo;
            while (end > begin && blank(data[end - 1]))
                --end;
            if (begin < end || fields.size() > last) {
                if (fields.size() >= 65536)
                    return false;
                fields.push_back({begin, end, 0, 0});
                for (; last < fields.size(); ++last) {
                    auto &f = fields[last];
                    while (f.begin < f.end && blank(data[f.begin]))
                        ++f.begin;
                    while (f.begin < f.end && blank(data[f.end - 1]))
                        --f.end;
                    f.lineEnd = end;
                    f.next = u32(fields.size());
                }
            }
            while (lo < size && data[lo] != '\n')
                ++lo;
            at = lo + 1;
        }
        return true;
    }
    string take(size_t &index, bool line, bool raw) const {
        if (index >= fields.size())
            return {};
        auto f = fields[index];
        index = line ? f.next : index + 1;
        u32 end = line ? f.lineEnd : f.end;
        if (!raw && end - f.begin >= 2 && data[f.begin] == '"' && data[end - 1] == '"') {
            ++f.begin;
            --end;
        }
        return data.substr(f.begin, end - f.begin);
    }
};

struct ConfigStreams {
    struct Cursor {
        shared_ptr<const RecordFile> file;
        size_t index = 0;
    };
    map<int, Cursor> files;
    int next = 0;
    template <class Args, class Result>
    bool run(u32 id, const Args &args, const Archive &arc, Result &ret, bool &failed) {
        if (id == 0xe4e3b40d) { // file_open
            if (args.size() != 1 || args[0].s.empty() || files.size() >= 32 || next >= 1000000)
                return failed = true;
            auto name = resourceName(args[0].s);
            auto file = make_shared<RecordFile>();
            if (!arc.find(name) || !file->parse(arc.config(name)))
                return failed = true;
            files[++next] = {std::move(file)};
            ret = next;
            return true;
        }
        if (id != 0x2539d212 && id != 0x55232561 && id != 0x6008bebb && id != 0xe8a6a59f &&
            id != 0xd6333b3c)
            return false;
        if (args.size() != 1)
            return failed = true;
        auto pos = files.find(args[0].i);
        if (pos == files.end())
            return failed = true;
        if (id == 0xd6333b3c) { // file_close
            files.erase(pos);
            return true;
        }
        auto &cursor = pos->second;
        bool line = id == 0x6008bebb || id == 0xe8a6a59f;
        auto field = cursor.file->take(cursor.index, line, id == 0xe8a6a59f);
        if (id == 0x2539d212)
            ret = runtime::parseInt(field.c_str());
        else
            ret = std::move(field);
        return true;
    }
};
} // namespace ocha::majiro
