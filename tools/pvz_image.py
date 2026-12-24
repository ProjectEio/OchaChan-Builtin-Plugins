"""Check a trusted, fixed-base i386 program and package it for the direct plugin.

Only sections and numeric shim bindings go into the image. No PE loader,
Windows libraries, installer, unpacker, or fallback API implementations.
"""
import argparse
import re
import struct
import sys
from collections import Counter
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
TABLE = ROOT / "plugins/pvz/fex/imports.inc"
CALLS = re.findall(r"^IMPORT\((\w+), (\w+), \d+\)", TABLE.read_text(), re.M)
LIMIT = 64 << 20


def check(test, why):
    if not test:
        raise ValueError(why)


def span(data, pos, size):
    check(0 <= pos <= len(data) and 0 <= size <= len(data)-pos, "truncated image")
    return data[pos:pos+size]


def num(data, pos, size=4):
    return int.from_bytes(span(data, pos, size), "little")


def name(data, pos):
    end = data.find(b"\0", pos, pos+512)
    check(pos < end, "invalid import name")
    return data[pos:end].decode("ascii")


def convert(data):
    check(len(data) <= LIMIT and data.startswith(b"MZ"), "expected a small i386 executable")
    pe = num(data, 60)
    check(pe >= 64 and span(data, pe, 6) == b"PE\0\0L\1", "expected PE32 i386")
    count = num(data, pe+6, 2)
    opt = pe+24
    size = num(data, pe+20, 2)
    check(0 < count <= 96 and size >= 112 and num(data, opt, 2) == 0x10b
          and num(data, pe+22, 2) & 0x2002 == 2, "expected PE32 executable")
    entry = num(data, opt+16)
    base = num(data, opt+28)
    length = num(data, opt+56)
    check(base >= 0x10000 and base % 0x10000 == 0 and 0 < length <= LIMIT
          and base+length < 0x70000000, "unsupported fixed image address")
    image = bytearray(length)
    intervals = []
    executable = False
    for i in range(count):
        s = opt+size+40*i
        vsize, addr, raw, offset = struct.unpack("<4I", span(data, s+8, 16))
        stop = addr+max(raw, vsize)
        check(addr >= 4096 and stop <= length and all(stop <= a or b <= addr for a,b in intervals),
              "invalid or overlapping section")
        intervals.append((addr, stop))
        if addr <= entry < addr+raw and num(data, s+36) & 0x20000000:
            executable = True
        image[addr:addr+raw] = span(data, offset, raw)
    check(executable, "missing code at entry")
    directories = num(data, opt+92)
    check(2 <= directories <= (size-96)//8, "invalid data directories")
    imports, missing, bindings = [], [], []
    addr = num(data, opt+104)
    length = num(data, opt+108)
    check(addr >= 4096 and 20 <= length <= 65536 and addr + length <= len(image),
          "no valid import table")
    for desc in range(addr, addr+length-19, 20):
        lookup, _, _, dll, iat = struct.unpack("<5I", span(image, desc, 20))
        if not any(span(image, desc, 20)):
            break
        lib = name(image, dll).lower().removesuffix(".dll")
        check(iat >= 4096, "invalid import address table")
        lookup = lookup or iat
        while True:
            ref = num(image, lookup)
            if not ref:
                break
            check(len(imports) < 8192 and iat+4 <= len(image), "invalid imports")
            symbol = f"#{ref&0xffff}" if ref & 0x80000000 else name(image, ref+2)
            imports.append((lib, symbol))
            if (lib, symbol) in CALLS:
                bindings.append((iat, CALLS.index((lib, symbol))))
            else:
                missing.append((lib, symbol))
            lookup += 4
            iat += 4
    else:
        raise ValueError("unterminated import descriptors")
    reasons = []
    for index, feature in ((9, "TLS"), (13, "delay imports"), (14, "CLR")):
        if directories > index and num(data, opt+96+8*index):
            reasons.append(feature)
    if missing:
        reasons.append(f"{len(missing)}/{len(imports)} unsupported imports "
                       + str(dict(Counter(lib for lib, _ in missing))) + "\n"
                       + "\n".join(f"{dll}!{func}" for dll,func in missing))
    check(not reasons, "\n".join(reasons))
    check(bindings, "empty import set")
    # The plugin binds these slots to its private numeric call gates.
    image[addr:addr+length] = bytes(length)
    table = b"".join(struct.pack("<II", *pair) for pair in bindings)
    return struct.pack("<8sIIII", b"OCHA386\x01", base, entry, len(image), len(bindings)) + table + image


def package(exe, target):
    check(exe.stat().st_size <= LIMIT, "file too large")
    payload = convert(exe.read_bytes())
    if target:
        check(target.resolve() != exe.resolve(), "choose a separate output path")
        with ZipFile(target, "x", ZIP_DEFLATED) as z:
            z.writestr("pvz.fex", payload)
    return len(payload)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("exe", type=Path)
    p.add_argument("--out", type=Path, help="write a new ZIP after static checks")
    args = p.parse_args()
    try:
        print(f"{package(args.exe, args.out)} bytes, all static imports recognized")
    except (ValueError, OSError) as e:
        sys.exit(str(e))
