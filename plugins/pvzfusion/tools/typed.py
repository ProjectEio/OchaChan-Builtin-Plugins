"""Re-export startup and gameplay entry points with original method arities."""

import json
import re
import shutil
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

import compile_all as cc
import resolve
from all import HERE, WORK
from data_link import BASE, checked, link, undefined

OUT = WORK / 'typed'
CLASSES = {
    'GameAPP',
    'Board',
    'MixData',
    'CoreEnums',
    'Lawnf',
    'Plant',
    'Zombie',
    'GridManager',
    'Brain',
    'PlantDataManager',
}
ENTRY = (
    'GameAPP$$Awake',
    'GameAPP$$Start',
    'GameAPP$$Update',
    'Board$$Start',
    'Board$$Update',
    'MixData$$TryGetMix',
)
SCALARS = {
    'int8_t': 'signed char',
    'uint8_t': 'unsigned char',
    'int16_t': 'short',
    'uint16_t': 'unsigned short',
    'int32_t': 'int',
    'uint32_t': 'unsigned int',
    'int64_t': '__int64',
    'uint64_t': 'unsigned __int64',
    'intptr_t': '__int64',
    'uintptr_t': 'unsigned __int64',
    'void': 'void',
    'bool': 'bool',
    'float': 'float',
    'double': 'double',
    'System_DateTime_o': '__int64',
    'System_ValueTuple_Int32Enum__Int32Enum__o': '__int64',
    'System_ValueTuple_PlantType__PlantType__o': '__int64',
}
SCALARS.update(
    System_TimeSpan_o='__int64', UnityEngine_Vector2_o='__int64', System_RuntimeTypeHandle_o='__int64'
)
# Opaque managed references occupy a pointer-sized register. These aggregate
# return sites use an explicit result buffer in the PC image.
SRET = {0x1508600, 0x155B810, 0x18E4170, 0x1C300D0, 0x2940670, 0x1B572C0, 0x1936180, 0x14FDB90}
NATIVE = {
    0x36FA60: ('void', 'void *'),
    0x36FA80: ('__int64', 'void *'),
    0x36EE60: ('__int64', '__int64', 'unsigned int'),
    0x36FC80: ('void __noreturn', '__int64', '__int64'),
    0x2FE0: ('void', '__int64'),
    0x3B10: ('__int64', 'unsigned short', '__int64', '__int64', '__int64'),
    0x2FFAD0: ('__int64', '__int64', '__int64', 'unsigned short'),
    0x3001D0: ('__int64', '__int64'),
    0x3580: ('__int64', '__int64', '__int64', '__int64'),
    0x2F10: ('__int64', '__int64', '__int64', '__int64'),
    0x14DFA0: ('__int64', '__int64', 'int', '__int64'),
    0x324C30: ('void', '__int64'),
    0x36EDE0: ('void', '__int64', '__int64'),
    0x31A2F0: ('__int64', '__int64'),
    0x36FCC0: ('void __noreturn',),
    0x36FCB0: ('void __noreturn',),
    0x36FD50: ('void __noreturn',),
    0x34F0: ('__int64', 'unsigned short', '__int64', '__int64'),
    0x2F80: ('__int64', '__int64', '__int64', '__int64'),
    # Shared generic body, instantiated as ValueTuple<int,int> for MixData.
    0xE859A0: ('void', 'void *', 'int', 'int', '__int64'),
    0xE8F560: ('int', 'void *', '__int64'),
    0x19537F0: ('void', '__int64', 'int', '__int64'),
    0x18495D0: ('bool', '__int64', 'int', '__int64'),
    0x18EA0B0: ('__int64', '__int64', 'int', '__int64'),
    0x13DA260: ('void', '__int64', '__int64'),
    0x1587EC0: ('void', '__int64', 'int', 'void *', '__int64'),
    0x1593490: ('bool', '__int64', 'int', 'void *', '__int64'),
    0x325450: ('__int64', '__int64', 'void *'),
    0x323F80: ('int', '__int64'),
    # Shared constructor trampoline and its RET target. Both are exported
    # by IDA from the image, never supplied as hand-written implementations.
    0x3F7930: ('void', '__int64', '__int64'),
    0x3F79A0: ('void', '__int64', '__int64'),
}
ADDRESS = re.compile(r'\b(?:sub|unk|qword)_(18[0-9A-F]{7})\b')


