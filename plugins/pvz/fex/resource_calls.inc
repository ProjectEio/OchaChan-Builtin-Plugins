case GetLastInputInfo:
if (read(a(1)) != 8)
    return finish(0);
write(a(1) + 4, lastInput);
return finish(1);
case FindResourceA: {
    if (a(1) && a(1) != base)
        return finish(0);
    for (Word i = 0; i < resources.size(); i++) {
        auto &r = resources[i];
        if (r.type == a(3) && (a(2) <= 65535 ? r.id == a(2) : r.name == text(a(2))))
            return finish(i + 1);
    }
    write(teb + 0x34, 1814);
    return finish(0);
}
case EnumResourceNamesA: {
    if (!valid(a(3), 1) || !valid(sp - 20, 20))
        return finish(0);
    if (resourceIndex && !s.gregs[0]) {
        resourceIndex = 0;
        write(teb + 0x34, 15106);
        return finish(0);
    }
    bool found = resourceIndex != 0;
    while (resourceIndex < resources.size()) {
        const auto &r = resources[resourceIndex++];
        if (r.type != a(2))
            continue;
        Word name = r.id;
        if (name >> 31) {
            name = teb + 0x3300;
            std::memcpy(address(name, r.name.size() + 1), r.name.c_str(), r.name.size() + 1);
        }
        write(sp - 20, gate(c));
        write(sp - 16, a(1));
        write(sp - 12, a(2));
        write(sp - 8, name);
        write(sp - 4, a(4));
        s.gregs[4] = sp - 20;
        s.callret_sp -= 16;
        std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
        s.rip = a(3);
        return;
    }
    resourceIndex = 0;
    return finish(found);
}
case LoadResource:
case SizeofResource: {
    if (!a(2) || a(2) > resources.size())
        return finish(0);
    const auto &r = resources[a(2) - 1];
    return finish(c == LoadResource ? base + r.offset : r.size);
}
case LockResource:
return finish(valid(a(1), 1) ? a(1) : 0);
case GetFileVersionInfoSizeA:
case GetFileVersionInfoA: {
    if (c == GetFileVersionInfoSizeA && a(2))
        write(a(2), 0);
    auto path = relative(text(a(1)));
    if (!strcasecmp(path.c_str(), "PlantsVsZombies.exe")) {
        for (auto &r : resources)
            if (r.type == 16) {
                if (c == GetFileVersionInfoSizeA)
                    return finish(r.size);
                if (a(3) < r.size) {
                    write(teb + 0x34, 122);
                    return finish(0);
                }
                if (void *dst = address(a(4), r.size))
                    std::memmove(dst, address(base + r.offset, r.size), r.size);
                return finish(1);
            }
    }
    write(teb + 0x34, 1813);
    return finish(0);
}
case VerQueryValueA: {
    auto query = std::string(text(a(2)));
    Word begin = a(1), end = begin + (read(begin) & 65535);
    if (end <= begin || !valid(begin, end - begin) || query.empty() || query[0] != '\\')
        return finish(0);
    auto align = [](Word v) { return (v + 3) & ~3u; };
    auto get16 = [&](Word p) -> Word {
        uint16_t u = 0;
        if (auto b = address(p, 2))
            std::memcpy(&u, b, 2);
        return u;
    };
    Word cur = begin, depth = 0;
    std::string wanted = "VS_VERSION_INFO";
    size_t index = 1;
    while (cur < end && end - cur >= 8 && depth < 8) {
        Word len = get16(cur), n = get16(cur + 2), isText = get16(cur + 4);
        if (len < 8 || len > end - cur)
            return finish(0);
        Word pos = cur + 6;
        std::string key;
        while (pos + 2 <= cur + len && get16(pos)) {
            key += char(get16(pos));
            pos += 2;
        }
        pos = align(pos + 2);
        if (strcasecmp(key.c_str(), wanted.c_str())) {
            cur = align(cur + len);
            continue;
        }
        ++depth;
        Word bytesUsed = n * (isText ? 2 : 1);
        if (pos > cur + len || bytesUsed > cur + len - pos)
            return finish(0);
        if (index >= query.size()) {
            if (isText) {
                Word dst = heapAlloc(n * 2 + 1, true);
                if (!dst)
                    return finish(0);
                n = convert(true, 936, pos, n, dst, n * 2, 0, 0);
                pos = dst;
            }
            write(a(3), pos);
            write(a(4), n);
            return finish(1);
        }
        auto slash = query.find('\\', index);
        wanted = query.substr(index, slash - index);
        index = slash == query.npos ? query.size() : slash + 1;
        end = cur + len;
        cur = align(pos + bytesUsed);
    }
    return finish(0);
}
