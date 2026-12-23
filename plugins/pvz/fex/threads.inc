case CreateThread:
case _beginthreadex: {
    if (!valid(a(3), 1) || threads.size() >= 12 || a(2) > 4 * stackSize)
        return finish(0);
    Word n = std::max(stackSize, a(2));
    Word block = heapAlloc(n + 0x6000, true);
    if (!block)
        return finish(0);
    Word id = nextObject++;
    auto &t = threads[id];
    t.block = block;
    t.suspended = (a(5) & 4) != 0;
    std::memcpy(&t.cpu, &s, sizeof(State));
    t.cpu.fs_cached = block;
    t.cpu.callret_sp = threadShadow(threads.size());
    t.cpu.rip = a(3);
    Word top = (block + n + 0x6000) & ~15u;
    t.cpu.gregs[4] = top - 20;
    write(block, ~0u);
    write(block + 4, top);
    write(block + 8, block + 0x6000);
    write(block + 0x18, block);
    write(block + 0x30, read(teb + 0x30));
    write(top - 20, gate(ExitThread));
    write(top - 16, a(4));
    if (a(6))
        write(a(6), id);
    objects.emplace(id, Object{4, ""});
    return finish(id);
}
case ResumeThread: {
    if (a(1) && a(1) == child.thread && objects.count(a(1))) {
        if (!child.suspended)
            return finish(0);
        child.suspended = false;
        child.pending = true;
        return finish(1);
    }
    auto i = threads.find(a(1));
    if (i == threads.end())
        return finish(~0u);
    bool old = i->second.suspended;
    i->second.suspended = false;
    return finish(old);
}
case GetExitCodeThread: {
    auto i = threads.find(a(1));
    if (i == threads.end())
        return finish(0);
    write(a(2), i->second.done ? i->second.code : 259);
    return finish(1);
}
case ExitThread: {
    if (current == 0) {
        exitCode = a(1);
        ended = true;
        return;
    }
    auto &t = threads.at(current);
    t.done = true;
    t.code = a(0) ? a(1) : s.gregs[0];
    if (objects.count(current))
        objects.at(current).signal = true;
    schedule(s);
    return;
}
case WaitForSingleObject: {
    auto it = objects.find(a(1));
    if (it == objects.end()) {
        write(teb + 0x34, 6);
        return finish(~0u);
    }
    auto &obj = it->second;
    auto &thread = threads[current];
    if (obj.type == 1 || obj.signal) {
        if (obj.type == 2 && !obj.manual)
            obj.signal = false;
        thread.waiting = false;
        return finish(0);
    }
    if (!thread.waiting) {
        thread.deadline = now() + a(2);
        thread.waiting = true;
    }
    if (a(2) != ~0u && int32_t(now() - thread.deadline) >= 0) {
        thread.waiting = false;
        return finish(258);
    }
    schedule(s);
    return;
}
case Sleep: {
    auto &t = threads[current];
    if (!t.waiting) {
        t.deadline = now() + a(1);
        t.waiting = true;
    }
    if (int32_t(now() - t.deadline) >= 0) {
        t.waiting = false;
        finish(0);
    }
    schedule(s);
    return;
}
