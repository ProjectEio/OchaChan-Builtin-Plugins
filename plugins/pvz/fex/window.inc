case LoadImageA:
case LoadCursorA:
case LoadIconA: {
    Word kind = c == LoadImageA ? a(3) : c == LoadIconA ? 1 : 2;
    if (!a(1) && a(2) <= 65535)
        return finish(0x20000000 | (kind << 16) | a(2));
    Word type = kind == 1 ? 14 : kind == 2 ? 12 : 2;
    for (Word i = 0; i < resources.size(); ++i) {
        auto &r = resources[i];
        if (r.type == type && (a(2) <= 65535 ? r.id == a(2) : r.name == text(a(2))))
            return finish(0x21000000 + i);
    }
    return finish(0);
}
case CreateCursor:
customCursors.emplace(nextCursor, 1);
return finish(nextCursor++);
case DestroyCursor:
return finish(customCursors.erase(a(1)));
case SetCursor: {
    Word old = cursor;
    cursor = a(1);
    return finish(old);
}
case GetSystemMetrics:
switch (a(1)) {
case 0:
case 16:
case 61:
case 68:
case 78:
    return finish(width);
case 1:
case 17:
case 62:
case 69:
case 79:
    return finish(height);
case 11:
case 12:
case 13:
case 14:
    return finish(32);
case 49:
case 50:
    return finish(16);
case 19:
case 75:
case 80:
case 81:
    return finish(1);
case 43:
    return finish(3);
default:
    return finish(0);
}
case GetSysColorBrush:
return finish(0x31000000 + a(1));
case GetSysColor:
return finish(a(1) == 5 ? 0xffffff : a(1) == 15 ? 0xf0f0f0 : 0);
case SystemParametersInfoA:
if (a(1) == 48) {
    rect(a(3), 0, 0, width, height);
    return finish(1);
}
if (a(1) == 16) {
    write(a(3), 0);
    return finish(1);
}
return finish(0);
case EnumDisplaySettingsA: {
    if (a(2) > 0 && a(2) < 0xfffffffe)
        return finish(0);
    Word p = a(3);
    if (!valid(p, 156))
        return finish(0);
    write(p + 40, 0x5c0000);
    write(p + 104, 32);
    write(p + 108, width);
    write(p + 112, height);
    write(p + 120, 60);
    return finish(1);
}
case RegisterClassW:
case RegisterClassA: {
    Word name = read(a(1) + 36);
    lastClass = read(a(1) + 4);
    if (!valid(lastClass, 1) || !name)
        return finish(0);
    std::string key = c == RegisterClassW ? ascii16(name) : text(name);
    classes[foldPath(key)] = lastClass;
    return finish(0xc000 + classes.size());
}
case CreateWindowExW:
case CreateWindowExA: {
    auto cls = a(2) <= 65535 ? std::string() : foldPath(c == CreateWindowExW ? ascii16(a(2)) : text(a(2)));
    Word callback = classes.count(cls) ? classes.at(cls) : lastClass;
    if (!callback)
        return finish(0);
    // Background windows must never replace the visible window procedure.
    bool main = !current && !windowActive && (a(4) || !a(2));
    Word hwnd = main ? 1 : nextWindow++;
    windows.emplace(hwnd, Window{callback, current, a(4), {}});
    if (!main)
        return finish(hwnd);
    proc = callback;
    windowUnicode = c == CreateWindowExW;
    messages.push_back({28, 1, 0});
    messages.push_back({6, 1, 0});
    messages.push_back({7, 0, 0});
    windowActive = true;
    windowStyle = a(4);
    windowVisible = (windowStyle & 0x10000000) != 0;
    if (a(3))
        title = c == CreateWindowExW ? ascii16(a(3)) : text(a(3));
    return finish(hwnd);
}
case DestroyWindow:
if (a(1) == 1)
    windowActive = windowVisible = false;
