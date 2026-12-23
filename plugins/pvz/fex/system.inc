case timeGetTime:
return finish(now());
case timeBeginPeriod:
case timeEndPeriod: {
    Word period = a(1);
    if (!period || period > 1000)
        return finish(97);
    if (c == timeBeginPeriod)
        ++periods[period];
    else if (auto it = periods.find(period); it != periods.end()) {
        if (!--it->second)
            periods.erase(it);
    } else
        return finish(97);
    return finish(0);
}
// The host has no guest mixer devices. Return the documented device/handle errors.
case mixerOpen:
case mixerGetDevCapsA:
return finish(2);
case mixerClose:
case mixerGetLineInfoA:
case mixerGetLineControlsA:
case mixerGetControlDetailsA:
case mixerSetControlDetails:
return finish(5);
case UuidCreate: {
    auto p = static_cast<unsigned char *>(address(a(1), 16));
    if (!p)
        return;
    for (Word i = 0; i < 16; i += 4)
        write(a(1) + i, arc4random());
    p[7] = (p[7] & 15) | 64;
    p[8] = (p[8] & 63) | 128;
    return finish(0);
}
case _getcwd:
case _wgetcwd:
case GetCurrentDirectoryA:
case GetCurrentDirectoryW:
case GetSystemWindowsDirectoryA:
case GetWindowsDirectoryA:
case GetSystemDirectoryA:
case GetFullPathNameA:
case GetFullPathNameW: {
    bool crt = c == _getcwd || c == _wgetcwd;
    bool cwd = c == GetCurrentDirectoryA || c == GetCurrentDirectoryW;
    bool full = c == GetFullPathNameA || c == GetFullPathNameW;
    bool wide = c == _wgetcwd || c == GetCurrentDirectoryW || c == GetFullPathNameW;
    Word dst = full ? a(3) : cwd ? a(2) : a(1), cap = cwd ? a(1) : a(2), stride = wide ? 2 : 1;
    std::string path = "C:\\";
    if (c == GetWindowsDirectoryA || c == GetSystemWindowsDirectoryA)
        path += "Windows";
    else if (c == GetSystemDirectoryA)
        path += "Windows\\System32";
    else if (full) {
        std::string src = wide ? ascii16(a(1)) : text(a(1));
        if (src.starts_with(".\\") || src.starts_with("./"))
            src.erase(0, 2);
        if (src != ".")
            path += relative(src);
        std::replace(path.begin(), path.end(), '/', '\\');
    }
    Word len = path.size();
    if (crt && !dst) {
        cap = std::max(cap, len + 1);
        if (cap > 65536)
            return finish(0);
        dst = heapAlloc(cap * stride, false);
    }
    if (cap <= len)
        return finish(crt ? 0 : len + 1);
    auto p = static_cast<unsigned char *>(address(dst, (len + 1) * stride));
    if (!p)
        return;
    std::memset(p, 0, (len + 1) * stride);
    for (Word i = 0; i < len; ++i)
        p[i * stride] = path[i];
    if (full && a(4))
        write(a(4), dst + stride * (path.rfind('\\') + 1));
    return finish(crt ? dst : len);
}
case SetCurrentDirectoryA:
case _chdir: {
    auto str = std::string(text(a(1)));
    bool ok = str == "." || str == "C:\\" || str == "C:/" || str == ".\\";
    if (!ok)
        write(teb + 0x34, 3);
    return finish(c == _chdir ? (ok ? 0 : ~0u) : Word(ok));
}
case getenv: {
    auto i = environment.find(foldPath(text(a(1))));
    if (i == environment.end())
        return finish(0);
    Word n = i->second.size() + 1;
    Word dst = heapAlloc(n, false);
    if (dst)
        std::memcpy(address(dst, n), i->second.c_str(), n);
    return finish(dst);
}
case _time64: {
    int64_t t = std::time(nullptr);
    if (a(1))
        if (auto p = address(a(1), 8))
            std::memcpy(p, &t, 8);
    s.gregs[2] = Word(uint64_t(t) >> 32);
    return finish(Word(t));
}
case srand:
seed = a(1);
return finish(0);
case rand:
seed = seed * 214013 + 2531011;
return finish((seed >> 16) & 32767);
case abs:
case labs:
return finish(int32_t(a(1)) < 0 ? 0u - a(1) : a(1));
case atoi:
return finish(std::atoi(text(a(1))));
case _lock:
case _unlock: {
    auto &depth = crtLocks[a(1)];
    if (c == _lock)
        ++depth;
    else if (depth)
        --depth;
    else
        error = true;
    return finish(0);
}
case GetLocalTime:
case FileTimeToSystemTime: {
    using namespace std::chrono;
    int64_t ms = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    if (c == FileTimeToSystemTime) {
        auto p = address(a(1), 8);
        if (!p)
            return;
        uint64_t ticks;
        std::memcpy(&ticks, p, 8);
        ms = int64_t(ticks / 10000) - 11644473600000ll;
    }
    auto sec = std::time_t(ms / 1000);
    auto t = c == GetLocalTime ? std::localtime(&sec) : std::gmtime(&sec);
    if (!t)
        return finish(0);
    Word dst = c == GetLocalTime ? a(1) : a(2);
    write(dst, t->tm_year + 1900 + ((1 + t->tm_mon) << 16));
    write(dst + 4, t->tm_wday | (t->tm_mday << 16));
    write(dst + 8, t->tm_hour | (t->tm_min << 16));
    write(dst + 12, t->tm_sec | ((ms % 1000 + 1000) % 1000 << 16));
    return finish(1);
}
case GetTimeZoneInformation: {
    auto out = address(a(1), 172);
    if (!out)
        return;
    std::memset(out, 0, 172);
    auto sec = std::time(nullptr);
    auto utc = *std::gmtime(&sec);
    utc.tm_isdst = -1;
    write(a(1), Word((std::mktime(&utc) - sec) / 60));
    return finish(0);
}
case IsDebuggerPresent:
return finish(0); // no guest debugger
case SetErrorMode: {
    auto old = errorMode;
    errorMode = a(1);
    return finish(old);
}
case MulDiv: {
    int64_t d = int32_t(a(3));
    if (!d)
        return finish(~0u);
    int64_t n = int64_t(int32_t(a(1))) * int32_t(a(2));
    auto value = (n + (n < 0 ? -1 : 1) * std::abs(d) / 2) / d;
    return finish(value < INT32_MIN || value > INT32_MAX ? ~0u : Word(value));
}
case GetThreadPriority:
return finish(priority);
case SetThreadPriority:
priority = a(2);
return finish(1);
case GetFileSize:
case SetFilePointer:
case FlushFileBuffers:
case SetEndOfFile: {
    if (!a(1) || a(1) > 16 || !files[a(1) - 1]) {
        write(teb + 0x34, 6);
        return finish(c == GetFileSize || c == SetFilePointer ? ~0u : 0);
    }
    int fd = files[a(1) - 1] - 1;
    if (c == FlushFileBuffers)
        return finish(fsync(fd) == 0);
    if (c == SetEndOfFile)
        return finish(ftruncate(fd, lseek(fd, 0, SEEK_CUR)) == 0);
    if (c == GetFileSize) {
        struct stat st{};
        if (fstat(fd, &st))
            return finish(~0u);
        if (a(2))
            write(a(2), uint64_t(st.st_size) >> 32);
        return finish(st.st_size);
    }
    int64_t offset = a(3) ? int64_t((uint64_t(read(a(3))) << 32) | a(2)) : int32_t(a(2));
    int64_t pos = lseek(fd, offset, int(a(4)));
    if (a(3))
        write(a(3), uint64_t(pos) >> 32);
    return finish(pos);
}
case OpenFileMappingA:
case CreateFileMappingA:
case CreateMutexA:
case CreateEventA:
case OpenEventA: {
    bool opening = c == OpenFileMappingA || c == OpenEventA;
    Word key = a(c == CreateFileMappingA ? 6 : c == CreateEventA ? 4 : 3);
    std::string name = key ? text(key) : "";
    Word type = c == CreateMutexA ? 1 : c == CreateEventA || c == OpenEventA ? 2 : 3;
    if (!name.empty())
        for (auto &[id, v] : objects)
            if (v.name == name) {
                if (type != v.type) {
                    write(teb + 0x34, 6);
                    return finish(0);
                }
                ++v.refs;
                write(teb + 0x34, opening ? 0 : 183);
                return finish(id);
            }
    if (opening) {
        write(teb + 0x34, 2);
        return finish(0);
    }
    Object v{type, name};
    if (type == 3) {
        v.size = a(5);
        if (a(4))
            return finish(0);
        int fd = -1;
        if (a(1) != ~0u) {
            if (!a(1) || a(1) > 16 || !files[a(1) - 1])
                return finish(0);
            fd = files[a(1) - 1] - 1;
            struct stat st{};
            if (fstat(fd, &st) || st.st_size < 0 || uint64_t(st.st_size) > heapSize)
                return finish(0);
            if (!v.size)
                v.size = Word(st.st_size);
        }
        if (!v.size || !(v.ptr = heapAlloc(v.size, true))) {
            write(teb + 0x34, 8);
            return finish(0);
        }
        if (fd >= 0) {
            auto saved = lseek(fd, 0, SEEK_CUR);
            lseek(fd, 0, SEEK_SET);
            for (Word pos = 0; pos < v.size;) {
                auto n = ::read(fd, address(v.ptr + pos, v.size - pos), v.size - pos);
                if (n <= 0)
                    break;
                pos += Word(n);
            }
            lseek(fd, saved, SEEK_SET);
        }
    }
    if (type == 2) {
        v.signal = a(3) != 0;
        v.manual = a(2) != 0;
    }
    objects.emplace(nextObject, v);
    write(teb + 0x34, 0);
    return finish(nextObject++);
}
case MapViewOfFile:
case ResetEvent:
case SetEvent: {
    auto it = objects.find(a(1));
    if (it == objects.end()) {
        write(teb + 0x34, 6);
        return finish(0);
    }
    auto &v = it->second;
    if (c == MapViewOfFile) {
        if (v.type != 3 || a(3) || a(4) >= v.size || a(5) > v.size - a(4))
            return finish(0);
        Word ptr = v.ptr + a(4);
        views.emplace(ptr, it->first);
        ++v.refs;
        return finish(ptr);
    }
    if (v.type != 2)
        return finish(0);
    v.signal = c == SetEvent;
    return finish(1);
}
case UnmapViewOfFile: {
    auto i = views.find(a(1));
    if (i == views.end())
        return finish(0);
    releaseObject(i->second);
    views.erase(i);
    return finish(1);
}

