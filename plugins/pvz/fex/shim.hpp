#pragma once
#include "machine.hpp"
#include "d3d7_gles.hpp"
#include "gdi.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <bit>
#include <cstdlib>
#include <deque>
#include <map>
#include <set>
#include <unordered_map>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <unicode/uchar.h>

namespace pvzfex {

// Single-window Win32 services. Guest threads share a single host thread.
// Only the trial launcher can request a nested x86 game. No host process launches.
struct Shim final : Machine {
    struct Message {
        Word type, key, point, hwnd = 1;
    };
    std::deque<Message> messages;
    std::map<Word, std::deque<Message>> threadMessages;
    std::vector<Word> exitHandlers;
    struct Object {
        Word type;
        std::string name;
        Word size = 0, ptr = 0, refs = 1;
        bool signal = false, manual = false;
    };
    std::map<Word, Object> objects;
    std::multimap<Word, Word> views;
    std::map<Word, Word> crtLocks, periods;
    Word nextObject = 0x22000, seed = 1, priority = 0, errorMode = 0;
    void releaseObject(Word id) {
        auto i = objects.find(id);
        if (i != objects.end() && !--i->second.refs) {
            if (i->second.ptr)
                heapFree(i->second.ptr);
            objects.erase(i);
        }
    }
    std::string ascii16(Word ptr) {
        std::string out;
        for (Word i = 0; i < 512; ++i) {
            auto p = static_cast<const unsigned char *>(address(ptr + 2 * i, 2));
            if (!p || p[1])
                return {};
            if (!p[0])
                return out;
            out.push_back(p[0]);
        }
        return {};
    }
    Word lastInput = 0, resourceIndex = 0;
    static constexpr Word screenDC = 0x31010000;
    Word cursor = 0, nextCursor = 0x22000000, windowStyle = 0, focus = 1, capture = 0;
    bool windowVisible = false, windowEnabled = true, windowActive = false, windowUnicode = false;
    struct Window {
        Word procedure, owner, style;
        std::map<Word, Word> extra;
    };
    std::map<std::string, Word> classes;
    std::map<Word, Window> windows;
    Word lastClass = 0, nextWindow = 4;
    std::map<Word, Word> customCursors;
    auto &queueFor(Word owner) { return owner ? threadMessages[owner] : messages; }
    std::map<std::string, Word> registeredMessages;
    std::string title;
    void rect(Word dst, Word l, Word t, Word r, Word b) {
        write(dst, l);
        write(dst + 4, t);
        write(dst + 8, r);
        write(dst + 12, b);
    }
    struct Search {
        std::vector<std::string> items;
        size_t pos = 0;
    };
    std::map<Word, Search> searches;
    static std::string foldPath(std::string v) {
        for (char &c : v)
            if (c >= 'A' && c <= 'Z')
                c += 32;
        return v;
    }
    static bool matchFile(std::string mask, std::string name) {
        mask = foldPath(mask);
        name = foldPath(name);
        size_t pat = 0, pos = 0, start = mask.npos, last = 0;
        while (pos < name.size()) {
            if (pat < mask.size() && (mask[pat] == '?' || mask[pat] == name[pos])) {
                ++pat;
                ++pos;
            } else if (pat < mask.size() && mask[pat] == '*') {
                start = pat++;
                last = pos;
            } else if (start != mask.npos) {
                pat = start + 1;
                pos = ++last;
            } else
                return false;
        }
        while (pat < mask.size() && mask[pat] == '*')
            ++pat;
        return pat == mask.size();
    }
    // Resolve DOS case insensitivity inside the selected game or save root.
    static std::string resolve(const std::string &root, std::string rel) {
        namespace fs = std::filesystem;
        fs::path path(root);
        if (root.empty() || rel.find(':') != rel.npos || fs::path(rel).has_root_path())
            return {};
        for (const auto &part : fs::path(rel)) {
            if (part == "..")
                return {};
            if (part == "." || part.empty())
                continue;
            std::error_code ec;
            auto next = path / part;
            if (!fs::exists(next, ec)) {
                fs::directory_iterator i(path, ec), end;
                for (; !ec && i != end; i.increment(ec)) {
                    if (foldPath(i->path().filename().string()) == foldPath(part.string())) {
                        next = i->path();
                        break;
                    }
                }
            }
            if (fs::is_symlink(fs::symlink_status(next, ec)))
                return {};
            path = next;
        }
        return path.string();
    }
    bool nextFile(Search &search, Word out, bool wide) {
        if (search.pos >= search.items.size())
            return false;
        auto &p = search.items[search.pos++];
        struct stat st{};
        if (stat(p.c_str(), &st))
            return false;
        auto name = std::filesystem::path(p).filename().string();
        Word n = wide ? 592 : 320;
        auto ptr = static_cast<unsigned char *>(address(out, n));
        if (!ptr)
            return false;
        std::memset(ptr, 0, n);
        write(out, S_ISDIR(st.st_mode) ? 16 : 32);
        uint64_t ts = uint64_t(st.st_mtime) * 10000000 + 116444736000000000ull;
        for (auto i : {4, 12, 20})
            std::memcpy(ptr + i, &ts, 8);
        write(out + 28, uint64_t(st.st_size) >> 32);
        write(out + 32, st.st_size);
        for (size_t i = 0; i < std::min<size_t>(259, name.size()); ++i)
            ptr[44 + i * (wide ? 2 : 1)] = name[i];
        return true;
    }
    std::map<Word, bool> textFiles;
    std::map<Word, FILE *> streams;
    std::string debugLine;

