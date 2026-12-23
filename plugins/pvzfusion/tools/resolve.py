"""Second link pass: emit forward declarations, never synthesize function bodies.

The original export, compile logs and functions remain immutable. Keep relocation
records for every required definition that is still missing on ARM64.
"""

import hashlib
import json
import re
import sys
from collections import Counter
from pathlib import Path

import compile_all as cc

ROOT = cc.WORK.parent
OUT = ROOT / 'resolved'
STORAGE = {
    'byte': '_BYTE',
    'word': '_WORD',
    'dword': '_DWORD',
    'qword': '_QWORD',
    'xmmword': '_OWORD',
    'flt': 'float',
    'dbl': 'double',
}
DECL = re.compile(r'\b((?:sub_18[\dA-F]+|pf_\w+|il2cpp_\w+|nullsub_\d+))\s*\(')
SYMBOL = re.compile(
    r'\b(?:sub_18[\dA-F]+|pf_\w+|il2cpp_\w+|nullsub_\d+|'
    r'(?:byte|word|dword|qword|xmmword|flt|dbl)_18[\dA-F]{7})\b'
)
DATA = re.compile(r'([a-z]+)_(18[\dA-F]{7})$')
RECOVERED = {}


def inputs():
    for family in ('full', 'invokers'):
        path = ROOT / family
        manifest = json.loads((path / 'manifest.json').read_text())
        if len(list((path / 'c').glob('*.jsonl'))) != manifest['chunks']:
            raise RuntimeError(f'Incomplete {family} batch')
        yield from sorted((path / 'c').glob('*.jsonl'))
    yield ROOT / 'dependencies/runtime.jsonl'


def records(paths):
    for path in paths:
        with path.open(encoding='utf8') as f:
            for line in f:
                row = json.loads(line)
                yield RECOVERED.get(row['rva'], row) if 'error' in row else row


def declaration(body):
    head = body.split('{', 1)[0].strip()
    head = ' '.join(line for line in head.splitlines() if not line.lstrip().startswith('//'))
    found = DECL.search(head)
    if (
        found
        and head.endswith(')')
        and len(head) < 2048
        and not re.search(r'[@#;{}<>]|__usercall|__userpurge|/\*|//', head)
    ):
        return found[1], head + ';'
    return None


def headers(paths):
    declarations = {}
    for entry in records(paths):
        proto = declaration(entry.get('c', ''))
        if proto:
            name, text = proto
            if name not in declarations:
                declarations[name] = text
            elif declarations[name] != text:
                declarations[name] = None
    return declarations


def emit_header(path, names, declarations):
    lines = []
    for name in sorted(names):
        data = DATA.fullmatch(name)
        if data and data[1] in STORAGE and 0x182BFC000 <= int(data[2], 16) < 0x183D89000:
            lines.append(f'extern {STORAGE[data[1]]} {name};')
        elif declarations.get(name):
            lines.append(declarations[name])
    path.write_text('\n'.join(lines) + '\n', encoding='utf8', newline='\n')


def object_list(llvm):
    # Separate IDBs can assign the same thunk name to different RVAs. Keep
    # those definitions local rather than letting one resolve calls to another.
    paths = sorted((OUT / 'arm64').glob('*.o'))
    args = [p.relative_to(OUT).as_posix() for p in paths]
    nm = cc.invoke([llvm / 'llvm-nm.exe', '-A', '-g', '--defined-only', *args])
    if nm.returncode:
        raise RuntimeError(nm.stdout[:300])
    defs = {}
    for line in nm.stdout.splitlines():
        if match := re.match(r'^(arm64/\d+\.o):\s*[\da-fA-F]+\s+T\s+(\S+)$', line):
            defs.setdefault(match[2], []).append(match[1])
    duplicates = {k: v for k, v in defs.items() if len(v) > 1}
    (OUT / 'local-symbols.json').write_text(json.dumps(duplicates, indent=2))
    (OUT / 'local').mkdir(exist_ok=True)
    for src in args:
        symbols = [k for k, v in duplicates.items() if src in v]
        if not symbols:
            yield src
            continue
        dest = 'local/' + Path(src).name
        ret = cc.invoke([llvm / 'llvm-objcopy.exe', *['--localize-symbol=' + s for s in symbols], src, dest])
        if ret.returncode:
            raise RuntimeError(ret.stdout[:300])
        yield dest


