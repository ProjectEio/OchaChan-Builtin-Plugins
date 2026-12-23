"""Bind only mapped scalar data in the pinned PC image. Keep code relocations strict."""

import hashlib
import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

import compile_all as cc
from all import DLL, EXPECTED, WORK

BASE = 0x180000000
SIZES = {'byte': 1, 'word': 2, 'dword': 4, 'qword': 8, 'xmmword': 16, 'flt': 4, 'dbl': 8}
GLOBAL = re.compile(r'([a-z]+)_(18[\dA-F]{7})')
TARGET = '--target=aarch64-linux-android34'


class Image:
    def __init__(self, path):
        self.buf = path.read_bytes()
        if (len(self.buf), hashlib.sha256(self.buf).hexdigest()) != EXPECTED[DLL]:
            raise ValueError('Unexpected game build')
        nt = struct.unpack_from('<I', self.buf, 60)[0]
        magic, machine, count, hdr = struct.unpack_from('<4sHH12xH', self.buf, nt)
        opt = nt + 24
        if (
            magic,
            machine,
            struct.unpack_from('<H', self.buf, opt)[0],
            struct.unpack_from('<Q', self.buf, opt + 24)[0],
        ) != (b'PE\0\0', 0x8664, 523, BASE):
            raise ValueError('Expected PE32+ x64')
        self.sections = {}
        for i in range(count):
            name, vs, rva, rs, file = struct.unpack_from('<8sIIII', self.buf, opt + hdr + i * 40)
            self.sections[name.rstrip(b'\0')] = (rva, vs, file, rs)
        # Any overlapping DIR64 fixup needs address translation. Do not
        # bind even a single byte of such a pointer as ordinary storage.
        page, length = struct.unpack_from('<II', self.buf, opt + 112 + 5 * 8)
        rva, _, file, rs = self.sections[b'.reloc']
        if not (rva <= page and page + length <= rva + rs):
            raise ValueError('Relocation directory out of bounds')
        pos = file + page - rva
        end = pos + length
        self.fix = set()
        while pos < end:
            start, n = struct.unpack_from('<II', self.buf, pos)
            if n < 8 or n % 2 or pos + n > end:
                raise ValueError('Invalid relocation block')
            for (entry,) in struct.iter_unpack('<H', self.buf[pos + 8 : pos + n]):
                if entry >> 12 == 10:
                    self.fix.add(start + (entry & 4095))
                elif entry >> 12:
                    raise ValueError('Unknown relocation')
            pos += n

    def scalar(self, a, size):
        if any(i in self.fix for i in range(a - 7, a + size)):
            return None
        for name in (b'.data', b'.rdata'):
            base, span, off, raw = self.sections[name]
            delta = a - base
            if 0 <= delta <= span - size:
                count = max(0, min(size, raw - delta))
                return name, self.buf[off + delta : off + delta + count].ljust(size, b'\0'), count == 0
        return None