case IsBadWritePtr:
return finish(a(2) && (!valid(a(1), a(2)) || (a(1) < gates + 0xa000 && a(1) + a(2) > gates)));
case GlobalAlloc:
return finish(heapAlloc(a(2), a(1) & 64));
case GlobalLock:
return finish(used.count(a(1)) ? a(1) : 0);
case GlobalUnlock:
write(teb + 0x34, used.count(a(1)) ? 0 : 6);
return finish(0);
case GlobalFree:
case LocalFree:
return finish(heapFree(a(1)) ? 0 : a(1));
case GetFileTime: {
    struct stat info{};
    if (!a(1) || a(1) > 16 || !files[a(1) - 1] || fstat(files[a(1) - 1] - 1, &info))
        return finish(0);
    for (unsigned j = 2; j <= 4; ++j)
        if (a(j)) {
            uint64_t time =
                uint64_t(j == 3 ? info.st_atime : info.st_mtime) * 10000000 + 116444736000000000ull;
            if (auto p = address(a(j), 8))
                std::memcpy(p, &time, 8);
        }
    return finish(1);
}
case GetVolumeInformationA: {
    if (a(2) && a(3))
        if (auto p = address(a(2), 1))
            std::memset(p, 0, 1);
    if (a(4))
        write(a(4), 1);
    if (a(5))
        write(a(5), 255);
    if (a(6))
        write(a(6), 6);
    if (a(7) && a(8) >= 5)
        if (auto p = address(a(7), 5))
            std::memcpy(p, "OCHA", 5);
    return finish(1);
}
case CoInitialize:
return finish(comDepth++ ? 1 : 0);
case CoUninitialize:
if (comDepth)
    --comDepth;
