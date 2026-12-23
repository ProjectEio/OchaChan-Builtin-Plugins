case OutputDebugStringA:
debugLine = text(a(1));
return finish(0);
case fopen:
case _wfopen:
case fopen_s: {
    bool safe = c == fopen_s;
    std::string name = c == _wfopen ? ascii16(a(1)) : text(a(safe ? 2 : 1));
    std::string mode = c == _wfopen ? ascii16(a(2)) : text(a(safe ? 3 : 2));
    if (safe)
        write(a(1), 0);
    Word val = 0;
    if (!mode.empty() && (mode[0] == 'r' || mode[0] == 'w' || mode[0] == 'a')) {
        bool writable = mode[0] != 'r' || mode.find('+') != mode.npos;
        Word flags = writable ? 0x40000000 : 0x80000000;
        Word id = file(name.c_str(), flags | (mode[0] == 'a' ? 4 : 0),
                       mode[0] == 'a'   ? 4
                       : mode[0] == 'w' ? 2
                                        : 3);
        if (id != ~0u) {
            int fd = files[id - 1] - 1;
            files[id - 1] = 0;
            std::string access(1, mode[0]);
            access += "b";
            if (mode.find('+') != mode.npos)
                access += "+";
            FILE *f = fdopen(fd, access.c_str());
            if (!f)
                close(fd);
            else {
                val = heapAlloc(32, true);
                if (!val)
                    std::fclose(f);
                else {
                    streams[val] = f;
                    if (mode.find('b') == mode.npos)
                        textFiles.emplace(val, false);
                    write(val + 12, mode[0] == 'r' ? 1 : 2);
                    write(val + 16, val);
                }
            }
        }
    }
    if (!val)
        write(teb + 0x3010, 2);
    if (safe) {
        write(a(1), val);
        return finish(val ? 0 : 2);
    }
    return finish(val);
}
case fclose:
case fread:
case fwrite:
case fseek:
case ftell:
case fflush:
case feof:
case ferror:
case rewind:
case fgetc:
case ungetc:
case fgets:
case _fileno:
case _chsize: {
    Word p = a((c == fread || c == fwrite) ? 4 : c == fgets ? 3 : c == ungetc ? 2 : 1);
    if (c == fflush && !p) {
        for (auto [id, f] : streams)
            std::fflush(f);
        return finish(0);
    }
    auto it = streams.find(p);
    if (it == streams.end())
        return finish(c == fread || c == fwrite || c == fgets ? 0 : ~0u);
    auto f = it->second;
    auto nextByte = [&]() {
        auto i = textFiles.find(p);
        if (i == textFiles.end())
            return std::fgetc(f);
        if (i->second)
            return EOF;
        int byte = std::fgetc(f);
        if (byte == 26) {
            i->second = true;
            return EOF;
        }
        if (byte == 13) {
            int next = std::fgetc(f);
            if (next == 10)
                return 10;
            if (next != EOF)
                std::ungetc(next, f);
        }
        return byte;
    };
    switch (c) {
    case _fileno:
        return finish(p);
    case _chsize:
        std::fflush(f);
        return finish(ftruncate(fileno(f), a(2)));
    case fclose:
        textFiles.erase(p);
        streams.erase(p);
        heapFree(p);
        return finish(std::fclose(f));
    case fread:
    case fwrite: {
        auto buf = address(a(1), size_t(a(2)) * a(3));
        if (!buf)
            return;
        if (c == fread && textFiles.count(p) && a(2)) {
            size_t count = 0;
            while (count < size_t(a(2)) * a(3)) {
                int ch = nextByte();
                if (ch == EOF)
                    break;
                static_cast<unsigned char *>(buf)[count++] = ch;
            }
            return finish(count / a(2));
        }
        return finish(c == fread ? std::fread(buf, a(2), a(3), f) : std::fwrite(buf, a(2), a(3), f));
    }
    case fseek:
        if (textFiles.count(p))
            textFiles[p] = false;
        return finish(std::fseek(f, int32_t(a(2)), a(3)));
    case ftell:
        return finish(std::ftell(f));
    case fflush:
        return finish(std::fflush(f));
    case feof:
        return finish(std::feof(f) || (textFiles.count(p) && textFiles[p]));
    case ferror:
        return finish(std::ferror(f));
    case fgetc:
        return finish(nextByte());
    case ungetc:
        return finish(std::ungetc(a(1), f));
    case fgets: {
        auto buf = static_cast<char *>(address(a(1), a(2)));
        return finish(buf && std::fgets(buf, a(2), f) ? a(1) : 0);
    }
    default:
        if (textFiles.count(p))
            textFiles[p] = false;
        std::rewind(f);
        return finish(0);
    }
}
case realloc: {
    Word src = a(1), n = a(2);
    if (src && !owns(src, heapHandle))
        return finish(0);
    Word dst = n ? heapAlloc(n, false) : 0;
    if (src && (dst || !n)) {
        if (dst) {
            Word k = std::min(used.at(src), n);
            std::memcpy(address(dst, k), address(src, k), k);
        }
        heapFree(src);
    }
    return finish(dst);
}
case memmove_s: {
    if (a(4) > a(2))
        return finish(34);
    auto dst = address(a(1), a(4)), src = address(a(3), a(4));
    if (!dst || !src)
        return;
    std::memmove(dst, src, a(4));
    return finish(0);
}
case memchr: {
    auto p = static_cast<const char *>(address(a(1), a(3)));
    if (!p)
        return;
    auto q = static_cast<const char *>(std::memchr(p, a(2), a(3)));
    return finish(q ? a(1) + (q - p) : 0);
}
case strstr: {
    auto p = text(a(1)), q = std::strstr(p, text(a(2)));
    return finish(q ? a(1) + (q - p) : 0);
}
case strcpy:
case strcat: {
    auto src = text(a(2));
    Word n = std::strlen(src) + 1, dst = a(1) + (c == strcat ? std::strlen(text(a(1))) : 0);
    if (auto p = address(dst, n))
        std::memmove(p, src, n);
    return finish(a(1));
}
case wcscmp:
case wcscpy:
case wcsncmp:
case _wcsicmp: {
    for (Word j = 0; j < (c == wcsncmp ? a(3) : bytes / 2); ++j) {
        uint16_t x = 0, y = 0;
        auto left = address(a(1) + 2 * j, 2), right = address(a(2) + 2 * j, 2);
        if (!left || !right)
            return;
        std::memcpy(&y, right, 2);
        if (c == wcscpy)
            std::memcpy(left, &y, 2);
        else {
            std::memcpy(&x, left, 2);
            if (c == _wcsicmp) {
                x = u_tolower(x);
                y = u_tolower(y);
            }
            if (x != y)
                return finish(int(x) - y);
        }
        if (!y)
            break;
    }
    return finish(c == wcscpy ? a(1) : 0);
}
case towupper:
return finish(u_toupper(a(1)));
case iswspace:
case isspace:
return finish(u_isspace(a(1)));
case ispunct:
return finish(u_ispunct(a(1)));