return finish(windows.erase(a(1)));
case GetDesktopWindow:
return finish(2);
case IsWindow:
return finish(a(1) == 2 || windows.count(a(1)) || (a(1) == 3 && childVisible));
case GetWindowRect:
case GetClientRect:
rect(a(2), 0, 0, width, height);
return finish(1);
case GetWindowLongA:
case SetWindowLongA: {
    auto i = windows.find(a(1));
    if (i == windows.end())
        return finish(0);
    auto &w = i->second;
    Word *value = a(2) == Word(-16) ? &w.style : a(2) == Word(-4) ? &w.procedure : &w.extra[a(2)];
    Word old = *value;
    if (c == SetWindowLongA)
        *value = a(3);
    if (a(1) == 1) {
        proc = w.procedure;
        windowStyle = w.style;
    }
    return finish(old);
}
case GetParent:
case IsIconic:
return finish(0);
case IsWindowUnicode:
return finish(windowUnicode);
case IsWindowVisible:
return finish(a(1) == 3 ? childVisible : windows.count(a(1)) && (windows.at(a(1)).style & 0x10000000));
case ShowWindow: {
    if (!windows.count(a(1)))
        return finish(0);
    auto &w = windows.at(a(1));
    bool prev = w.style & 0x10000000;
    if (a(2))
        w.style |= 0x10000000;
    else
        w.style &= ~0x10000000;
    if (a(1) == 1)
        windowVisible = a(2) != 0;
    return finish(prev);
}
case SetWindowPos:
if (a(7) & 64)
    windowVisible = true;
if (a(7) & 128)
    windowVisible = false;
return finish(windowActive);
case MoveWindow:
return finish(windowActive);
case IsWindowEnabled:
return finish(windowEnabled);
case EnableWindow: {
    bool prev = windowEnabled;
    windowEnabled = a(2) != 0;
    return finish(!prev);
}
case SetFocus:
case SetActiveWindow:
case SetForegroundWindow:
case BringWindowToTop: {
    Word prev = focus;
    focus = a(1);
    return finish(c == SetFocus || c == SetActiveWindow ? prev : 1);
}
case GetForegroundWindow:
case GetFocus:
case GetActiveWindow:
return finish(windowActive ? focus : 0);
case SetCapture: {
    Word old = capture;
    capture = a(1);
    return finish(old);
}
case ReleaseCapture:
capture = 0;
return finish(1);
case GetWindowThreadProcessId:
if (a(2))
    write(a(2), a(1) == 3 || !owned ? 0x30000u : Word(getpid()));
return finish(a(1) == 3 || !owned ? 0x30001u : Word(gettid()));
case AdjustWindowRect:
case AdjustWindowRectEx:
case ScreenToClient:
case ClientToScreen:
return finish(valid(c == AdjustWindowRect || c == AdjustWindowRectEx ? a(1) : a(2), 8));
case OffsetRect:
for (Word k = 0; k < 4; ++k)
    write(a(1) + 4 * k, read(a(1) + 4 * k) + a(2 + k % 2));
return finish(1);
case IntersectRect: {
    int r[4];
    for (Word k = 0; k < 4; ++k) {
        int x = int(read(a(2) + 4 * k)), y = int(read(a(3) + 4 * k));
        r[k] = k < 2 ? std::max(x, y) : std::min(x, y);
    }
    bool ok = r[2] > r[0] && r[3] > r[1];
    if (ok)
        rect(a(1), r[0], r[1], r[2], r[3]);
    else
        rect(a(1), 0, 0, 0, 0);
    return finish(ok);
}
case GetDC:
return finish(screenDC);
case ReleaseDC:
return finish(a(2) == screenDC);
case BeginPaint:
if (auto p = address(a(2), 64)) {
    std::memset(p, 0, 64);
    write(a(2), screenDC);
    rect(a(2) + 8, 0, 0, width, height);
}
return finish(screenDC);
case EndPaint:
return finish(1);
case InvalidateRect:
if (messages.size() < 64 &&
    std::none_of(messages.begin(), messages.end(), [](auto m) { return m.type == 15; }))
    messages.push_back({15, 0, 0});