return finish(0);
case CoCreateInstance:
if (a(5))
    write(a(5), 0);
return finish(0x80040154);
case CoInitializeSecurity:
return finish(comDepth ? 0x80004001 : 0x800401f0);
case RegOpenKeyExA:
case RegOpenKeyA:
case RegCreateKeyExA: {
    bool create = c == RegCreateKeyExA;
    auto parent = registryHandles.find(a(1));
    if (parent == registryHandles.end() && a(1) < 0x80000000)
        return finish(6);
    auto path = parent != registryHandles.end() ? parent->second : std::to_string(a(1));
    if (a(2))
        path += "/" + foldPath(text(a(2)));
    bool existed = registry.count(path);
    if (!existed && !create)
        return finish(2);
    registry.try_emplace(path);
    if (create && a(9))
        write(a(9), existed ? 2 : 1);
    write(a(create ? 8 : c == RegOpenKeyExA ? 5 : 3), nextObject);
    registryHandles.emplace(nextObject++, path);
    return finish(0);
}
case RegCloseKey:
return finish(registryHandles.erase(a(1)) ? 0 : 6);
case RegQueryValueExA:
case RegSetValueExA:
case RegDeleteValueA: {
    auto it = registryHandles.find(a(1));
    if (it == registryHandles.end())
        return finish(6);
    auto &values = registry[it->second];
    auto key = a(2) ? foldPath(text(a(2))) : "";
    if (c == RegDeleteValueA)
        return finish(values.erase(key) ? 0 : 2);
    if (c == RegSetValueExA) {
        if (a(6) > 65536)
            return finish(87);
        auto &v = values[key];
        v.first = a(4);
        v.second.resize(a(6));
        if (a(6))
            if (auto p = address(a(5), a(6)))
                std::memcpy(v.second.data(), p, a(6));
        return finish(0);
    }
    if (!values.count(key))
        return finish(2);
    auto &v = values[key];
    if (a(4))
        write(a(4), v.first);
    if (a(6)) {
        Word cap = read(a(6));
        write(a(6), v.second.size());
        if (a(5)) {
            if (cap < v.second.size())
                return finish(234);
            if (auto p = address(a(5), v.second.size()))
                std::memcpy(p, v.second.data(), v.second.size());
        }
    }
    return finish(0);
}
case SetEnvironmentVariableA:
case GetEnvironmentVariableA: {
    std::string name = foldPath(text(a(1)));
    if (c == SetEnvironmentVariableA) {
        if (a(2))
            environment[name] = text(a(2));
        else
            environment.erase(name);
        return finish(1);
    }
    auto it = environment.find(name);
    if (it == environment.end()) {
        write(teb + 0x34, 203);
        return finish(0);
    }
    auto &value = it->second;
    if (a(3) <= value.size())
        return finish(value.size() + 1);
    if (auto ptr = address(a(2), value.size() + 1))
        std::memcpy(ptr, value.c_str(), value.size() + 1);
    return finish(value.size());
}
case SHGetFolderPathA:
case SHGetFolderPathW: {
    Word stride = c == SHGetFolderPathW ? 2 : 1;
    constexpr char path[] = "C:\\Ocha";
    std::error_code ec;
    auto target = resolve(save, "Ocha");
    if (target.empty())
        return finish(0x80070005);
    std::filesystem::create_directory(target, ec);
    if (ec)
        return finish(0x80070005);
    auto p = static_cast<unsigned char *>(address(a(5), sizeof(path) * stride));
    if (!p)
        return;
    std::memset(p, 0, sizeof(path) * stride);
    for (unsigned j = 0; j < sizeof(path); ++j)
        p[j * stride] = path[j];
    return finish(0);
}
case GetAdaptersInfo:
case GetAdaptersAddresses:
case GetIfTable:
// No guest networking. Don't expose any host adapters.
if (c == GetIfTable) {
    if (!a(1) || read(a(2)) < 4) {
        write(a(2), 4);
        return finish(122);
    }
    write(a(1), 0);
    return finish(0);
}
return finish(232);
case WSAStartup: {
    auto p = static_cast<unsigned char *>(address(a(2), 400));
    if (!p)
        return;
    std::memset(p, 0, 400);
    write(a(2), std::min(a(1), 0x202u) | (0x202u << 16));
    std::memcpy(p + 4, "Ocha offline", 13);
    std::memcpy(p + 261, "Offline", 8);
    ++winsock;
    return finish(0);
}
case WSACleanup:
if (!winsock)
    return finish(~0u);
