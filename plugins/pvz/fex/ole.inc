case SysAllocString:
case SysReAllocString:
case SysAllocStringLen:
case SysReAllocStringLen:
case SysAllocStringByteLen: {
    bool re = c == SysReAllocString || c == SysReAllocStringLen;
    Word src = a(re ? 2 : 1), n = 0;
    if (c == SysAllocString || c == SysReAllocString) {
        if (!src) {
            if (re) {
                Word old = read(a(1));
                if (old)
                    heapFree(old - 4);
                write(a(1), 0);
                return finish(1);
            }
            return finish(0);
        }
        while (valid(src + n, 2)) {
            auto p = static_cast<unsigned char *>(address(src + n, 2));
            if (!p[0] && !p[1])
                break;
            n += 2;
        }
    } else {
        n = a(re ? 3 : 2);
        if (n > heapSize / 2)
            return finish(0);
        if (c != SysAllocStringByteLen)
            n *= 2;
    }
    if (src && !valid(src, n))
        return finish(0);
    Word ptr = heapAlloc(n + 6, true);
    if (!ptr)
        return finish(0);
    write(ptr, n);
    if (src && n)
        std::memcpy(address(ptr + 4, n), address(src, n), n);
    if (!re)
        return finish(ptr + 4);
    Word old = read(a(1));
    if (old)
        heapFree(old - 4);
    write(a(1), ptr + 4);
    return finish(1);
}
case SysFreeString:
if (a(1))
    heapFree(a(1) - 4);
return finish(0);
case SysStringLen:
case SysStringByteLen:
return finish(a(1) ? read(a(1) - 4) / (c == SysStringLen ? 2 : 1) : 0);
case VariantInit:
if (auto p = address(a(1), 16))
    std::memset(p, 0, 16);
return finish(0);
case SafeArrayDestroy:
case SafeArrayGetUBound:
case SafeArrayGetLBound:
case SafeArrayAccessData:
case SafeArrayUnaccessData:
case SafeArrayGetElement: {
    Word p = a(1);
    if (!valid(p, 24))
        return finish(0x80070057);
    Word dims = read(p) & 65535, locks = read(p + 8), ptr = read(p + 12);
    if (c == SafeArrayDestroy) {
        if (locks)
            return finish(0x8002000d);
        if (ptr)
            heapFree(ptr);
        heapFree(p);
        return finish(0);
    }
    if (c == SafeArrayAccessData) {
        write(a(2), ptr);
        write(p + 8, locks + 1);
        return finish(0);
    }
    if (c == SafeArrayUnaccessData) {
        if (!locks)
            return finish(0x8000ffff);
        write(p + 8, locks - 1);
        return finish(0);
    }
    if (c == SafeArrayGetElement) {
        Word n = read(p + 4), index = read(a(2)) - read(p + 20);
        if (dims != 1 || index >= read(p + 16) || uint64_t(index + 1) * n > remaining(ptr))
            return finish(0x8002000b);
        if (auto dest = address(a(3), n))
            std::memcpy(dest, address(ptr + index * n, n), n);
        return finish(0);
    }
    if (!a(2) || a(2) > dims)
        return finish(0x8002000b);
    Word bounds = p + 16 + (dims - a(2)) * 8;
    write(a(3), read(bounds + 4) + (c == SafeArrayGetUBound ? read(bounds) - 1 : 0));
    return finish(0);
}
case SafeArrayCreateVector: {
    Word size = 0;
    switch (a(1)) {
    case 16:
    case 17:
        size = 1;
        break;
    case 2:
    case 18:
    case 11:
        size = 2;
        break;
    case 3:
    case 4:
    case 8:
    case 19:
        size = 4;
        break;
    case 5:
    case 20:
    case 21:
        size = 8;
        break;
    case 12:
        size = 16;
        break;
    default:
        return finish(0);
    }
    if (a(3) > heapSize / size)
        return finish(0);
    Word p = heapAlloc(24, true), values = heapAlloc(size * a(3), true);
    if (!p || !values) {
        heapFree(p);
        heapFree(values);
        return finish(0);
    }
    Word flags = a(1) == 12 ? 0x800 : a(1) == 8 ? 0x100 : 0;
    write(p, 1 | (flags << 16));
    write(p + 4, size);
    write(p + 12, values);
    write(p + 16, a(3));
    write(p + 20, a(2));
    return finish(p);
}
case SafeArrayDestroyDescriptor:
if (read(a(1) + 8))
    return finish(0x8002000d);
heapFree(a(1));
return finish(0);
case VariantClear: {
    Word vt = read(a(1)) & 65535;
    if (vt == 8 && read(a(1) + 8))
        heapFree(read(a(1) + 8) - 4);
    if (auto p = address(a(1), 16))
        std::memset(p, 0, 16);
    return finish(0);
}