def run(llvm, ida):
    retry = ROOT / 'dependencies/retried.jsonl'
    if retry.exists():
        RECOVERED.update({r['rva']: r for r in records([retry]) if r.get('c')})
    print('Extra functions recovered by IDA', len(RECOVERED), flush=True)
    paths = list(inputs())
    OUT.mkdir(exist_ok=True)
    for folder in ('source', 'c', 'arm64', 'headers'):
        (OUT / folder).mkdir(exist_ok=True)
    symbols = headers(paths)
    print('Original declarations', len(symbols), flush=True)
    cc.WORK = OUT
    flags = ['-std=gnu11' if f == '-std=gnu++20' else 'c' if f == 'c++' else f for f in cc.FLAGS]
    compiler = [
        llvm / 'clang.exe',
        *flags,
        '-I',
        cc.INCLUDE,
        '-I',
        ida / 'include',
        '-Werror=implicit-function-declaration',
        '-Werror=incompatible-pointer-types',
        '-Werror=int-conversion',
        '-include',
        'pfz_ida.hpp',
    ]
    counts = Counter()
    expected = set()
    for index in range(0, len(paths), 6):
        key = f'{index // 6:04d}'
        subset = list(records(paths[index : index + 6]))
        functions = {r['rva']: r for r in subset}
        if len(functions) != len(subset) or set(functions).intersection(expected):
            raise ValueError('Duplicate RVA')
        expected.update(functions)
        names = set()
        for row in subset:
            names.update(SYMBOL.findall(row.get('c', '')))
        header = OUT / 'headers' / (key + '.h')
        emit_header(header, names, symbols)
        chunk = OUT / 'c' / (key + '.jsonl')
        with chunk.open('w', encoding='utf8', newline='\n') as file:
            for row in subset:
                print(json.dumps(row, ensure_ascii=False), file=file)
        test = cc.invoke([*compiler, '-fsyntax-only', header])
        if test.returncode:
            # A declaration with unresolved IDA types must not poison all methods.
            # Leave it unresolved. No fallbacks or return-type substitutions.
            for _ in range(5):
                errors = {int(i) for i in re.findall(r'\.h:(\d+):\d+: error:', test.stdout)}
                if not errors:
                    raise RuntimeError(test.stdout[:300])
                lines = header.read_text(encoding='utf8').splitlines()
                header.write_text(
                    '\n'.join(v for j, v in enumerate(lines, 1) if j not in errors) + '\n',
                    encoding='utf8',
                    newline='\n',
                )
                test = cc.invoke([*compiler, '-fsyntax-only', header])
                if not test.returncode:
                    break
            else:
                raise RuntimeError(f'Invalid header {header}')
        fingerprint = hashlib.sha256(header.read_bytes() + chunk.read_bytes())
        for filename in (cc.INCLUDE / 'kernels.h', cc.INCLUDE / 'pfz_ida.hpp'):
            fingerprint.update(filename.read_bytes())
        fingerprint.update(str(compiler).encode())
        stamp = OUT / 'arm64' / (key + '.sha256')
        fresh = stamp.is_file() and stamp.read_text() == fingerprint.hexdigest()
        cc.compile_chunk(key, [*compiler, '-include', header], refresh=not fresh)
        stamp.write_text(fingerprint.hexdigest())
        states = json.loads((OUT / 'arm64' / (key + '.json')).read_text())
        counts.update(r['status'] for r in states.values())
        accepted = (OUT / 'arm64' / (key + '.c')).read_text(encoding='utf8')
        # Compare each compiled body with the original text byte-for-byte.
        wanted = cc.emit(
            {rva: v['c'] for rva, v in functions.items() if states[str(rva)]['status'] == 'object'}
        )
        if accepted != wanted:
            raise RuntimeError(f'Changed method body in {key}')
        if index % 60 == 0:
            print(index, dict(counts), flush=True)
    if len(expected) != sum(counts.values()):
        raise RuntimeError('Address coverage mismatch')
    listed = json.loads((ROOT / 'dump/script.json').read_text(encoding='utf-8-sig'))['Addresses']
    if not set(listed).issubset(expected):
        raise RuntimeError('Missing one or more Il2CppDumper addresses')
    rsp = OUT / 'objects.rsp'
    rsp.write_text(''.join(p + '\n' for p in object_list(llvm)))
    # ld -r preserves relocations. The strict .so link is an independent gate.
    reloc = OUT / 'GameAssembly.arm64.o'
    result = cc.invoke([llvm / 'ld.lld.exe', '-r', '@objects.rsp', '-o', reloc])
    (OUT / 'reloc.log').write_text(result.stdout)
    if result.returncode:
        raise RuntimeError('Relocatable link failed')
    library = OUT / 'libGameAssembly.so'
    library.unlink(missing_ok=True)
    result = cc.invoke(
        [
            llvm / 'clang++.exe',
            '--target=aarch64-linux-android34',
            '-nostdlib++',
            '-shared',
            '-Wl,--no-undefined,--error-limit=0,-z,max-page-size=16384',
            reloc,
            '-o',
            library,
        ]
    )
    (OUT / 'link.log').write_text(result.stdout, encoding='utf8')
    unresolved = cc.invoke([llvm / 'llvm-nm.exe', '--undefined-only', '--demangle', reloc])
    if unresolved.returncode:
        raise RuntimeError('Unable to enumerate unresolved dependencies')
    (OUT / 'undefined.txt').write_text(unresolved.stdout, encoding='utf8')
    by_group = {'methods': Counter(), 'invokers': Counter(), 'runtime': Counter()}
    with (OUT / 'results.tsv').open('w', encoding='utf8', newline='\n') as f:
        print('RVA\tgroup\tstatus\tjumpout\tdiagnostic', file=f)
        other = {r['rva'] for r in records([ROOT / 'dependencies/runtime.jsonl'])}
        for p in sorted((OUT / 'arm64').glob('*.json')):
            for addr, row in json.loads(p.read_text()).items():
                rva = int(addr)
                group = 'methods' if rva >= 0x3F7000 else 'runtime' if rva in other else 'invokers'
                by_group[group][row['status']] += 1
                print(f"0x{rva:08X}\t{group}\t{row['status']}\t{int(row['partial'])}\t{row['error']}", file=f)
    summary = {
        'groups': by_group,
        'unresolved': len(unresolved.stdout.splitlines()),
        'native_link': not result.returncode,
        'verified_unmodified': counts['object'],
    }
    (OUT / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