--winsock;
return finish(0);
case WSAGetLastError:
return finish(socketError);
case gethostbyname:
socketError = 11001;
return finish(0);
case inet_addr: {
    auto p = text(a(1));
    Word value = 0;
    for (Word i = 0; i < 4; ++i) {
        if (*p < '0' || *p > '9')
            return finish(~0u);
        Word octet = 0;
        while (*p >= '0' && *p <= '9') {
            octet = octet * 10 + (*p++ - '0');
            if (octet > 255)
                return finish(~0u);
        }
        value |= octet << (i * 8);
        if (i != 3 && *p++ != '.')
            return finish(~0u);
    }
    return finish(*p ? ~0u : value);
}

// Never interpret command strings on the host or search PATH. Only the
// launcher's freshly created game in this container may start a child.
case CreateProcessW:
write(teb + 0x34, 50);
return finish(0);
case CreateProcessA: {
    std::string line = a(2) ? text(a(2)) : "";
    std::string exe = a(1) ? text(a(1)) : "";
    if (exe.empty() && !line.empty()) {
        if (line.front() == '"') {
            auto end = line.find('"', 1);
            if (end != line.npos)
                exe = line.substr(1, end - 1);
        } else
            exe = line.substr(0, line.find_first_of(" \t"));
    }
    auto name = relative(exe);
    if (!owned || gameModules.empty() || child.process || generatedGame.empty() ||
        foldPath(name) != "ocha/popcap games/plantsvszombies/popcapgame1.exe" ||
        resolve(save, name) != generatedGame || !readable(generatedGame) || line.size() > 1023 ||
        !valid(a(10), 16) || (a(6) & ~4u)) {
        write(teb + 0x34, 50);
        return finish(0);
    }
    child.file = generatedGame;
    child.module = exe;
    child.command = line.empty() ? exe : line;
    child.pending = !(a(6) & 4);
    child.suspended = !child.pending;
    child.process = nextObject++;
    child.thread = nextObject++;
    objects.emplace(child.process, Object{5, ""});
    objects.emplace(child.thread, Object{4, ""});
    Word pi[] = {child.process, child.thread, 0x30000u, 0x30001u};
    std::memcpy(address(a(10), 16), pi, sizeof pi);
    return finish(1);
}
case GetExitCodeProcess:
if (!a(1) || a(1) != child.process || !objects.count(a(1)))
    return finish(0);
write(a(2), child.code);
return finish(1);
case TerminateProcess:
if (a(1) == ~0u) {
    ended = true;
    exitCode = a(2);
    return;
}
if (!a(1) || a(1) != child.process || !objects.count(a(1)))
    return finish(0);
child.terminate = true;
child.code = a(2);
return finish(1);