case DirectSoundCreate:
case DirectSoundCreate8:
if (!a(2))
    return finish(0x80070057);
write(a(2), 0);
return finish(0x88780078); // DSERR_NODRIVER
case DirectSoundEnumerateA:
return finish(0); // zero output devices
case _vsnwprintf:
case _vsnprintf:
case _snprintf:
case sprintf: {
    bool wide = c == _vsnwprintf;
    Word fmt = a(c == sprintf ? 2 : 3), args = c == sprintf ? sp + 12 : c == _snprintf ? sp + 16 : a(4);
    Word max = c == sprintf ? 65536 : std::min(65536u, a(2));
    auto take = [&]() {
        Word value = read(args);
        args += 4;
        return value;
    };
    std::string f = wide ? ascii16(fmt) : text(fmt), result;
    for (size_t j = 0; j < f.size() && result.size() < 65536; ++j) {
        if (f[j] != '%') {
            result += f[j];
            continue;
        }
        if (++j == f.size())
            return finish(~0u);
        if (f[j] == '%') {
            result += '%';
            continue;
        }
        bool pad = f[j] == '0';
        Word count = 0;
        while (j < f.size() && f[j] >= '0' && f[j] <= '9') {
            count = std::min(4096u, count * 10 + f[j] - '0');
            ++j;
        }
        Word precision = 6;
        if (j < f.size() && f[j] == '.') {
            ++j;
            precision = 0;
            while (j < f.size() && f[j] >= '0' && f[j] <= '9')
                precision = std::min(32u, precision * 10 + f[j++] - '0');
        }
        bool longArg = j < f.size() && f[j] == 'l';
        bool shortArg = j < f.size() && f[j] == 'h';
        if (longArg || shortArg)
            ++j;
        if (j == f.size())
            return finish(~0u);
        Word value = take();
        std::string piece;
        switch (f[j]) {
        case 'S':
        case 's': {
            bool w = longArg || (!shortArg && (wide == (f[j] == 's')));
            piece = !value ? "(null)" : w ? ascii16(value) : text(value);
            break;
        }
        case 'g':
        case 'f':
        case 'e': {
            uint64_t bits = value | (uint64_t(take()) << 32);
            double number = std::bit_cast<double>(bits);
            char formatted[384];
            const char *spec = f[j] == 'g' ? "%.*g" : f[j] == 'e' ? "%.*e" : "%.*f";
            std::snprintf(formatted, sizeof formatted, spec, int(precision), number);
            piece = formatted;
            break;
        }
        case 'u':
            piece = std::to_string(value);
            break;
        case 'i':
        case 'd':
            piece = std::to_string(int32_t(value));
            break;
        case 'X':
        case 'x': {
            char buf[16];
            std::snprintf(buf, sizeof buf, f[j] == 'x' ? "%x" : "%X", value);
            piece = buf;
            break;
        }
        case 'c':
            piece += char(value);
            break;
        default:
            failure = "Unsupported CRT format: " + f;
            error = true;
            return;
        }
        if (count > piece.size())
            result.append(count - piece.size(), pad ? '0' : ' ');
        result += piece;
    }
    Word n = std::min<Word>(result.size() + 1, max), stride = wide ? 2 : 1;
    if (n)
        if (auto dst = static_cast<unsigned char *>(address(a(1), n * stride))) {
            std::memset(dst, 0, n * stride);
            for (Word i = 0; i < n; ++i)
                dst[i * stride] = result.c_str()[i];
        }
    return finish(result.size() > max ? ~0u : Word(result.size()));
}
case _malloc_crt:
return finish(heapAlloc(a(1), false));
case _encoded_null:
return finish(std::rotl(cookie, int(cookie & 31)));
case __dllonexit: {
    Word start = read(a(2)), end = read(a(3));
    if (!owns(start, heapHandle) || end < start || end - start > used.at(start))
        return finish(0);
    if (end - start + 4 > used.at(start)) {
        Word next = heapAlloc(used.at(start) * 2, true);
        if (!next)
            return finish(0);
        std::memcpy(address(next, end - start), address(start, end - start), end - start);
        heapFree(start);
        end = next + (end - start);
        start = next;
        write(a(2), start);
    }
    write(end, a(1));
    write(a(3), end + 4);
    return finish(a(1));
}
case DisableThreadLibraryCalls:
for (auto &lib : gameModules)
    if (lib.address == a(1))
        return finish(1);
