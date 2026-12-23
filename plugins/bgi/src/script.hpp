#pragma once
#include "archive_resources.hpp"
#include "dsc.hpp"
#include "package.hpp"
#include "story.hpp"

// BGI / Ethornell archive & BurikoCompiledScriptVer1.00 dialogue runner.
// Supports BURIKO ARC20 / PackFile (.arc) mounting with transparent BSE 1.0
// and DSC FORMAT 1.00 asset decoding, plus BurikoCompiledScriptVer1.00
// string-push (0x0003) / f_PrintMessage (0x0140) script playback.
namespace ocha::playback {
namespace {
struct Bgi : Story {
    static Bytes unpackBgiEntry(const string &path, u64 off, u64 sz) {
        Bytes data(static_cast<size_t>(sz));
        if (sz && runtime::readFileAt(path.c_str(), off, data.data(), u32(sz)) != int(sz))
            return {};
        // Iteratively peel BSE 1.0 and DSC FORMAT 1.00 layers (bounded to 4).
        for (int pass = 0; pass < 4; ++pass) {
            Bytes next;
            if (data.size() >= 80 && !memcmp(data.data(), "BSE 1.0\0", 8) &&
                bgi::decodeBse(data, next)) {
                data = std::move(next);
            } else if (data.size() >= 544 && !memcmp(data.data(), "DSC FORMAT 1.00\0", 16) &&
                       bgi::decodeDsc(data, next)) {
                data = std::move(next);
            } else {
                break;
            }
        }
        return data;
    }

    static bool mountBgiFile(Resources &arc, const string &path, const string &prefix) {
        pack::MountedPack pack;
        if (!pack::mountArchive<pack::mountBgi>(path.c_str(), pack))
            return false;
        size_t added = 0;
        for (const auto &item : pack.entries) {
            if (arc.files.size() >= 200000)
                return false;
            u64 off = item.offset, sz = item.size;
            if (addArchiveEntry(arc, prefix, item.name, path, off, sz,
                                [path, off, sz] { return unpackBgiEntry(path, off, sz); }))
                ++added;
        }
        return added > 0;
    }

    static bool isBurikoScript(const Bytes &raw) {
        return raw.size() >= 0x24 && !memcmp(raw.data(), "BurikoCompiledScriptVer1.00\0", 28);
    }

    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        if (!mountSiblings<mountBgiFile>(arc, h, selected, dirOf(selected), ".arc")) return false;
        // Deterministically select the first valid BurikoCompiledScriptVer1.00 entry.
        for (const auto &[k, _] : arc.files) {
            if (k.ends_with(".png") || k.ends_with(".ogg") || k.ends_with(".wav") ||
                k.ends_with(".bmp") || k.ends_with(".jpg") || k.ends_with(".arc"))
                continue;
            Bytes scriptBytes = arc.read(k, 1u << 20);
            if (isBurikoScript(scriptBytes)) {
                entry = k;
                return true;
            }
        }
        return false;
    }

    static string readCString(const Bytes &raw, size_t off) {
        if (off >= raw.size()) return {};
        const char *s = reinterpret_cast<const char *>(raw.data() + off);
        size_t maxLen = raw.size() - off;
        const void *nul = memchr(s, 0, maxLen);
        size_t len = nul ? static_cast<size_t>(static_cast<const char *>(nul) - s) : maxLen;
        if (!len || len > 4096) return {};
        return decode(Bytes(raw.begin() + off, raw.begin() + off + len));
    }

    bool loadScript(const string &file) override {
        if (!arc) return false;
        Bytes raw = arc->read(file, 16u << 20);
        if (!isBurikoScript(raw)) return false;
        u32 hdrRel = pack::le(raw.data() + 0x1C);
        u64 hdrSize = 0x1Cull + hdrRel;
        if (hdrSize + 8 > raw.size()) return false;
        // Locate last 0xF4 opcode (script end) or scan up to first string offset.
        size_t codeEnd = raw.size() & ~size_t(3);
        size_t minStrOff = raw.size();
        vector<string> strStack;
        lines.clear();
        currentFile = resourceName(file);
        for (size_t pos = static_cast<size_t>(hdrSize); pos + 4 <= codeEnd && pos < minStrOff;
             pos += 4) {
            u32 op = pack::le(raw.data() + pos);
            if (op == 0x00000000u || op == 0x00000001u) {
                if (pos + 8 > codeEnd) break;
                pos += 4;
            } else if (op == 0x00000003u) {
                if (pos + 8 > codeEnd) break;
                u32 strRel = pack::le(raw.data() + pos + 4);
                u64 strOff = hdrSize + strRel;
                if (strOff >= hdrSize && strOff < raw.size()) {
                    if (strOff < minStrOff) minStrOff = static_cast<size_t>(strOff);
                    string s = trim(readCString(raw, static_cast<size_t>(strOff)));
                    if (!s.empty()) strStack.push_back(std::move(s));
                    if (strStack.size() > 64) strStack.erase(strStack.begin());
                }
                pos += 4;
            } else if (op == 0x00000140u) {
                // f_PrintMessage: emit pending dialogue (and optional speaker name).
                if (!strStack.empty()) {
                    string msg = std::move(strStack.back());
                    strStack.pop_back();
                    if (!strStack.empty() && strStack.back().size() <= 48) {
                        lines.push_back("@speaker " + strStack.back());
                        strStack.pop_back();
                    }
                    lines.push_back("@say " + msg);
                }
                strStack.clear();
            } else if (op == 0x000000F4u || op == 0x0000001Bu) {
                break;
            }
        }
        indexLabels();
        pc = 0;
        return !lines.empty();
    }

    void indexLine(const string &, size_t) override {}

    void execute(const string &line) override {
        if (line.starts_with("@speaker ")) {
            speaker = line.substr(9);
        } else if (line.starts_with("@say ")) {
            say(line.substr(5));
        }
    }
};
} // namespace
} // namespace ocha::playback