    Word comDepth = 0;
    std::map<Word, std::string> registryHandles;
    using RegValue = std::pair<Word, std::vector<unsigned char>>;
    std::map<std::string, std::map<std::string, RegValue>> registry;
    struct Surface {
        Word ptr, w, h, caps, key = 0;
        bool locked = false, keyed = false;
        uint8_t fmt = FmtRGBA8;
        uint8_t bpp = 4;
        Word pitch = 0;
        uint64_t version = 1;
        Word lockY0 = 0, lockY1 = 0;
        int refs = 1;
    };
    D3d7State d3d;
    Word dirtyY0 = 0, dirtyY1 = height;
    void markDirtyRows(int y0, int y1) {
        y0 = std::max(0, y0);
        y1 = std::min(int(height), y1);
        if (y1 <= y0)
            return;
        if (!dirty) {
            dirtyY0 = Word(y0);
            dirtyY1 = Word(y1);
            dirty = true;
        } else {
            dirtyY0 = std::min(dirtyY0, Word(y0));
            dirtyY1 = std::max(dirtyY1, Word(y1));
        }
    }
    std::map<Word, Surface> surfaces;
    Word back = 0, clipWindow = 0;
    // The DX7 presenter issues Lock(WAIT | READONLY) immediately followed by
    // Unlock(nullptr) as a GPU fence. There is no CPU access to lpSurface.
    // Only elide the readback when the *entire* straight-line continuation
    // resolves to our Unlock on the same surface. Ordinary read locks (e.g.
    // D3DTester) must still see the pixels, even later in the same frame.
    bool isPresentFence(const State &s, Word pc, Word which) {
        static const bool forceReadback = [] {
            auto *p = std::getenv("OCHA_PVZ_FORCE_READBACK");
            return p && *p && *p != '0';
        }();
        static constexpr uint8_t unlock[] = {
            0x8b, 0x47, 0x68,                   // mov eax,[edi+68h]
            0x8b, 0x08,                         // mov ecx,[eax]
            0x8b, 0x91, 0x80, 0x00, 0x00, 0x00, // mov edx,[ecx+32*4]
            0x53, 0x50, 0xff, 0xd2              // push ebx (null), push eax, call edx
        };
        const Word slot = Word(s.gregs[7]) + 0x68;
        return !forceReadback && !s.gregs[3] && pc >= base && pc <= gates - sizeof(unlock) &&
               !std::memcmp(address(pc, sizeof(unlock)), unlock, sizeof(unlock)) &&
               valid(slot, 4) && read(slot) == which && valid(which, 4) &&
               read(which) == surface + 4 && read(surface + 4 + 32 * 4) == gate(Unlock);
    }

    Word newSurface(Word w, Word h, Word caps, uint8_t fmt = FmtRGBA8, uint8_t bpp = 4) {
        if (!w || !h || w > 4096 || h > 4096)
            return 0;
        Word pitch = w * bpp;
        Word ptr = heapAlloc(pitch * h, true);
        if (!ptr)
            return 0;
        Word obj = heapAlloc(4, true);
        if (!obj) {
            heapFree(ptr);
            return 0;
        }
        write(obj, surface + 4);
        Surface s{ptr, w, h, caps, 0, false, false, fmt, bpp, pitch, 1, 0, h};
        surfaces[obj] = s;
        return obj;
    }
    Graphics graphics;
    std::map<std::string, std::string> environment;
    std::map<Word, Word> audioConfig;
    Word audioError = 0, volume = 100;
    bool audioReady = false;
    struct Thread {
        State cpu{};
        Word block = 0, code = 0, deadline = 0;
        bool done = false, suspended = false, waiting = false;
    };
    std::map<Word, Thread> threads;
    Shim() { threads.try_emplace(0); }
    Word current = 0;
    Word threadId() const { return current ? current : Word(gettid()); }
    void schedule(State &state) {
        auto i = threads.find(current);
        std::memcpy(&i->second.cpu, &state, sizeof(State));
        i->second.block = teb;
        for (size_t count = 0; count < threads.size(); ++count) {
            if (++i == threads.end())
                i = threads.begin();
            if (i->second.done || i->second.suspended)
                continue;
            current = i->first;
            std::memcpy(&state, &i->second.cpu, sizeof(State));
            teb = i->second.block;
            activateTeb(teb);
            return;
        }
        ended = true;
    }

    std::map<std::string, Word> attributes;

    Word clipboardViewer = 0, caretWindow = 0, caretPoint = 0;
    bool clipboardOpen = false, showCaret = false;
    std::map<Word, Word> clipData;

    Word winsock = 0, socketError = 0;

    struct Jump {
        Word bp, bx, di, si, sp, ip, seh, thread;
        uint64_t shadow;
    };
    std::map<Word, Jump> jumps;
    std::map<Word, std::map<Word, std::vector<unsigned char>>> netSessions;
    struct Launch {
        std::string file, module, command;
        Word process = 0, thread = 0, code = 259;
        bool pending = false, terminate = false, suspended = false;
    } child;
    bool enumerating = false, childVisible = false;
    std::vector<Word> enumWindows;