return finish(0);
case _localtime64:
case _mktime64: {
    std::tm value{};
    Word p = teb + 0x3700;
    if (c == _localtime64) {
        int64_t t = int64_t((uint64_t(read(a(1) + 4)) << 32) | read(a(1)));
        auto t0 = std::time_t(t);
        auto local = std::localtime(&t0);
        if (!local)
            return finish(0);
        value = *local;
    } else {
        p = a(1);
        int values[9];
        if (auto mem = address(p, sizeof values))
            std::memcpy(values, mem, sizeof values);
        else
            return;
        value.tm_sec = values[0];
        value.tm_min = values[1];
        value.tm_hour = values[2];
        value.tm_mday = values[3];
        value.tm_mon = values[4];
        value.tm_year = values[5];
        value.tm_isdst = values[8];
    }
    auto t = std::mktime(&value);
    int fields[] = {value.tm_sec,  value.tm_min,  value.tm_hour, value.tm_mday, value.tm_mon,
                    value.tm_year, value.tm_wday, value.tm_yday, value.tm_isdst};
    if (auto dest = address(p, sizeof fields))
        std::memcpy(dest, fields, sizeof fields);
    if (c == _localtime64)
        return finish(p);
    s.gregs[2] = uint64_t(t) >> 32;
    return finish(t);
}
case GetTempPathW: {
    constexpr char16_t path[] = u"C:\\Temp\\";
    if (a(1) < 9)
        return finish(9);
    std::error_code ec;
    auto dir = resolve(save, "Temp");
    if (dir.empty())
        return finish(0);
    std::filesystem::create_directory(dir, ec);
    if (auto p = address(a(2), sizeof path))
        std::memcpy(p, path, sizeof path);
    return finish(8);
}
case PtInRect:
return finish(int(a(2)) >= int(read(a(1))) && int(a(3)) >= int(read(a(1) + 4)) &&
              int(a(2)) < int(read(a(1) + 8)) && int(a(3)) < int(read(a(1) + 12)));

