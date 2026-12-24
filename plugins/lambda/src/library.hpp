#pragma once
#include "messages.hpp"
#include <optional>

namespace lambda_cls {
// Unqualified group references bind within their own message table.
// A reference outside that scope must name one unique exported group.
struct MessageLibrary {
    using Id = pair<size_t, size_t>;
    using Symbol = optional<Id>;
    vector<Messages> books;
    map<pair<size_t, string>, Symbol> local;
    map<string, Symbol> exported;
    vector<Id> entries;
    size_t totalLines = 0, totalGroups = 0;
    string error;
    bool fail(string text) {
        error = "Lambda MBT0 " + std::move(text);
        return false;
    }
    bool add(Messages book) {
        if ((totalLines += book.lines.size()) > 1000000 ||
            (totalGroups += book.groups.size()) > 200000)
            return fail("消息目录超出容量上限");
        const auto scope = books.size();
        for (size_t i = 0; i < book.groups.size(); ++i) {
            const auto &g = book.groups[i];
            Id id{scope, i};
            if (g.count && book.lines[g.first] == "#TYPE_OP")
                entries.push_back(id);
            if (g.name.empty())
                continue;
            auto [it, newName] = local.emplace(make_pair(scope, g.name), id);
            if (!newName)
                it->second.reset();
            auto [other, newExport] = exported.emplace(g.name, id);
            if (!newExport)
                other->second.reset();
        }
        books.push_back(std::move(book));
        return true;
    }
    Symbol resolve(size_t scope, const string &name) const {
        if (auto it = local.find({scope, name}); it != local.end())
            return it->second;
        if (auto it = exported.find(name); it != exported.end())
            return it->second;
        return nullopt;
    }
    struct Expansion {
        vector<string> lines;
        set<Id> active;
        size_t scanned = 0, bytes = 0;
    };
    bool append(Id id, Expansion &out) {
        if (out.active.size() >= 64 || !out.active.insert(id).second)
            return fail("消息组循环引用或调用过深");
        const auto &book = books.at(id.first);
        const auto &group = book.groups.at(id.second);
        if (!group.count)
            return fail("目标消息组为空");
        bool tail = false;
        for (size_t i = group.first; i < group.first + group.count; ++i) {
            const auto &line = book.lines[i];
            if (++out.scanned > 1000000)
                return fail("消息组展开次数超出上限");
            if (line.empty())
                continue;
            if (tail)
                return fail("#NEXT_MES 后仍有指令");
            auto sep = line.find(':');
            auto tag = string_view(line).substr(0, sep);
            if (tag == "#MES_ADD" || tag == "#CALL" || tag == "#NEXT_MES") {
                if (sep == line.npos || !keyName(string_view(line).substr(sep + 1)))
                    return fail("引用的消息组名称无效");
                auto name = line.substr(sep + 1);
                auto dest = resolve(id.first, name);
                if (!dest)
                    return fail("引用的消息组不存在或重名 " + name);
                if (!append(*dest, out))
                    return false;
                tail = tag == "#NEXT_MES";
                continue;
            }
            if (out.lines.size() >= 300000 || (out.bytes += line.size()) > (64u << 20))
                return fail("消息组展开结果过大");
            out.lines.push_back(line);
        }
        out.active.erase(id);
        return true;
    }
    bool opening(vector<string> &output) {
        if (entries.empty())
            return true;
        if (entries.size() != 1)
            return fail("有多个 #TYPE_OP 入口");
        Expansion out;
        if (!append(entries.front(), out))
            return false;
        output = std::move(out.lines);
        return true;
    }
};
} // namespace lambda_cls