def materialize(directory, symbols):
    image = Image(WORK / 'fixture/data' / DLL)
    doc = json.loads((WORK / 'dump/script.json').read_text(encoding='utf-8-sig'))
    meta = {
        x['Address'] for key in ('ScriptMetadata', 'ScriptMetadataMethod', 'ScriptString') for x in doc[key]
    }
    regions = {}
    counts = Counter()
    records = []
    for sym in sorted(symbols):
        m = GLOBAL.fullmatch(sym)
        if not m or m[1] not in SIZES:
            continue
        a, size = int(m[2], 16) - BASE, SIZES[m[1]]
        info = image.scalar(a, size)
        if info is None:
            counts['unbound'] += 1
            continue
        name, data, bss = info
        if a in meta:
            if size != 8 or int.from_bytes(data, 'little') % 2 != 1:
                counts['unbound'] += 1
                continue
            kind = 'metadata_token'
        else:
            kind = 'zero_fill' if bss else 'initialized'
        counts[kind] += 1
        records.append(f'{sym}\t0x{a:08X}\t{size}\t{kind}')
        regions.setdefault(name, []).append((a, sym, data))
    # Preserve aliases, alignment and spacing within both PE sections.
    # Only referenced ranges have defined contents. Gaps are not symbols.
    asm = []
    check = {}
    for name, slots in sorted(regions.items()):
        seg = '.pfz' + name.decode()
        flags = 'aw' if name == b'.data' else 'a'
        asm += [f'.section {seg},"{flags}",%progbits', '.p2align 4', '.Lbase' + seg + ':']
        origin = min(a for a, _, _ in slots) & ~15
        payload = bytearray(max(a + len(data) for a, _, data in slots) - origin)
        for a, sym, data in sorted(slots):
            start = a - origin
            payload[start : start + len(data)] = data
            asm += [
                f'.globl {sym}',
                f'.type {sym},%object',
                f'.set {sym},.Lbase{seg}+{start}',
                f'.size {sym},{len(data)}',
            ]
        path = directory / (seg[1:] + '.bin')
        path.write_bytes(payload)
        asm.append(f'.incbin "{path.name}"')
        check[seg] = payload
    (directory / 'data.s').write_text('\n'.join(asm) + '\n', encoding='ascii')
    (directory / 'data.tsv').write_text(
        'symbol\trva\tbytes\tkind\n' + '\n'.join(records) + '\n', encoding='ascii'
    )
    return counts, check


def checked(cmd):
    result = cc.invoke(cmd)
    if result.returncode:
        raise RuntimeError(result.stdout[:600])
    return result.stdout


def undefined(llvm, obj):
    lines = checked([llvm / 'llvm-nm.exe', '-u', '-j', obj])
    return set(lines.splitlines())


def link(llvm, directory, original):
    directory.mkdir(parents=True, exist_ok=True)
    cc.WORK = directory
    before = undefined(llvm, original)
    counts, sections = materialize(directory, before)
    checked([llvm / 'clang.exe', TARGET, '-c', 'data.s', '-o', 'data.o'])
    for seg, expected in sections.items():
        filename = seg[1:] + '.verify'
        checked([llvm / 'llvm-objcopy.exe', '--dump-section', seg + '=' + filename, 'data.o', 'check.o'])
        if (directory / filename).read_bytes() != expected:
            raise ValueError('ELF data mismatch')
    obj = 'GameAssembly.arm64.o'
    checked([llvm / 'ld.lld.exe', '-r', original, 'data.o', '-o', obj])
    after = undefined(llvm, obj)
    bound = before - after
    if after - before or len(bound) != sum(counts.values()) - counts['unbound']:
        raise ValueError('Binding mismatch')
    library = directory / 'libGameAssembly.so'
    library.unlink(missing_ok=True)
    ret = cc.invoke(
        [
            llvm / 'clang++.exe',
            TARGET,
            '-nostdlib++',
            '-shared',
            '-Wl,--no-undefined,--error-limit=0,-z,max-page-size=16384',
            obj,
            '-o',
            library,
        ]
    )
    (directory / 'link.log').write_text(ret.stdout, encoding='utf8')
    missing = sorted(set(re.findall(r'^ld.lld: error: undefined symbol: (\S+)', ret.stdout, re.M)))
    if ret.returncode and not missing:
        raise RuntimeError(ret.stdout[:500])
    (directory / 'missing-symbols.txt').write_text(''.join(s + '\n' for s in missing), encoding='utf8')
    summary = {
        'data': counts,
        'bound': len(bound),
        'missing': len(missing),
        'native_link': not ret.returncode,
    }
    (directory / 'summary.json').write_text(json.dumps(summary, indent=2))
    print(summary, flush=True)


if __name__ == '__main__':
    link(Path(sys.argv[1]).resolve(), WORK / 'mapped', WORK / 'resolved/GameAssembly.arm64.o')