case sscanf: {
    const char *input = text(a(1)), *fmt = text(a(2));
    Word j = 3, matched = 0;
    while (*fmt) {
        if (std::isspace(static_cast<unsigned char>(*fmt))) {
            ++fmt;
            while (std::isspace(static_cast<unsigned char>(*input)))
                ++input;
            continue;
        }
        if (*fmt != '%') {
            if (*fmt++ != *input)
                break;
            ++input;
            continue;
        }
        ++fmt;
        if (*fmt == '%') {
            if (*input != '%')
                break;
            ++fmt;
            ++input;
            continue;
        }
        bool skip = *fmt == '*';
        if (skip)
            ++fmt;
        Word size = 0;
        while (*fmt >= '0' && *fmt <= '9')
            size = std::min(4096u, 10 * size + *fmt++ - '0');
        if (*fmt == 'l')
            ++fmt;
        if (!*fmt)
            break;
        char spec = *fmt++;
        if (spec != 'c')
            while (std::isspace(static_cast<unsigned char>(*input)))
                ++input;
        if (!*input)
            break;
        if (spec == 's' || spec == 'c') {
            if (!size)
                size = spec == 'c' ? 1 : 4096;
            Word n = 0;
            while (n < size && input[n] &&
                   (spec == 'c' || !std::isspace(static_cast<unsigned char>(input[n]))))
                ++n;
            if (!n)
                break;
            if (!skip) {
                auto dst = static_cast<char *>(address(a(j++), n + (spec == 's')));
                if (!dst)
                    return;
                std::memcpy(dst, input, n);
                if (spec == 's')
                    dst[n] = 0;
                ++matched;
            }
            input += n;
            continue;
        }
        if (!std::strchr("diuXxf", spec)) {
            failure = "Unsupported scanf conversion";
            error = true;
            return;
        }
        std::string part(input, std::min<size_t>(size ? size : 4096, std::strlen(input)));
        char *end = nullptr;
        Word value = 0;
        if (spec == 'f') {
            float v = std::strtof(part.c_str(), &end);
            std::memcpy(&value, &v, 4);
        } else
            value = std::strtoull(part.c_str(), &end, spec == 'x' || spec == 'X' ? 16 : spec == 'i' ? 0 : 10);
        if (!end || end == part.c_str())
            break;
        input += end - part.c_str();
        if (!skip) {
            write(a(j++), value);
            ++matched;
        }
    }
    return finish(matched);
}
case __RTDynamicCast: {
    // ABI of VC9 i386 RTTI. The complete-object locator precedes the vtable.
    if (!a(1))
        return finish(0);
    auto readGuest = [&](Word ptr) -> Word { return valid(ptr, 4) ? read(ptr) : 0; };
    Word ptr = a(1), vtable = readGuest(ptr), loc = readGuest(vtable - 4);
    if (!valid(loc, 20))
        return finish(0);
    Word object = ptr - readGuest(loc + 4);
    if (Word displacement = readGuest(loc + 8))
        object -= readGuest(ptr - displacement);
    Word hierarchy = readGuest(loc + 16), count = readGuest(hierarchy + 8), bases = readGuest(hierarchy + 12);
    if (count > 2048 || !valid(bases, 4 * count) || !valid(a(4), 9))
        return finish(0);
    auto match = [&](Word type, Word wanted) {
        if (type == wanted)
            return true;
        if (!valid(type, 9) || !valid(wanted, 9))
            return false;
        return std::strcmp(text(type + 8), text(wanted + 8)) == 0;
    };
    auto locate = [&](Word base) -> Word {
        Word offset = readGuest(base + 8), vbp = readGuest(base + 12);
        if (vbp != ~0u) {
            Word vbtable = readGuest(object + vbp);
            offset += vbp + readGuest(vbtable + readGuest(base + 16));
        }
        return object + offset;
    };
    Word result = 0;
    bool sourceFound = false, ambiguous = false;
    for (Word i = 0; i < count; ++i) {
        Word desc = readGuest(bases + 4 * i);
        if (!valid(desc, 24))
            return finish(0);
        Word type = readGuest(desc);
        if (match(type, a(3)) && locate(desc) == ptr - a(2))
            sourceFound = true;
        if (!match(type, a(4)) || (readGuest(desc + 20) & 0xd))
            continue;
        Word target = locate(desc);
        if (result && result != target)
            ambiguous = true;
        result = target;
    }
    if (sourceFound && !ambiguous && valid(result, 1))
        return finish(result);
    if (a(5)) {
        failure = "MSVC bad_cast";
        error = true;
        return;
    }
    return finish(0);
}
case _setjmp3: {
    Word p = a(1);
    if (!valid(p, 64))
        return;
    auto &j = jumps[p];
    j = {Word(s.gregs[5]), Word(s.gregs[3]), Word(s.gregs[7]), Word(s.gregs[6]), sp + 4, a(0),
         read(teb),        current,          s.callret_sp + 16};
    Word values[] = {j.bp, j.bx, j.di, j.si, j.sp, j.ip, j.seh, ~0u};
    std::memcpy(address(p, sizeof values), values, sizeof values);
    return finish(0);
}
case longjmp: {
    auto it = jumps.find(a(1));
    if (it == jumps.end() || it->second.thread != current) {
        failure = "Invalid CRT jump buffer";
        error = true;
        return;
    }
    auto &j = it->second;
    s.gregs[0] = a(2) ? a(2) : 1;
    s.gregs[5] = j.bp;
    s.gregs[3] = j.bx;
    s.gregs[7] = j.di;
    s.gregs[6] = j.si;
    s.gregs[4] = j.sp;
    s.rip = j.ip;
    s.callret_sp = j.shadow;
    write(teb, j.seh);
    return;
}