def signature(row):
    head, args = row['Signature'][:-2].rsplit(' (', 1)
    result = head.rsplit(' ', 1)[0]

    def lower(t):
        if t.endswith('*'):
            return '__int64'
        return SCALARS.get(t)

    proto = [lower(result)]
    if row['Address'] in SRET and result.endswith('_o'):
        proto = ['void *', 'void *']
    for arg in args.split(', '):
        if not arg:
            continue
        t, name = arg.rsplit(' ', 1)
        if name == '__this' and t.endswith('_o'):
            proto.append('void *')
        elif t == 'int32_t*':
            proto.append('int *')
        else:
            proto.append(lower(t))
    return tuple(proto) if all(proto) else None


def prototype(a, kinds):
    args = ', '.join(kinds[1:]) or 'void'
    return f'{kinds[0]} __fastcall pfz_{a:08X}({args});'


def plan():
    doc = json.loads((WORK / 'dump/script.json').read_text(encoding='utf-8-sig'))
    rows = defaultdict(list)
    labels = {}
    for r in doc['ScriptMethod']:
        a = r['Address']
        rows[a].append(r)
        if r['Name'].split('$$')[0] in CLASSES:
            labels.setdefault(a, r['Name'])
    order = sorted(rows)
    # Add the managed callees visible in the original startup methods. Keep
    # generic framework imports separate from the application-level methods.
    roots = set(ENTRY) | {'MixData$$InitMixData'}
    for index, a in enumerate(order):
        if labels.get(a) not in roots:
            continue
        src = WORK / 'full/c' / f'{index // 128:04d}.jsonl'
        row = next(r for r in resolve.records([src]) if r['rva'] == a)
        for name in ADDRESS.findall(row.get('c', '')):
            dest = int(name, 16) - BASE
            if dest in rows and 0x3F7000 <= dest <= 0xB6FFFF:
                labels.setdefault(dest, rows[dest][0]['Name'])
    for a in NATIVE:
        if a in rows:
            labels.setdefault(a, rows[a][0]['Name'])
    ends = dict(zip(order, order[1:] + [0x2BFC000], strict=True))
    needed = set(labels) | set(NATIVE)
    chunks = defaultdict(set)
    for i, a in enumerate(order):
        if a in labels:
            chunks[i // 128].add(a)
    for index, find in chunks.items():
        for row in resolve.records([WORK / 'full/c' / f'{index:04d}.jsonl']):
            if row['rva'] in find:
                needed.update(int(x, 16) - BASE for x in ADDRESS.findall(row.get('c', '')))
    meta = {
        x['Address'] for key in ('ScriptMetadata', 'ScriptMetadataMethod', 'ScriptString') for x in doc[key]
    }
    types = {}
    for a in sorted(needed):
        if a in NATIVE:
            proto = NATIVE[a]
        elif a in rows:
            signatures = {signature(r) for r in rows[a]}
            if len(signatures) != 1 or None in signatures:
                continue
            proto = signatures.pop()
        else:
            continue
        types[a] = prototype(a, proto)
    targets = {a: ends[a] for a in sorted(labels) if a in types}
    if not set(ENTRY).issubset({labels[a] for a in targets}):
        raise ValueError('Missing startup signature')
    spec = {'types': types, 'slots': sorted(needed & meta), 'targets': targets, 'labels': labels}
    (OUT / 'plan.json').write_text(json.dumps(spec, indent=2))
    print(
        'IDA declarations',
        len(types),
        'targets',
        len(targets),
        'skipped',
        len(labels) - len(targets),
        flush=True,
    )


def export(ida):
    for name in ['c', 'source', 'arm64']:
        (OUT / name).mkdir(exist_ok=True, parents=True)
    plan()
    db = OUT / 'startup.i64'
    shutil.copyfile(WORK / 'ida/fusion.i64', db)
    subprocess.run(
        [ida, '-A', '-a', f'-L{OUT / "ida.log"}', f'-S"{HERE / "ida_typed.py"}"', db],
        cwd=OUT,
        check=True,
        stdout=subprocess.DEVNULL,
    )


def compile_typed(ida, llvm):
    cc.WORK = OUT
    spec = json.loads((OUT / 'plan.json').read_text())
    rejected = json.loads((OUT / 'rejected.json').read_text())
    rows = {r['rva']: r for r in resolve.records([OUT / 'c/0000.jsonl'])}
    if set(rows) != {int(a) for a in spec['targets']}:
        raise ValueError('Missing IDA results')
    combined = '\n'.join(r.get('c', '') for r in rows.values())
    header = OUT / 'symbols.h'
    decls = [d for k, d in spec['types'].items() if k not in rejected]
    resolve.emit_header(header, set(resolve.SYMBOL.findall(combined)), {})
    with header.open('a', encoding='utf8', newline='\n') as f:
        print('#include "pfz_vectors.h"', file=f)
        for a in spec['slots']:
            print(f'extern unsigned __int64 pfslot_{BASE + a:X} __asm__("qword_{BASE + a:X}");', file=f)
        print('\n'.join(decls), file=f)
    flags = ['-std=gnu11' if x == '-std=gnu++20' else 'c' if x == 'c++' else x for x in cc.FLAGS]
    compiler = [
        llvm / 'clang.exe',
        *flags,
        '-I',
        cc.INCLUDE,
        '-I',
        ida.parent / 'include',
        '-Werror=implicit-function-declaration',
        '-Werror=incompatible-pointer-types',
        '-Werror=int-conversion',
        '-include',
        'pfz_ida.hpp',
        '-include',
        header,
    ]
    cc.compile_chunk('0000', compiler, refresh=True)
    states = json.loads((OUT / 'arm64/0000.json').read_text())
    passed = {a: r['c'] for a, r in rows.items() if states[str(a)]['status'] == 'object'}
    if any(rows[a]['partial'] for a in passed):
        raise ValueError('Incomplete method in typed object')
    if cc.emit(passed) != (OUT / 'arm64/0000.c').read_text(encoding='utf8'):
        raise ValueError('Changed IDA text')
    obj = OUT / 'arm64/0000.o'
    defs = set(checked([llvm / 'llvm-nm.exe', '-g', '--defined-only', '-j', obj]).splitlines())
    if defs != {f'pfz_{a:08X}' for a in passed}:
        raise ValueError('Unexpected object symbols')
    counts = Counter()
    with (OUT / 'methods.tsv').open('w', encoding='utf8', newline='\n') as f:
        print('method\trva\tstatus\tdiagnostic', file=f)
        for k, label in spec['labels'].items():
            state = states.get(k, {'status': 'unsupported_signature', 'error': ''})
            counts[state['status']] += 1
            print(label, hex(int(k)), state['status'], state['error'], sep='\t', file=f)
            if label in ENTRY:
                print(label, state['status'], state['error'])
    print(counts, 'rejected', len(rejected), 'dependencies', len(undefined(llvm, obj)))
    link(llvm, OUT / 'mapped', obj)


if __name__ == '__main__':
    ida_path = Path(sys.argv[1]).resolve()
    if '--compile-only' not in sys.argv:
        export(ida_path)
    compile_typed(ida_path, Path(sys.argv[2]).resolve())