return finish(1);
case DefWindowProcA:
case DefWindowProcW:
if (a(2) == 16)
    quit = true;
return finish(a(2) == 129 ? 1 : 0);
case RegisterWindowMessageA: {
    std::string key = text(a(1));
    return finish(registeredMessages.emplace(key, 0xc000 + registeredMessages.size()).first->second);
}
case PostMessageA:
case PostThreadMessageA:
case PostThreadMessageW: {
    Word hwnd = c == PostMessageA ? a(1) : 0;
    if (hwnd && !windows.count(hwnd))
        return finish(0);
    Word target = hwnd                     ? windows.at(hwnd).owner
                  : c == PostMessageA      ? current
                  : a(1) == Word(gettid()) ? 0
                                           : a(1);
    if (!threads.count(target))
        return finish(0);
    auto &queue = target ? threadMessages[target] : messages;
    if (queue.size() >= 256)
        return finish(0);
    queue.push_back({a(2), a(3), a(4), hwnd});
    return finish(1);
}
case SendMessageA:
if (!windows.count(a(1)))
    return finish(0);
s.rip = windows.at(a(1)).procedure;
return;
case TranslateMessage:
return finish(0);
case GetQueueStatus:
return finish(messages.empty() ? 0 : (a(1) & 8) * 65537);
case MsgWaitForMultipleObjects:
if (!messages.empty())
    return finish(a(1));
for (Word j = 0; j < std::min(64u, a(1)); ++j) {
    auto i = objects.find(read(a(2) + 4 * j));
    if (i != objects.end() && i->second.signal)
        return finish(j);
}
finish(258);
schedule(s);
return;
case PeekMessageA: {
    auto &queue = queueFor(current);
    if (quit) {
        write(a(1) + 4, 18);
        write(a(1) + 8, 0);
        if (a(5) & 1)
            quit = false;
        return finish(1);
    }
    if (queue.empty() && !current && interval && int32_t(now() - due) >= 0) {
        queue.push_back({275, timer, 0});
        due = now() + interval;
    }
    for (auto i = queue.begin(); i != queue.end(); ++i) {
        if ((a(3) || a(4)) && (i->type < a(3) || i->type > a(4)))
            continue;
        if (a(2) && a(2) != i->hwnd)
            continue;
        Word m[] = {i->hwnd, i->type, i->key, i->point, now(), x, y};
        if (auto p = address(a(1), sizeof m))
            std::memcpy(p, m, sizeof m);
        if (a(5) & 1)
            queue.erase(i);
        return finish(1);
    }
    return finish(0);
}
case SetWindowTextA:
case SetWindowTextW:
title = c == SetWindowTextA ? text(a(2)) : ascii16(a(2));
return finish(1);
case GetWindowTextLengthA:
return finish(title.size());
case GetWindowTextW:
case GetWindowTextA: {
    if (!a(3))
        return finish(0);
    Word stride = c == GetWindowTextW ? 2 : 1, n = std::min<Word>(a(3) - 1, title.size());
    if (auto p = static_cast<unsigned char *>(address(a(2), stride * (n + 1)))) {
        std::memset(p, 0, stride * (n + 1));
        for (Word i = 0; i < n; ++i)
            p[stride * i] = title[i];
    }
    return finish(n);
}
case MessageBoxA:
case MessageBoxW:
failure = "Windows dialog: " + (c == MessageBoxA ? std::string(text(a(2))) : ascii16(a(2)));
error = true;
return;

case SetClipboardViewer: {
    Word old = clipboardViewer;
    clipboardViewer = a(1);
    return finish(old);
}
case OpenClipboard:
if (clipboardOpen)
    return finish(0);
clipboardOpen = true;
return finish(1);
case CloseClipboard:
clipboardOpen = false;
return finish(1);
case EmptyClipboard:
if (!clipboardOpen)
    return finish(0);
