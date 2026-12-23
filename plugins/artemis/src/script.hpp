#pragma once
#include "archive_resources.hpp"
#include "sha1.hpp"
#include "story.hpp"

// Artemis Engine (.pfs archive incl. SHA-1 XOR pf4/5/8/9 + .ast Lua table script) runtime.
namespace ocha::playback {
namespace {
struct Artemis : Story {
    static bool mountPfsFile(Resources &arc, const string &path, const string &prefix) {
        FILE *f = runtime::openBinary(path.c_str(), "rb");
        if (!f)
            return false;
        u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
        u8 h[15]{};
        bool ok = fileSize >= 15 && runtime::seekOffset(f, 0, SEEK_SET) &&
                  fread(h, 1, 15, f) == 15;
        if (!ok || (memcmp(h, "pf2", 3) && memcmp(h, "pf4", 3) && memcmp(h, "pf5", 3) &&
                    memcmp(h, "pf6", 3) && memcmp(h, "pf8", 3) && memcmp(h, "pf9", 3))) {
            fclose(f);
            return false;
        }
        u8 ver = h[2];
        bool isPf2 = ver == '2';
        bool encrypted = (ver == '4' || ver == '5' || ver == '8' || ver == '9');
        u32 indexSize = pack::le(h + 3);
        u32 count = pack::le(h + (isPf2 ? 11 : 7));
        if (!count || count > 200000 || indexSize > 32u * 1024 * 1024 ||
            7ull + indexSize > fileSize) {
            fclose(f);
            return false;
        }
        Bytes idx(indexSize);
        ok = runtime::seekOffset(f, 7, SEEK_SET) && fread(idx.data(), 1, idx.size(), f) == idx.size();
        fclose(f);
        if (!ok)
            return false;
        std::array<u8, 20> key{};
        if (encrypted)
            key = artemis::sha1(idx.data(), idx.size());
        size_t pos = isPf2 ? 8 : 4;
        size_t reserved = isPf2 ? 12 : 4;
        size_t added = 0;
        for (u32 i = 0; i < count; ++i) {
            if (arc.files.size() >= 200000 || pos + 4 > idx.size())
                return false;
            u32 nameLen = pack::le(idx.data() + pos);
            pos += 4;
            if (!nameLen || nameLen > 1024 || pos + nameLen + reserved + 8 > idx.size())
                return false;
            string rawName(reinterpret_cast<const char *>(idx.data() + pos), nameLen);
            pos += nameLen + reserved;
            u64 off = pack::le(idx.data() + pos);
            u64 sz = pack::le(idx.data() + pos + 4);
            pos += 8;
            if (off > fileSize || sz > fileSize - off || sz > UINT32_MAX || off > UINT32_MAX)
                return false;
            std::function<Bytes()> unpack;
            if (encrypted) {
                unpack = [path, off, sz, key] {
                    Bytes data(static_cast<size_t>(sz));
                    if (sz && runtime::readFileAt(path.c_str(), off, data.data(), u32(sz)) != int(sz))
                        return Bytes{};
                    for (size_t k = 0; k < data.size(); ++k)
                        data[k] ^= key[k % 20];
                    return data;
                };
            }
            if (addArchiveEntry(arc, prefix, rawName, path, off, sz, std::move(unpack)))
                ++added;
        }
        return added > 0;
    }

    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        const auto base = dirOf(selected);
        if (!mountSiblings<mountPfsFile>(arc, h, selected, base, ".pfs", ".ast")) return false;
        if (lower(selected).ends_with(".ast")) {
            entry = resourceName(selected);
            return arc.find(entry);
        }
        for (const char *cand : {"script/start.ast", "start.ast", "01.ast", "script/01.ast"}) {
            if (arc.find(base + cand)) {
                entry = base + cand;
                return true;
            }
        }
        for (const auto &[k, _] : arc.files) {
            if (k.ends_with(".ast")) {
                entry = k;
                return true;
            }
        }
        return false;
    }

