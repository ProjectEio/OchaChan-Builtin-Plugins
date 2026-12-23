// No guest sockets or HTTP traffic. Preserve local WinINet options while offline.
case InternetOpenA:
netSessions.try_emplace(nextObject);
return finish(nextObject++);
case InternetCloseHandle:
return finish(netSessions.erase(a(1)));
case InternetSetOptionA:
case InternetQueryOptionA: {
    if (!netSessions.count(a(1)) || !a(3) || !a(4)) {
        write(teb + 0x34, 6);
        return finish(0);
    }
    auto &opts = netSessions.at(a(1));
    if (c == InternetSetOptionA) {
        if (a(4) > 4096)
            return finish(0);
        auto p = static_cast<unsigned char *>(address(a(3), a(4)));
        if (!p)
            return;
        opts[a(2)].assign(p, p + a(4));
        return finish(1);
    }
    if (!opts.count(a(2))) {
        write(teb + 0x34, 12009);
        return finish(0);
    }
    auto &v = opts.at(a(2));
    Word cap = read(a(4));
    write(a(4), v.size());
    if (cap < v.size()) {
        write(teb + 0x34, 122);
        return finish(0);
    }
    if (auto p = address(a(3), v.size()))
        std::memcpy(p, v.data(), v.size());
    return finish(1);
}
case InternetGetConnectedState:
if (a(1))
    write(a(1), 0x20);
return finish(0);
case InternetGetLastResponseInfoA:
if (a(1))
    write(a(1), 0);
if (a(3))
    write(a(3), 0);
return finish(1);
case HttpOpenRequestA:
case HttpQueryInfoA:
case InternetReadFile:
case HttpSendRequestA:
case HttpAddRequestHeadersA:
case InternetConnectA:
if (c == InternetReadFile && a(4))
    write(a(4), 0);
write(teb + 0x34, 12163);
return finish(0);