for (auto [format, p] : clipData)
    heapFree(p);
clipData.clear();
return finish(1);
case GetClipboardData:
return finish(clipboardOpen ? clipData[a(1)] : 0);
case SetClipboardData:
if (!clipboardOpen)
    return finish(0);
clipData[a(1)] = a(2);
return finish(a(2));
case GetWindowPlacement: {
    if (read(a(2)) != 44)
        return finish(0);
    write(a(2) + 4, 0);
    write(a(2) + 8, windowVisible ? 1 : 0);
    rect(a(2) + 28, 0, 0, width, height);
    return finish(1);
}
case GetWindowInfo: {
    if (read(a(2)) != 60)
        return finish(0);
    auto dest = address(a(2) + 4, 56);
    if (!dest)
        return;
    std::memset(dest, 0, 56);
    rect(a(2) + 4, 0, 0, width, height);
    rect(a(2) + 20, 0, 0, width, height);
    write(a(2) + 36, windowStyle);
    write(a(2) + 44, focus == a(1));
    return finish(1);
}
case WindowFromPoint:
return finish(a(1) < width && a(2) < height && windowActive ? 1 : 0);
case MessageBeep:
case IsDialogMessageA:
case GetDlgItem:
return finish(0);
case CreateCaret:
caretWindow = a(1);
return finish(1);
case SetCaretPos:
caretPoint = (a(1) & 65535) | (a(2) << 16);
return finish(caretWindow != 0);
case DestroyCaret:
caretWindow = 0;
return finish(1);
case HideCaret:
case ShowCaret:
showCaret = c == ShowCaret;
return finish(caretWindow != 0);
case GetKeyState:
return finish(a(1) == 1 && down ? 0x8000 : 0);

case EnumWindows: {
    // Enumerate only the two emulated top-level windows. Each stdcall
    // callback returns here so FALSE can terminate enumeration early.
    if (!enumerating) {
        enumerating = true;
        enumWindows.clear();
        if (windowActive)
            enumWindows.push_back(1);
        if (childVisible)
            enumWindows.push_back(3);
    } else if (!s.gregs[0]) {
        enumerating = false;
        return finish(0);
    }
    if (enumWindows.empty()) {
        enumerating = false;
        return finish(1);
    }
    Word fn = a(1);
    if (!valid(fn, 1) || !valid(sp - 12, 12)) {
        enumerating = false;
        return finish(0);
    }
    write(sp - 12, gate(c));
    write(sp - 8, enumWindows.back());
    write(sp - 4, a(2));
    enumWindows.pop_back();
    s.gregs[4] = sp - 12;
    s.callret_sp -= 16;
    std::memset(reinterpret_cast<void *>(s.callret_sp), 0, 16);
    s.rip = fn;
    return;
}
case EnumDisplayMonitors: {
    Word fn = a(3), dc = a(1), bounds = teb + 0x3800;
    if (!valid(fn, 1))
        return finish(0);
    rect(bounds, 0, 0, width, height);
    if (a(2)) {
        for (int i = 0; i < 4; ++i) {
            int v = read(a(2) + 4 * i), lim = read(bounds + 4 * i);
            write(bounds + 4 * i, i < 2 ? std::max(v, lim) : std::min(v, lim));
        }
        if (int(read(bounds)) >= int(read(bounds + 8)) || int(read(bounds + 4)) >= int(read(bounds + 12)))
            return finish(1);
    }
    // The callback has the same stdcall arity as EnumDisplayMonitors.
    write(sp + 4, 1);
    write(sp + 8, dc);
    write(sp + 12, bounds);
    s.rip = fn;
    return;
}
case GetMonitorInfoW:
case GetMonitorInfoA:
if (a(1) != 1 || read(a(2)) < 40)
    return finish(0);
rect(a(2) + 4, 0, 0, width, height);
rect(a(2) + 20, 0, 0, width, height);
write(a(2) + 36, 1);
return finish(1);