    unsigned localeIndex = 0;
    static constexpr uint16_t gbk[] = {
#include "pvz_gbk.inc"
    };
    static Word toGbk(uint16_t ch) {
        static const auto reverse = [] {
            std::array<uint16_t, 65536> result{};
            for (Word i = 0; i < std::size(gbk); ++i)
                if (gbk[i])
                    result[gbk[i]] = ((0x81 + i / 191) << 8) | (64 + i % 191);
            return result;
        }();
        return ch < 128 ? ch : ch == 0x20ac ? 128 : reverse[ch];
    }
    Word convert(bool wide, Word cp, Word src, Word n, Word dst, Word cap, Word fallback, Word usedDefault) {
        if ((cp > 3 && cp != 936) || !n || !src || (cap && !dst) || cap > INT32_MAX) {
            write(teb + 0x34, 87);
            return 0;
        }
        bool terminated = n == ~0u;
        Word size = wide ? 2 : 1;
        if (!valid(src, size)) {
            error = true;
            return 0;
        }
        if (terminated)
            n = remaining(src) / size;
        auto in = static_cast<const unsigned char *>(address(src, size_t(n) * size));
        if (!in)
            return 0;
        Word pos = 0;
        bool replaced = false, done = false;
        for (Word i = 0; i < n; ++i) {
            Word code = in[size * i];
            if (wide)
                code |= Word(in[2 * i + 1]) << 8;
            done = terminated && code == 0;
            if (wide) {
                Word encoded = toGbk(code);
                if (!encoded && code) {
                    replaced = true;
                    encoded = '?';
                    if (fallback) {
                        auto ch = static_cast<unsigned char *>(address(fallback, 1));
                        if (!ch)
                            return 0;
                        encoded = *ch;
                    }
                }
                Word length = encoded > 255 ? 2 : 1;
                if (cap) {
                    if (pos + length > cap) {
                        write(teb + 0x34, 122);
                        return 0;
                    }
                    auto out = static_cast<unsigned char *>(address(dst + pos, length));
                    if (!out)
                        return 0;
                    if (length == 2)
                        *out++ = encoded >> 8;
                    *out = encoded;
                }
                pos += length;
            } else {
                if (code == 128)
                    code = 0x20ac;
                else if (code > 128) {
                    Word trail = i + 1 < n ? in[i + 1] : 0;
                    Word ch =
                        code < 255 && trail >= 64 && trail < 255 ? gbk[(code - 129) * 191 + trail - 64] : 0;
                    if (ch)
                        ++i;
                    code = ch ? ch : 0xfffd;
                }
                if (cap) {
                    if (pos >= cap) {
                        write(teb + 0x34, 122);
                        return 0;
                    }
                    auto out = address(dst + 2 * pos, 2);
                    if (!out)
                        return 0;
                    std::memcpy(out, &code, 2);
                }
                ++pos;
            }
            if (done)
                break;
        }
        if (terminated && !done) {
            write(teb + 0x34, 87);
            return 0;
        }
        if (usedDefault)
            write(usedDefault, replaced);
        return pos;
    }
    std::string generatedGame;
    int files[16]{};
    Word proc = 0, timer = 0, interval = 0, due = 0;
    Word x = 0, y = 0, exitCode = 0;
    bool down = false, dirty = false, quit = false, locked = false;
    uint64_t transfers = 0;
    // A separate 32-bit heap owned by the guest. Never expose host pointers.
    static constexpr Word heapHandle = 0x10001;
    Word nextCtor = 0, endCtor = 0;
    std::array<bool, 64> tls{};
    std::unordered_map<Word, Word> used;
    std::map<Word, Word> available;
    std::set<std::pair<Word, Word>> freeBySize;
    std::unordered_map<Word, Word> owners;
    std::map<Word, Word> heaps{{heapHandle, 0}};
    std::unordered_map<Word, uint64_t> heapBytes;
    const Word cookie = arc4random() | 1;
    // Dynamic library handles identify built-in shims only.
    static constexpr const char *modules[] = {"kernel32", "user32",   "ddraw",   "msvcr90", "msvcp90",
                                              "winmm",    "advapi32", "gdi32",   "gdi42",   "rpcrt4",
                                              "version",  "dsound",   "ole32",   "shell32", "bass",
                                              "oleaut32", "iphlpapi", "wsock32", "wininet", "d3d8"};
    static constexpr Word moduleStart = 0x78000000;
    Word module(Word p, bool wide) {
        std::string name;
        for (unsigned i = 0; i < 260; ++i) {
            auto ptr = static_cast<unsigned char *>(address(p + i * (wide ? 2 : 1), wide ? 2 : 1));
            if (!ptr)
                return 0;
            if (wide && ptr[1])
                return 0;
            auto ch = ptr[0];
            if (!ch) {
                if (name.ends_with(".dll"))
                    name.resize(name.size() - 4);
                for (Word j = 0; j < std::size(modules); ++j)
                    if (name == modules[j])
                        return moduleStart + (j << 16);
                break;
            }
            if (ch == '/' || ch == 92)
                name.clear();
            else
                name.push_back(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        }
        write(teb + 0x34, 126);
        return 0;
    }
    Word nextHeap = heapHandle + 1;
    bool owns(Word p, Word owner) const {
        auto it = owners.find(p);
        return it != owners.end() && it->second == owner;
    }
    Word heapAlloc(Word size, bool zero, Word owner = heapHandle) {
        auto hIt = heaps.find(owner);
        if (hIt == heaps.end())
            return 0;
        if (Word max = hIt->second) {
            if (heapBytes[owner] + size > max)
                return 0;
        }
        if (size > (heapSize))
            return 0;
        if (available.empty() && used.empty()) {
            available.emplace(heapBase, heapSize);
            freeBySize.emplace(heapSize, heapBase);
        }
        Word n = (std::max(size, 1u) + 15) & ~15u;
        auto sIt = freeBySize.lower_bound({n, 0});
        if (sIt == freeBySize.end())
            return 0;
        auto [total, addr] = *sIt;
        freeBySize.erase(sIt);
        available.erase(addr);
        if (total > n) {
            available.emplace(addr + n, total - n);
            freeBySize.emplace(total - n, addr + n);
        }
        used.emplace(addr, n);
        owners.emplace(addr, owner);
        heapBytes[owner] += n;
        if (zero)
            std::memset(address(addr, n), 0, n);
        return addr;
    }
    bool heapFree(Word p) {
        auto i = used.find(p);
        if (i == used.end())
            return false;
        Word n = i->second;
        used.erase(i);
        auto oIt = owners.find(p);
        if (oIt != owners.end()) {
            auto &bytesUsed = heapBytes[oIt->second];
            bytesUsed = bytesUsed >= n ? bytesUsed - n : 0;
            owners.erase(oIt);
        }
        auto next = available.lower_bound(p);
        if (next != available.end() && p + n == next->first) {
            freeBySize.erase({next->second, next->first});
            n += next->second;
            next = available.erase(next);
        }
        if (next != available.begin()) {
            auto prev = std::prev(next);
            if (prev->first + prev->second == p) {
                freeBySize.erase({prev->second, prev->first});
                prev->second += n;
                freeBySize.emplace(prev->second, prev->first);
                return true;
            }
        }
        available.emplace(p, n);
        freeBySize.emplace(n, p);
        return true;
    }
    using Clock = std::chrono::steady_clock;
    static uint64_t micros() {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
    }
    static Word now() { return Word(micros() / 1000); }
    ~Shim() override {
        for (auto [id, f] : streams)
            std::fclose(f);
        for (auto fd : files)
            if (fd)
                close(fd - 1);
    }

    Word inputWindow() const {
        if (windows.count(capture))
            return capture;
        return windows.count(focus) ? focus : 1;
    }
    void key(Word code, Word ch, bool pressed) {
        if (messages.size() > 60)
            return;
        auto hwnd = inputWindow();
        messages.push_back({pressed ? 256u : 257u, code, pressed ? 1u : 0xc0000001u, hwnd});
        if (ch && pressed)
            messages.push_back({258u, ch, 1, hwnd});
    }
    void pointer(int a, int b, bool press) {
        lastInput = now();
        x = std::clamp(a, 0, int(width) - 1);
        y = std::clamp(b, 0, int(height) - 1);
        if (press == down) {
            if (press && messages.size() < 62) {
                Message move{512u, 1, x | (y << 16), inputWindow()};
                if (!messages.empty() && messages.back().type == 512)
                    messages.back() = move;
                else
                    messages.push_back(move);
            }
            return;
        }
        if (press && messages.size() < 62)
            messages.push_back({512u, 0, x | (y << 16), inputWindow()});
        down = press;
        if (messages.size() < 64)
            messages.push_back({press ? 513u : 514u, press, x | (y << 16), inputWindow()});
    }
    const char *text(Word p) {
        auto *s = static_cast<const char *>(address(p, 1));
        if (s && std::memchr(s, 0, std::min<Word>(4096, remaining(p))))
            return s;
        error = true;
        return "";
    }
    static std::string relative(std::string name) {
        std::replace(name.begin(), name.end(), '\\', '/');
        if (name.starts_with("C:/"))
            name.erase(0, 3);
        if (name.empty() || name.find(':') != name.npos || name.starts_with('/') ||
            name.find("..") != name.npos)
            return {};
        return name;
    }
    static bool readable(const std::string &path) {
        struct stat st{};
        return stat(path.c_str(), &st) == 0;
    }
    Word file(const char *path, Word access, Word mode) {
        auto name = relative(path);
        if (name.empty())
            return ~0u;
        bool writable = (access & (0x40000000 | 4)) != 0;
        int flags = writable ? O_RDWR : O_RDONLY;
        if (writable && mode == 4)
            flags |= O_CREAT;
        else if (writable && mode == 2)
            flags |= O_CREAT | O_TRUNC;
        else if (mode != 3)
            return ~0u;
        if (access & 4)
            flags |= O_APPEND;
        for (Word i = 0; i < 16; ++i)
            if (!files[i]) {
                auto path = resolve(save, name);
                if (!writable && (path.empty() || !readable(path)))
                    path = resolve(data, name);
                if (path.empty())
                    return ~0u;
                int fd = open(path.c_str(), flags | O_CLOEXEC | O_NOFOLLOW, 0600);
                if (fd < 0)
                    return ~0u;
                if (writable && mode == 2 &&
                    foldPath(name) == "ocha/popcap games/plantsvszombies/popcapgame1.exe")
                    generatedGame = path;
                files[i] = fd + 1;
                return i + 1;
            }
        return ~0u;
    }

    void returnStdcall(State &s, Call c, Word sp, Word ret, Word value) {
        s.gregs[0] = value;
        s.rip = ret;
        s.callret_sp += 16; // the native stdcall return replaces one guest RET
        s.gregs[4] = sp + 4 * (1 + argumentCount[c]);
        if (!valid(ret, 1))
            error = true;
    }

    // Thousands of these calls can occur in one pool frame. Keep their stack
    // frame small and validate each stdcall argument block only once.
    void service(State &s, Call c) override {
        ++transfers;
        if (c != TlsGetValue && c != GetLastError && c != SetLastError &&
            c != D3DDevSetRenderState && c != D3DDevSetTexture && c != D3DDevSetTextureStageState)
            return serviceGeneral(s, c);

        const Word sp = s.gregs[4];
        const auto *args = static_cast<const uint8_t *>(address(sp, 4 * (1 + argumentCount[c])));
        if (!args)
            return;
        auto arg = [args](Word i) {
            Word value;
            std::memcpy(&value, args + 4 * i, 4);
            return value;
        };
        Word result = 0;
        if (c == TlsGetValue) {
            const Word i = arg(1);
            const bool allocated = i < tls.size() && tls[i];
            write(teb + 0x34, allocated ? 0 : 87);
            if (allocated)
                result = read(teb + 0xe10 + 4 * i);
        } else if (c == GetLastError) {
            result = read(teb + 0x34);
        } else if (c == SetLastError) {
            write(teb + 0x34, arg(1));
        } else if (c == D3DDevSetRenderState) {
            if (arg(2) < std::size(d3d.rs))
                d3d.rs[arg(2)] = arg(3);
        } else if (arg(2) < std::size(d3d.boundTex)) {
            if (c == D3DDevSetTexture) {
                d3d.boundTex[arg(2)] = arg(3);
            } else {
                auto &stage = d3d.tss[arg(2)];
                if (arg(3) < std::size(stage))
                    stage[arg(3)] = arg(4);
                if (arg(3) == 12) // D3DTSS_ADDRESS sets both U and V
                    stage[13] = stage[14] = arg(4);
            }
        }
        returnStdcall(s, c, sp, arg(0), result);
    }

    [[gnu::noinline]] void serviceGeneral(State &s, Call c) {
        const Word sp = s.gregs[4];
        auto a = [&](Word i) { return read(sp + 4 * i); };
        auto finish = [&](Word value) { returnStdcall(s, c, sp, a(0), value); };
        if (c >= StringAConstruct && c < Release) {
            auto op = StringOp((c - StringAConstruct) % stringCount);
            return finish(c >= StringWConstruct ? string90<char16_t>(*this, op, s.gregs[1], a)
                                                : string90<char>(*this, op, s.gregs[1], a));
        }
        switch (c) {
#include "offline.inc"
#include "ole.inc"
        case DllReturn:
            if (!s.gregs[0]) {
                failure = "Game module initialization failed";
                error = true;
                return;
            }
            if (moduleIndex < gameModules.size())
                return startModule(s);
            s.rip = a(0);
            s.gregs[4] += 4;
            return;
#include "threads.inc"
#include "audio.inc"
#include "drawing.inc"
#include "crt.inc"
#include "files.inc"
#include "window.inc"
#include "resource_calls.inc"
#include "system.inc"
        case EnumSystemLocalesA: {
            // The game requests US English even with a Simplified Chinese host.
            if (localeIndex && (!s.gregs[0] || localeIndex == 2)) {
                localeIndex = 0;
                return finish(1);
            }
            Word fn = a(1);
            if (fn < base || fn >= gates || !valid(sp - 8, 8))
                return finish(0);
            std::memcpy(address(teb + 0x3100, 9), localeIndex ? "00000409" : "00000804", 9);
            write(sp - 4, teb + 0x3100);
            write(sp - 8, gate(c));
            s.gregs[4] = sp - 8;
            s.callret_sp -= 16;
            std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
            ++localeIndex;
            s.rip = fn;
            return;
        }
        case IsValidLocale:
            return finish(a(1) == 0x804 || a(1) == 0x409);
        case GetLocaleInfoW:
        case GetLocaleInfoA: {
            bool en = a(1) == 0x409;
            if (!en && a(1) != 0x804 && a(1) != 0x400 && a(1) != 0x800 && a(1) != 0)
                return finish(0);
            const char *str = nullptr;
            Word type = a(2) & 0xffff;
            switch (type) {
            case 1:
            case 9:
                str = en ? "0409" : "0804";
                break;
            case 2:
                str = en ? "English (United States)" : "Chinese (Simplified, China)";
                break;
            case 3:
                str = en ? "ENU" : "CHS";
                break;
            case 5:
            case 10:
                str = en ? "1" : "86";
                break;
            case 6:
            case 0x1002:
                str = en ? "United States" : "China";
                break;
            case 7:
                str = en ? "USA" : "CHN";
                break;
            case 11:
                str = en ? "437" : "936";
                break;
            case 0x1004:
                str = en ? "1252" : "936";
                break;
            case 0x0c:
            case 0x0f:
                str = ",";
                break;
            case 0x0d:
                str = "0";
                break;
            case 0x0e:
                str = ".";
                break;
            case 0x59:
                str = en ? "en" : "zh";
                break;
            case 0x5a:
                str = en ? "US" : "CN";
                break;
            case 0x5c:
                str = en ? "en-US" : "zh-CN";
                break;
            case 0x1001:
                str = en ? "English" : "Chinese";
                break;
            default:
                write(teb + 0x34, 1004);
                return finish(0);
            }
            bool wide = c == GetLocaleInfoW, numeric = a(2) & 0x20000000;
            Word stride = wide ? 2 : 1, count = numeric ? 4 / stride : std::strlen(str) + 1;
            if (!a(4))
                return finish(count);
            if (a(4) < count) {
                write(teb + 0x34, 122);
                return finish(0);
            }
            if (numeric)
                write(a(3), std::strtoul(str, nullptr, (type == 1 || type == 9) ? 16 : 10));
            else if (auto p = static_cast<unsigned char *>(address(a(3), stride * count))) {
                std::memset(p, 0, stride * count);
                for (Word i = 0; i < count; ++i)
                    p[i * stride] = str[i];
            }
            return finish(count);
        }
        case GetStringTypeW:
        case LCMapStringW: {
            bool types = c == GetStringTypeW;
            Word flags = a(types ? 1 : 2), src = a(types ? 2 : 3), count = a(types ? 3 : 4),
                 out = a(types ? 4 : 5);
            if (!src || !count || (types ? flags != 1 : flags != 0x100 && flags != 0x200)) {
                write(teb + 0x34, 87);
                return finish(0);
            }
            if (count == ~0u) {
                count = 0;
                uint16_t ch;
                do {
                    auto ptr = address(src + count * 2, 2);
                    if (!ptr)
                        return;
                    std::memcpy(&ch, ptr, 2);
                    ++count;
                } while (ch);
            }
            auto in = static_cast<const unsigned char *>(address(src, size_t(count) * 2));
            if (!in)
                return;
            if (!types && !a(6))
                return finish(count);
            if (!types && a(6) < count) {
                write(teb + 0x34, 122);
                return finish(0);
            }
            auto dst = static_cast<unsigned char *>(address(out, size_t(count) * 2));
            if (!dst)
                return;
            for (Word i = 0; i < count; ++i) {
                uint16_t ch, value;
                std::memcpy(&ch, in + i * 2, 2);
                if (types) {
                    value = (u_isupper(ch) ? 1 : 0) | (u_islower(ch) ? 2 : 0) | (u_isdigit(ch) ? 4 : 0) |
                            (u_isspace(ch) ? 8 : 0) | (u_ispunct(ch) ? 16 : 0) | (u_iscntrl(ch) ? 32 : 0) |
                            (u_isblank(ch) ? 64 : 0) | (u_isxdigit(ch) ? 128 : 0) |
                            (u_isalpha(ch) ? 256 : 0) | (u_isdefined(ch) ? 512 : 0);
                } else
                    value = flags == 0x100 ? u_tolower(ch) : u_toupper(ch);
                std::memcpy(dst + i * 2, &value, 2);
            }
            return finish(types ? 1 : count);
        }
        case memset:
        case memcpy:
        case memmove:
        case memcmp: {
            if (!a(3))
                return finish(c == memcmp ? 0 : a(1));
            void *dst = address(a(1), a(3));
            if (!dst)
                return;
            if (c == memset)
                std::memset(dst, a(2), a(3));
            else {
                auto src = address(a(2), a(3));
                if (!src)
                    return;
                if (c == memcmp)
                    return finish(std::memcmp(dst, src, a(3)));
                std::memmove(dst, src, a(3));
            }
            return finish(a(1));
        }
        case strlen:
            return finish(std::strlen(text(a(1))));
        case strcmp:
            return finish(std::strcmp(text(a(1)), text(a(2))));
        case strncmp:
            return finish(std::strncmp(text(a(1)), text(a(2)), a(3)));
        case _stricmp:
            return finish(strcasecmp(text(a(1)), text(a(2))));
        case toupper:
            return finish(a(1) < 128 ? std::toupper(int(a(1))) : a(1));
        case tolower:
            return finish(a(1) < 128 ? std::tolower(int(a(1))) : a(1));
        case WideCharToMultiByte:
            return finish(convert(true, a(1), a(3), a(4), a(5), a(6), a(7), a(8)));
        case MultiByteToWideChar:
            return finish(convert(false, a(1), a(3), a(4), a(5), a(6), 0, 0));
        case _onexit:
            if (!valid(a(1), 1))
                return finish(0);
            exitHandlers.push_back(a(1));
            return finish(a(1));
        case _cexit:
            if (exitHandlers.empty())
                return finish(0);
            if (!valid(sp - 4, 4)) {
                error = true;
                return;
            }
            write(sp - 4, gate(c));
            s.gregs[4] = sp - 4;
            s.callret_sp -= 16;
            std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
            s.rip = exitHandlers.back();
            exitHandlers.pop_back();
            return;
        case _exit:
            exitCode = a(1);
            ended = true;
            return;
        case malloc:
            return finish(heapAlloc(a(1), false));
        case free:
            if (a(1) && owns(a(1), heapHandle))
                heapFree(a(1));
            return finish(0);
        case calloc:
            return finish(a(1) && a(2) > UINT32_MAX / a(1) ? 0 : heapAlloc(a(1) * a(2), true));
        case _controlfp_s: {
            // Translate the 32-bit CRT precision, rounding and exception mask to x87 FCW.
            constexpr Word flags[] = {0x10, 0x80000, 8, 4, 2, 1};
            Word mode = ((s.FCW >> 2) & 0x300) | ((s.FCW & 0x1000) << 6);
            if (!(s.FCW & 0x300))
                mode |= 0x20000;
            else if ((s.FCW & 0x300) == 0x200)
                mode |= 0x10000;
            for (Word i = 0; i < 6; ++i)
                if (s.FCW & (1u << i))
                    mode |= flags[i];
            Word mask = a(3) & 0x7031f;
            Word next = (mode & ~mask) | (a(2) & mask);
            if ((next & 0x30000) == 0x30000)
                return finish(22);
            Word cw = (s.FCW & 0xe0c0) | ((next & 0x300) << 2) | ((next & 0x40000) >> 6);
            cw |= next & 0x20000 ? 0 : next & 0x10000 ? 0x200 : 0x300;
            for (Word i = 0; i < 6; ++i)
                if (next & flags[i])
                    cw |= 1u << i;
            s.FCW = cw;
            if (a(1))
                write(a(1), next);
            return finish(0);
        }
        case __getmainargs:
            write(a(1), 1);
            write(a(2), teb + 0x3040);
            write(a(3), teb + 0x3048);
            write(teb + 0x3040, teb + 0x2000);
            return finish(0);
        case _ismbblead:
            return finish(a(1) >= 0x81 && a(1) <= 0xfe);
        case GetStdHandle: // The GUI host has no attached console.
            if (a(1) >= Word(-12) && a(1) <= Word(-10))
                return finish(0);
            write(teb + 0x34, 87);
            return finish(~0u);
        case GetFileType:
            if (a(1) >= 1 && a(1) <= 16 && files[a(1) - 1])
                return finish(1);
            write(teb + 0x34, 6);
            return finish(0);
        case SetHandleCount:
            return finish(a(1));
        case GetEnvironmentStringsW:
        case GetEnvironmentStrings:
            // Isolated empty environment, terminated by two NULs.
            return finish(heapAlloc(4, true));
        case FreeEnvironmentStringsA:
        case FreeEnvironmentStringsW:
            return finish(owns(a(1), heapHandle) && heapFree(a(1)));
        case SetUnhandledExceptionFilter: {
            Word old = read(teb + 0x3030);
            write(teb + 0x3030, a(1));
            return finish(old);
        }
        case _encode_pointer:
        case EncodePointer:
            return finish(std::rotl(a(1) ^ cookie, int(cookie & 31)));
        case _decode_pointer:
        case DecodePointer:
            return finish(std::rotr(a(1), int(cookie & 31)) ^ cookie);
        case GetModuleHandleA:
        case GetModuleHandleW:
            if (!a(1))
                return finish(base);
            [[fallthrough]];
        case LoadLibraryA:
        case LoadLibraryW:
            return finish(module(a(1), c == LoadLibraryW || c == GetModuleHandleW));
        case FreeLibrary:
        case GetProcAddress: {
            Word id = a(1) - moduleStart;
            if ((id & 65535) || id >> 16 >= std::size(modules)) {
                write(teb + 0x34, 126);
                return finish(0);
            }
            if (c == FreeLibrary)
                return finish(1);
            if (a(2) > 65535) {
                std::string lib = modules[id >> 16];
                std::string fnName = text(a(2));
                static const char *noD3d7 = std::getenv("OCHA_NO_D3D7");
                if (noD3d7 && *noD3d7 &&
                    (fnName == "DirectDrawCreateEx" || fnName == "Direct3DCreate8")) {
                    write(teb + 0x34, 127);
                    return finish(0);
                }
                auto name = (lib == "gdi42" ? "gdi32" : lib) + "!" + fnName;
                for (Word i = 0; i < std::size(Image::api); ++i)
                    if (name == Image::api[i])
                        return finish(gate(Call(i)));
            }
            write(teb + 0x34, 127);
            return finish(0);
        }
        case HeapCreate:
            if ((a(3) && a(3) < a(2)) || a(2) > (heapSize))
                return finish(0);
            heaps.emplace(nextHeap, a(3));
            return finish(nextHeap++);
        case HeapDestroy: {
            Word id = a(1);
            if (id == heapHandle || !heaps.erase(id))
                return finish(0);
            std::vector<Word> doomed;
            for (const auto &[p, owner] : owners)
                if (owner == id)
                    doomed.push_back(p);
            for (Word p : doomed)
                heapFree(p);
            heapBytes.erase(id);
            return finish(1);
        }
        case GetUserDefaultLCID:
        case GetSystemDefaultLCID:
            return finish(0x804);
        case GetOEMCP:
            return finish(936);
        case IsValidCodePage:
            return finish(a(1) == 936 || a(1) == 65001 || a(1) == 1252);
        case GetCPInfo: {
            Word cp = a(1) <= 3 ? 936 : a(1);
            if (cp != 936 && cp != 65001 && cp != 1252)
                return finish(0);
            void *p = address(a(2), 20);
            if (!p)
                return;
            std::memset(p, 0, 20);
            write(a(2), cp == 936 ? 2 : cp == 65001 ? 4 : 1);
            write(a(2) + 4, cp == 936 ? 0xfe81003f : 0x3f);
            return finish(1);
        }
        case __set_app_type:
            write(teb + 0x3000, a(1));
            return finish(0);
        case __p__fmode:
            return finish(teb + 0x3004);
        case __p__commode:
            return finish(teb + 0x3008);
        case __setusermatherr:
            write(teb + 0x300c, a(1));
            return finish(0);
        case _errno:
            return finish(teb + 0x3010);
        case _configthreadlocale: {
            Word old = read(teb + 0x3014);
            if (a(1) == 1 || a(1) == 2)
                write(teb + 0x3014, a(1));
            else if (a(1))
                return finish(~0u);
            return finish(old ? old : 2);
        }
        case _initterm_e:
        case _initterm: {
            if (!nextCtor) {
                nextCtor = a(1);
                endCtor = a(2);
                if (endCtor < nextCtor || (endCtor - nextCtor) % 4 || !valid(nextCtor, endCtor - nextCtor)) {
                    error = true;
                    return;
                }
            } else if (c == _initterm_e && s.gregs[0]) {
                nextCtor = 0;
                return finish(s.gregs[0]);
            }
            while (nextCtor < endCtor) {
                Word fn = read(nextCtor);
                nextCtor += 4;
                if (!fn)
                    continue;
                if (fn < base || fn >= gates || !valid(sp - 4, 4)) {
                    error = true;
                    return;
                }
                // Return here after invoking each guest initializer in table order.
                write(sp - 4, gate(c));
                s.gregs[4] = sp - 4;
                s.callret_sp -= 16;
                std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
                s.rip = fn;
                return;
            }
            nextCtor = 0;
            return finish(0);
        }
        case GetVersion:
            return finish(6u | (1u << 8) | (7601u << 16));
        case GetVersionExA:
        case GetVersionExW: {
            Word p = a(1), n = read(p), min = c == GetVersionExA ? 148 : 276;
            if (n != min && n != min + 8)
                return finish(0);
            auto buf = address(p, n);
            if (!buf)
                return;
            std::memset(buf, 0, n);
            write(p, n);
            write(p + 4, 6);
            write(p + 8, 1);
            write(p + 12, 7601);
            write(p + 16, 2);
            if (n > min) {
                write(p + min, 1);
                write(p + min + 4, 0x10000);
            }
            return finish(1);
        }
        case TlsAlloc:
            for (Word i = 0; i < tls.size(); ++i)
                if (!tls[i]) {
                    tls[i] = true;
                    write(teb + 0xe10 + 4 * i, 0);
                    return finish(i);
                }
            return finish(~0u);
        case TlsFree:
        case TlsSetValue: {
            Word i = a(1);
            if (i >= tls.size() || !tls[i]) {
                write(teb + 0x34, 87);
                return finish(0);
            }
            if (c == TlsSetValue)
                write(teb + 0xe10 + 4 * i, a(2));
            else
                tls[i] = false;
            return finish(1);
        }
        case InitializeCriticalSection:
        case InitializeCriticalSectionAndSpinCount:
        case EnterCriticalSection:
        case LeaveCriticalSection:
        case DeleteCriticalSection: {
            Word p = a(1);
            auto buf = address(p, 24);
            if (!buf)
                return;
            if (c == EnterCriticalSection || c == LeaveCriticalSection) {
                Word count = read(p + 8) + (c == EnterCriticalSection ? 1 : -1);
                if (count == ~0u) {
                    error = true;
                    return;
                }
                write(p + 4, count - 1);
                write(p + 8, count);
                write(p + 12, count ? threadId() : 0);
            } else {
                std::memset(buf, 0, 24);
                write(p + 4, ~0u);
                if (c == InitializeCriticalSectionAndSpinCount)
                    write(p + 20, a(2));
            }
            return finish(1);
        }
        case GetProcessHeap:
            return finish(heapHandle);
        case HeapAlloc:
            return finish(heapAlloc(a(3), a(2) & 8, a(1)));
        case HeapFree:
            return finish(owns(a(3), a(1)) && heapFree(a(3)));
        case HeapSize:
            return finish(owns(a(3), a(1)) ? used.at(a(3)) : ~0u);
        case HeapReAlloc: {
            Word old = a(3);
            if (!owns(old, a(1)))
                return finish(0);
            if (a(2) & 16)
                return finish(used.at(old) >= a(4) ? old : 0);
            Word p = heapAlloc(a(4), a(2) & 8, a(1));
            if (p) {
                Word n = std::min(a(4), used.at(old));
                std::memcpy(address(p, n), address(old, n), n);
                heapFree(old);
            }
            return finish(p);
        }
        case InterlockedIncrement:
        case InterlockedDecrement:
        case InterlockedCompareExchange:
        case InterlockedExchange: {
            auto p = static_cast<Word *>(address(a(1), 4));
            if (!p || a(1) % 4) {
                error = true;
                return;
            }
            if (c == InterlockedIncrement)
                return finish(__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST));
            if (c == InterlockedDecrement)
                return finish(__atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST));
            if (c == InterlockedExchange)
                return finish(__atomic_exchange_n(p, a(2), __ATOMIC_SEQ_CST));
            Word expected = a(3);
            __atomic_compare_exchange_n(p, &expected, a(2), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            return finish(expected);
        }
        case GetCommandLineA:
        case GetCommandLineW:
        case GetModuleFileNameA:
        case GetModuleFileNameW: {
            bool command = c == GetCommandLineA || c == GetCommandLineW;
            bool wide = c == GetCommandLineW || c == GetModuleFileNameW;
            if (!command && (a(1) && a(1) != base))
                return finish(0);
            const char *path = command ? commandLine.c_str() : moduleName.c_str();
            Word n = std::strlen(path), dst = command ? teb + (wide ? 0x2400 : 0x2000) : a(2);
            Word count = command ? n + 1 : std::min(n + 1, a(3));
            auto p = static_cast<unsigned char *>(address(dst, count * (wide ? 2 : 1)));
            if (!p || !count)
                return finish(0);
            std::memset(p, 0, count * (wide ? 2 : 1));
            for (Word i = 0; i + 1 < count; ++i)
                p[i * (wide ? 2 : 1)] = path[i];
            return finish(command ? dst : std::min(n, count));
        }
        case GetSystemTimeAsFileTime: {
            using namespace std::chrono;
            uint64_t value = duration_cast<duration<int64_t, std::ratio<1, 10000000>>>(
                                 system_clock::now().time_since_epoch())
                                 .count() +
                             116444736000000000ull;
            if (auto dst = address(a(1), 8))
                std::memcpy(dst, &value, 8);
            return finish(0);
        }
        case GetCurrentProcessId:
            return finish(owned ? getpid() : 0x30000u);
        case GetCurrentThreadId:
            return finish(threadId());
        case GetCurrentProcess:
            return finish(~0u);
        case GetCurrentThread:
            return finish(~1u);
        case GetStartupInfoA:
        case GetStartupInfoW:
            if (auto p = address(a(1), 68)) {
                std::memset(p, 0, 68);
                write(a(1), 68);
                write(a(1) + 24, width);
                write(a(1) + 28, height);
                write(a(1) + 44, 1);
                write(a(1) + 48, 1);
            }
            return finish(0);

        case ExitProcess:
            exitCode = a(1);
            ended = true;
            return;

        case GetACP:
            return finish(936);
        case GetTickCount:
            return finish(now());
        case QueryPerformanceCounter:
        case QueryPerformanceFrequency: {
            uint64_t value = c == QueryPerformanceCounter ? micros() : 1000000;
            if (auto p = address(a(1), 8))
                std::memcpy(p, &value, 8);
            return finish(1);
        }
        case lstrlenA:
            return finish(std::strlen(text(a(1))));
        case GetFileAttributesA: {
            std::string name = relative(text(a(1)));
            struct stat st{};
            if (name.empty() ||
                (stat(resolve(save, name).c_str(), &st) && stat(resolve(data, name).c_str(), &st)))
                return finish(~0u);
            return finish(S_ISDIR(st.st_mode)                ? 16
                          : attributes.count(foldPath(name)) ? attributes[foldPath(name)]
                                                             : 128);
        }
        case CreateFileA:
            return finish(file(text(a(1)), a(2), a(5)));
        case CloseHandle:
        case ReadFile:
        case WriteFile: {
            if (c == CloseHandle && objects.count(a(1))) {
                releaseObject(a(1));
                return finish(1);
            }
            if (!a(1) || a(1) > 16 || !files[a(1) - 1])
                return finish(0);
            int &id = files[a(1) - 1];
            if (c == CloseHandle) {
                close(id - 1);
                id = 0;
                return finish(1);
            }
            void *p = address(a(2), a(3));
            if (!p || a(5))
                return finish(0);
            auto n = c == ReadFile ? ::read(id - 1, p, a(3)) : ::write(id - 1, p, a(3));
            if (a(4))
                write(a(4), n < 0 ? 0 : n);
            return finish(n >= 0);
        }
        case SetTimer:
            timer = a(2);
            interval = a(3);
            due = now() + interval;
            return finish(timer);
        case PostQuitMessage:
            quit = true;
            return finish(0);
        case GetMessageA: {
            if (quit)
                return finish(0);
            if (messages.empty() && interval && int32_t(now() - due) >= 0) {
                messages.push_back({275, timer, 0});
                due = now() + interval;
            }
            auto &queue = current ? threadMessages[current] : messages;
            if (queue.empty()) {
                schedule(s);
                return;
            }
            auto m = queue.front();
            queue.pop_front();
            if (m.type == 18)
                return finish(0);
            Word msg[] = {m.hwnd, m.type, m.key, m.point, now(), x, y};
            if (auto p = address(a(1), sizeof msg))
                std::memcpy(p, msg, sizeof msg);
            return finish(1);
        }
        case DispatchMessageA: {
            // Tail-call the guest WNDPROC. Its stdcall return cleans the
            // four callback arguments and resumes at the original return PC.
            auto window = windows.find(read(a(1)));
            if (window == windows.end())
                return finish(0);
            auto callback = window->second.procedure;
            if (!valid(callback, 1) || !valid(sp - 12, 20)) {
                error = true;
                return;
            }
            Word msg = a(1), ret = a(0);
            write(sp - 12, ret);
            for (Word i = 0; i < 4; ++i)
                write(sp - 8 + i * 4, read(msg + i * 4));
            s.gregs[4] = sp - 12;
            s.rip = callback;
            return;
        }
        case wsprintfA: {
            std::string out;
            Word index = 3;
            for (const char *f = text(a(2)); *f && out.size() < 1024; ++f) {
                if (*f != '%')
                    out.push_back(*f);
                else if (*++f == 'd')
                    out += std::to_string(int32_t(a(index++)));
                else if (*f == 'u')
                    out += std::to_string(a(index++));
                else if (*f == '%')
                    out.push_back('%');
                else {
                    error = true;
                    return;
                }
            }
            if (auto p = address(a(1), out.size() + 1))
                std::memcpy(p, out.c_str(), out.size() + 1);
            return finish(out.size());
        }
        case GetCursorPos:
            write(a(1), x);
            write(a(1) + 4, y);
            return finish(1);
        case GetAsyncKeyState:
            return finish(a(1) == 1 && down ? 0x8000 : 0);
        case DirectDrawCreate:
            write(a(2), dd);
            return finish(0);
        case SetCooperativeLevel:
            return finish((a(1) == dd || a(1) == dd7) ? 0 : 0x80070057);
        case SetDisplayMode:
            return finish(a(2) == width && a(3) == height && a(4) == 32 ? 0 : 0x80070057);
#include "d3d.inc"
#include "directdraw.inc"
        default:
            error = true;
        }
    }
};
} // namespace pvzfex