    // Minimal Lua string value extractor: finds key = "..." or key = '...' inside a slice.
    static string luaField(const string &s, const string &key) {
        string needle = key + "=";
        string compact;
        compact.reserve(s.size());
        bool inQ = false;
        char q = 0;
        for (char c : s) {
            if (inQ) {
                compact += c;
                if (c == q) inQ = false;
            } else if (c == '"' || c == '\'') {
                inQ = true;
                q = c;
                compact += c;
            } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                compact += c;
            }
        }
        auto pos = compact.find(needle);
        if (pos == string::npos) return {};
        pos += needle.size();
        if (pos >= compact.size()) return {};
        if (compact[pos] == '"' || compact[pos] == '\'') {
            char quote = compact[pos++];
            string out;
            while (pos < compact.size() && compact[pos] != quote) {
                if (compact[pos] == '\\' && pos + 1 < compact.size()) {
                    char n = compact[++pos];
                    if (n == 'n') out += ' ';
                    else out += n;
                } else {
                    out += compact[pos];
                }
                ++pos;
            }
            return out;
        }
        auto end = compact.find_first_of(",}", pos);
        return compact.substr(pos, end == string::npos ? compact.size() - pos : end - pos);
    }

    bool moreChoices() override {
        return pc < lines.size() && lines[pc].starts_with("@choice ");
    }

    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("@block "))
            labels[labelName(l.substr(7))] = i + 1;
    }

    bool compile(const string &content) override {
        // Parse Artemis .ast Lua table blocks into flat op lines.
        lines.clear();
        size_t pos = 0;
        string curSpeaker;
        while (pos < content.size() && lines.size() < 100000) {
            auto blockPos = content.find("block_", pos);
            if (blockPos == string::npos) break;
            auto eq = content.find('=', blockPos);
            if (eq == string::npos) break;
            string blkName = trim(content.substr(blockPos, eq - blockPos));
            auto brace = content.find('{', eq);
            if (brace == string::npos) break;
            int depth = 0;
            size_t end = brace;
            bool inQ = false;
            char q = 0;
            for (; end < content.size(); ++end) {
                char c = content[end];
                if (inQ) {
                    if (c == '\\' && end + 1 < content.size()) { ++end; continue; }
                    if (c == q) inQ = false;
                } else if (c == '"' || c == '\'') {
                    inQ = true;
                    q = c;
                } else if (c == '{') ++depth;
                else if (c == '}') {
                    if (--depth == 0) break;
                }
            }
            if (end >= content.size()) break;
            string blk = content.substr(brace, end - brace + 1);
            lines.push_back("@block " + blkName);
            // Parse sub-entries inside block_xxxxx = { ... }.
            size_t sp = 1;
            while (sp < blk.size()) {
                auto ob = blk.find('{', sp);
                if (ob == string::npos) break;
                int d = 0;
                size_t cb = ob;
                bool iq = false;
                char qc = 0;
                for (; cb < blk.size(); ++cb) {
                    char c = blk[cb];
                    if (iq) {
                        if (c == '\\' && cb + 1 < blk.size()) { ++cb; continue; }
                        if (c == qc) iq = false;
                    } else if (c == '"' || c == '\'') {
                        iq = true; qc = c;
                    } else if (c == '{') ++d;
                    else if (c == '}') {
                        if (--d == 0) break;
                    }
                }
                if (cb >= blk.size()) break;
                string item = blk.substr(ob + 1, cb - ob - 1);
                string t = trim(item);
                // Extract tag in quotes: "bg", "fg", "bgm", "se", "text", "excall", "select"
                string tag;
                if (!t.empty() && (t[0] == '"' || t[0] == '\'')) {
                    auto qend = t.find(t[0], 1);
                    if (qend != string::npos) tag = lower(t.substr(1, qend - 1));
                }
                if (tag == "bg") {
                    string f = luaField(item, "file");
                    if (!f.empty()) lines.push_back("@bg " + f);
                } else if (tag == "fg") {
                    string f = luaField(item, "file");
                    string id = luaField(item, "id");
                    if (id.empty()) id = "0";
                    if (!f.empty()) lines.push_back("@fg " + id + " " + f);
                } else if (tag == "bgm") {
                    string f = luaField(item, "file");
                    if (!f.empty()) lines.push_back("@bgm " + f);
                } else if (tag == "se") {
                    string f = luaField(item, "file");
                    if (!f.empty()) lines.push_back("@se " + f);
                } else if (tag == "name") {
                    string nm = luaField(item, "name");
                    if (nm.empty()) nm = luaField(item, "ja");
                    curSpeaker = nm;
                } else if (tag == "text" || item.find("ja=") != string::npos ||
                           item.find("ja =") != string::npos) {
                    // Extract speaker name if embedded.
                    string nm = luaField(item, "name");
                    if (!nm.empty()) curSpeaker = nm;
                    // Collect quoted strings inside ja={ ... } / en={ ... } / cn={ ... }
                    string langKey = "ja";
                    auto lp = item.find("ja");
                    if (lp == string::npos) { lp = item.find("cn"); langKey = "cn"; }
                    if (lp == string::npos) { lp = item.find("en"); langKey = "en"; }
                    if (lp != string::npos) {
                        auto lbrace = item.find('{', lp);
                        if (lbrace != string::npos) {
                            string said;
                            size_t k = lbrace + 1;
                            while (k < item.size() && item[k] != '}') {
                                if (item[k] == '"' || item[k] == '\'') {
                                    char lq = item[k++];
                                    while (k < item.size() && item[k] != lq) {
                                        if (item[k] == '\\' && k + 1 < item.size()) {
                                            ++k;
                                            said += item[k] == 'n' ? ' ' : item[k];
                                        } else {
                                            said += item[k];
                                        }
                                        ++k;
                                    }
                                    if (k < item.size()) ++k;
                                } else {
                                    ++k;
                                }
                            }
                            said = trim(said);
                            if (!said.empty()) {
                                if (!curSpeaker.empty()) {
                                    lines.push_back("@speaker " + curSpeaker);
                                    curSpeaker.clear();
                                }
                                lines.push_back("@say " + said);
                            }
                        }
                    }
                } else if (tag == "excall" || tag == "jump") {
                    string f = luaField(item, "file");
                    string lbl = luaField(item, "label");
                    if (!lbl.empty()) lines.push_back("@jump " + lbl);
                    else if (!f.empty()) lines.push_back("@jump " + f);
                } else if (tag == "select") {
                    string label = luaField(item, "ja");
                    string target = luaField(item, "target");
                    if (!label.empty()) lines.push_back("@choice " + label + "|" + target);
                }
                sp = cb + 1;
            }
            pos = end + 1;
        }
        if (lines.empty())
            return false;
        indexLabels();
        pc = 0;
        return true;
    }

    void execute(const string &line) override {
        if (line.starts_with("@bg ")) {
            scene.setBackground(resource(line.substr(4)));
        } else if (line.starts_with("@fg ")) {
            auto parts = split(line.substr(4));
            if (parts.size() >= 2)
                scene.sprites[layer(parts[0])] = {resource(parts[1]), 0, 0};
        } else if (line.starts_with("@bgm ")) {
            scene.music = resource(line.substr(5), true);
        } else if (line.starts_with("@se ")) {
            scene.effect = resource(line.substr(4), true);
        } else if (line.starts_with("@speaker ")) {
            speaker = line.substr(9);
        } else if (line.starts_with("@say ")) {
            say(line.substr(5));
        } else if (line.starts_with("@jump ")) {
            string tgt = trim(line.substr(6));
            if (!lower(tgt).ends_with(".ast") && labels.count(labelName(tgt)))
                jump(tgt);
            else {
                string next = tgt;
                if (!lower(next).ends_with(".ast")) next += ".ast";
                string resolved = resolveScript(next);
                if (!resolved.empty()) loadScript(resolved);
                else ended = true;
            }
        } else if (line.starts_with("@choice ")) {
            string body = line.substr(8);
            auto bar = body.find('|');
            if (bar != string::npos) option(body.substr(0, bar), body.substr(bar + 1));
            else option(body, "");
        }
    }
};
} // namespace
} // namespace ocha::playback
