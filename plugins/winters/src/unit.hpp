#pragma once
#include "runtime/scene_state.hpp"
#include <optional>
#include <set>

namespace winters {
using namespace ocha::playback;

struct Unit {
    struct Command {
        unsigned op = 0, a = 0, b = 0, c = 0;
        bool named = false;
        bool is(unsigned id, unsigned x, unsigned y = 0, unsigned z = 0) const {
            return op == id && a == x && b == y && c == z && !named;
        }
        bool wide(const u8 *p) {
            unsigned tag = le16(p), type = le16(p + 2);
            unsigned x = le16(p + 4), y = le16(p + 6), z = le16(p + 8), other = le16(p + 10);
            unsigned id = le(p + 12);
            if (tag > 255 || other)
                return false;
            op = tag;
            switch (tag) {
            case 0x10:
            case 0x11:
            case 0x30:
            case 0x31:
                if ((type != 0 && type != 0x8000) || z || id > 65535)
                    return false;
                named = type == 0x8000;
                a = id;
                b = tag == 0x30 ? y : x;
                c = tag == 0x30 ? x : y;
                break;
            case 0x41:
                if (type || y || z || id != 1)
                    return false;
                a = x;
                b = 1;
                break;
            case 0x60:
            case 0x68:
                if (type || z || (id != UINT32_MAX && id >= 65535))
                    return false;
                a = x;
                b = id == UINT32_MAX ? 65535 : id;
                c = y;
                break;
            default:
                if (type > 15 || id)
                    return false;
                op = type * 256 + tag;
                a = x;
                b = y;
                c = z;
            }
            return true;
        }
    };
    struct Menu {
        vector<Choice> answers;
        size_t end = 0;
    };
    bool capybara = false;
    vector<Command> code;
    vector<string> labels, references, voices, messages;
    map<string, size_t> locations;
    map<size_t, Menu> menus;
    map<size_t, size_t> edges;
    map<size_t, string> media;
    size_t offset(size_t pc) const { return capybara ? 20 + 16 * pc : 16 + 8 * pc; }

    // IAGS records the address of the last instruction. CAPYBARA records
    // the byte count of the instruction array including its terminator.
    bool parse(const Bytes &data) {
        if (data.size() < 48 || data.size() > (16u << 20))
            return false;
        capybara = !memcmp(data.data(), "CAPYBARA ISD 001", 16);
        if (!capybara && memcmp(data.data(), "IAGS_ISD_02 ", 12))
            return false;
        const size_t start = offset(0), stride = offset(1) - start;
        size_t n = le(data.data() + start - 4);
        if (n % stride || n < 16 || n > (8u << 20))
            return false;
        size_t end = n + (capybara ? 4 : 8);
        if (end <= start || end + stride + 16 > data.size())
            return false;
        auto terminator = data.data() + end;
        if (capybara) {
            if (le(terminator) != 0x00ff00ff || le(terminator + 4) != UINT32_MAX ||
                le(terminator + 8) != UINT32_MAX || le(terminator + 12) != UINT32_MAX)
                return false;
        } else if (le(terminator) != UINT32_MAX || le(terminator + 4) != UINT32_MAX)
            return false;
        size_t pos = end + stride;
        for (auto *table : {&labels, &references, &voices, &messages}) {
            if (data.size() - pos < 4)
                return false;
            size_t length = le(data.data() + pos);
            pos += 4;
            if (length > data.size() - pos)
                return false;
            string_view text(reinterpret_cast<const char *>(data.data() + pos), length);
            pos += length;
            while (!text.empty()) {
                size_t e = text.find("\r\n");
                if (!e || e > 4096 || table->size() >= 65536)
                    return false;
                auto row = text.substr(0, e);
                bool dialogue = table == &messages;
                if (any_of(row.begin(), row.end(), [=](unsigned char c) {
                        return (c < 32 && !(dialogue && c == '\t')) || c == 127;
                    }))
                    return false;
                auto value = utf8(row);
                if (value.find("\xef\xbf\xbd") != string::npos || value.find('\0') != string::npos)
                    return false;
                table->push_back(std::move(value));
                text.remove_prefix(e + 2);
            }
        }
        if (pos != data.size())
            return false;
        code.reserve((end - start) / stride);
        for (size_t i = start; i < end; i += stride) {
            auto p = data.data() + i;
            Command cmd;
            if (capybara) {
                if (!cmd.wide(p))
                    return false;
            } else
                cmd = {le16(p), le16(p + 2), le16(p + 4), le16(p + 6)};
            if (cmd.named && cmd.a >= voices.size())
                return false;
            if (cmd.op == 0x4e) {
                if (cmd.a >= labels.size() || cmd.b || cmd.c ||
                    !locations.emplace(labels[cmd.a], code.size()).second)
                    return false;
            }
            if ((cmd.op == 0x40 || cmd.op == 0x41) &&
                (cmd.a >= references.size() || cmd.b != unsigned(cmd.op == 0x41) || cmd.c))
                return false;
            if (cmd.op == 0x60 || cmd.op == 0x68) {
                if (cmd.a >= messages.size() ||
                    (cmd.c && !(capybara && cmd.op == 0x60 && cmd.c == 7)) ||
                    (cmd.b != 0xffff && cmd.b >= voices.size()))
                    return false;
            }
            code.push_back(cmd);
        }
        return locations.size() == labels.size();
    }
    bool jump(size_t pc, size_t &target) const {
        if (pc >= code.size() || code[pc].op != 0x40)
            return false;
        auto found = locations.find(references[code[pc].a]);
        if (found == locations.end())
            return false;
        target = found->second;
        return true;
    }

    // Menu dispatch compares one-based answer IDs. A single-item prompt
    // has just one guarded jump. Larger menus end with a default jump.
    bool menu(size_t pc, Menu &out) const {
        if (pc >= code.size() || code[pc].op != 0x68 || code[pc].b != 0xffff)
            return false;
        string_view row = messages[code[pc].a];
        size_t n = count(row.begin(), row.end(), ',') + 1;
        if (n > (capybara ? 16u : 4u) || (!capybara && n < 2) ||
            code.size() - pc < (n == 1 ? 4 : 2 + 4 * (n - 1)))
            return false;
        size_t cursor = pc + 1;
        vector<unsigned> tests;
        for (size_t i = 1; i <= n; ++i) {
            size_t next = row.find(',');
            auto label = row.substr(0, next);
            if (label.empty() || label.size() > 512)
                return false;
            row.remove_prefix(next == string_view::npos ? row.size() : next + 1);
            if (i < n || n == 1) {
                auto cmp = code[cursor++];
                if (!cmp.is(0xc70, cmp.a, 1, unsigned(i)) ||
                    std::find(tests.begin(), tests.end(), cmp.a) != tests.end())
                    return false;
                tests.push_back(cmp.a);
            }
            size_t destination;
            if (!jump(cursor++, destination))
                return false;
            out.answers.push_back({string(label), int(destination)});
            if (i < n && !code[cursor++].is(0x7e, tests.back()))
                return false;
        }
        while (!tests.empty()) {
            if (!code[cursor++].is(0x7f, tests.back()))
                return false;
            tests.pop_back();
        }
        out.end = cursor;
        return true;
    }
};
} // namespace winters
