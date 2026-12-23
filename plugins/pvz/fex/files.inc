case GetDriveTypeA:
return finish(3);
case GetLogicalDriveStringsA:
if (a(1) < 5)
    return finish(5);
if (auto p = address(a(2), 5))
    std::memcpy(p, "C:\\\0", 5);
return finish(4);
case FindFirstFileA:
case FindFirstFileW: {
    bool wide = c == FindFirstFileW;
    auto query = relative(wide ? ascii16(a(1)) : text(a(1)));
    if (query.empty())
        return finish(~0u);
    std::string mask = std::filesystem::path(query).filename().string();
    auto dir = std::filesystem::path(query).parent_path();
    if (mask == "*.*")
        mask = "*";
    Search search;
    std::map<std::string, bool> seen;
    for (auto &root : {save, data}) {
        std::error_code ec;
        auto folder = resolve(root, dir.string());
        if (folder.empty())
            continue;
        std::filesystem::directory_iterator i(folder, ec), end;
        for (; !ec && i != end && search.items.size() < 4096; i.increment(ec)) {
            auto name = i->path().filename().string();
            if (!matchFile(mask, name) || i->is_symlink(ec) || ec)
                continue;
            if (seen.emplace(foldPath(name), true).second)
                search.items.push_back(i->path().string());
        }
    }
    if (search.items.empty()) {
        write(teb + 0x34, 2);
        return finish(~0u);
    }
    Word id = nextObject++;
    if (!nextFile(search, a(2), wide))
        return finish(~0u);
    searches.emplace(id, std::move(search));
    return finish(id);
}
case FindNextFileW:
case FindNextFileA: {
    auto it = searches.find(a(1));
    if (it != searches.end() && nextFile(it->second, a(2), c == FindNextFileW))
        return finish(1);
    write(teb + 0x34, 18);
    return finish(0);
}
case FindClose:
return finish(searches.erase(a(1)));
case CreateDirectoryA:
case _mkdir:
case _wmkdir: {
    auto dir = relative(c == _wmkdir ? ascii16(a(1)) : text(a(1)));
    auto path = resolve(save, dir);
    std::error_code ec;
    bool ok = !dir.empty() && !path.empty() && std::filesystem::create_directory(path, ec);
    if (!ok)
        write(teb + 0x34, ec ? 3 : 183);
    return finish(c == CreateDirectoryA ? Word(ok) : ok ? 0 : ~0u);
}

case CopyFileA:
case CopyFileW:
case DeleteFileA:
case DeleteFileW:
case MoveFileExA:
case MoveFileExW:
case SetFileAttributesA:
case SetFileAttributesW:
case RemoveDirectoryA:
case CreateFileW:
case GetFileAttributesW: {
    bool wide = c == CopyFileW || c == DeleteFileW || c == MoveFileExW || c == SetFileAttributesW ||
                c == CreateFileW || c == GetFileAttributesW;
    auto rel = [&](Word n) { return relative(wide ? ascii16(a(n)) : text(a(n))); };
    auto path = rel(1);
    if (path.empty())
        return finish(c == CreateFileW || c == GetFileAttributesW ? ~0u : 0);
    if (c == CreateFileW)
        return finish(file(path.c_str(), a(2), a(5)));
    auto src = resolve(save, path);
    if (src.empty())
        return finish(0);
    std::error_code ec;
    if (c == DeleteFileA || c == DeleteFileW || c == RemoveDirectoryA) {
        if (!std::filesystem::remove(src, ec)) {
            write(teb + 0x34, 2);
            return finish(0);
        }
        return finish(1);
    }
    if (!readable(src))
        src = resolve(data, path);
    if (c == SetFileAttributesA || c == SetFileAttributesW) {
        if (!readable(src))
            return finish(0);
        attributes[foldPath(path)] = a(2);
        return finish(1);
    }
    if (c == GetFileAttributesW) {
        if (!readable(src))
            return finish(~0u);
        return finish(std::filesystem::is_directory(src, ec) ? 16
                      : attributes.count(foldPath(path))     ? attributes[foldPath(path)]
                                                             : 128);
    }
    bool move = c == MoveFileExA || c == MoveFileExW;
    if (!a(2))
        return finish(0);
    auto to = rel(2);
    auto dst = resolve(save, to);
    if (src.empty() || dst.empty() || to.empty())
        return finish(0);
    if ((move ? !(a(3) & 1) : a(3) != 0) && readable(dst)) {
        write(teb + 0x34, 80);
        return finish(0);
    }
    if (move && src == resolve(save, path))
        std::filesystem::rename(src, dst, ec);
    else
        std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
        write(teb + 0x34, ec == std::errc::no_such_file_or_directory ? 2 : 5);
    return finish(!ec);
}
case GetTempFileNameW: {
    std::string dir = ascii16(a(1)), prefix = ascii16(a(2)).substr(0, 3);
    Word id = a(3) ? a(3) & 65535 : (arc4random() & 65535) | 1;
    char number[16];
    std::snprintf(number, sizeof number, "%04x.tmp", id);
    std::string path = dir + prefix + number;
    if (path.size() > 259)
        return finish(0);
    if (!a(3)) {
        auto dst = resolve(save, relative(path));
        if (dst.empty())
            return finish(0);
        int fd = open(dst.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0)
            return finish(0);
        close(fd);
    }
    auto buf = static_cast<unsigned char *>(address(a(4), (path.size() + 1) * 2));
    if (!buf)
        return;
    std::memset(buf, 0, (path.size() + 1) * 2);
    for (Word j = 0; j < path.size(); ++j)
        buf[2 * j] = path[j];
    return finish(id);
}
