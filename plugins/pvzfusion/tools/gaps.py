"""Re-analyze only the undefined function frontier, preserving the caller's ABI."""

import concurrent.futures
import json
import re
import shutil
import struct
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

import resolve
from all import DLL, HERE, WORK
from data_link import BASE, Image

OUT = WORK / 'accelerated'
PRIOR = WORK / 'resolved'
CODE = re.compile(r'\b(?:sub|unk|qword)_(18[A-F0-9]{7})\b')
FUNC = re.compile(r'\b((?:sub_18[A-F0-9]{7}|il2cpp_\w+|pf_\w+))\(')
NATIVE = {0x36FA60: '__int64 __fastcall F(void *)', 0x36FA80: '__int64 __fastcall F(void *)'}
ALIASES = {
    '_QWORD': 'unsigned __int64',
    '_DWORD': 'unsigned int',
    '_WORD': 'unsigned short',
    '_BYTE': 'unsigned char',
    '_OWORD': 'unsigned __int128',
    '_BOOL8': '__int64',
    '_BOOL4': 'int',
    '_BOOL1': 'char',
}


def inputs():
    return set((WORK / 'mapped/missing-symbols.txt').read_text().splitlines())


def collect():
    names = inputs()
    bodies = {}
    declarations = {}
    for r in resolve.records(sorted((PRIOR / 'c').glob('*.jsonl'))):
        if not r.get('c'):
            continue
        a = r['rva']
        head = ' '.join(s for s in r['c'].partition('{')[0].strip().splitlines() if not s.startswith('//'))
        if len(head) > 1800 or '(' not in head:
            continue
        declarations[a] = head
        m = FUNC.search(head)
        if m and m[1] in names:
            bodies[a] = r['c']
    (OUT / 'inspect.json').write_text(json.dumps(bodies))
    (OUT / 'decl.json').write_text(json.dumps(declarations))


def tables():
    bodies = {int(k): v for k, v in json.loads((OUT / 'inspect.json').read_text()).items()}
    decls = {int(k): v for k, v in json.loads((OUT / 'decl.json').read_text()).items()}
    if {FUNC.search(decls[a])[1] for a in bodies} != inputs():
        raise ValueError('Cached addresses do not match the outstanding symbols')
    return bodies, decls


def prototype(a, decl):
    m = FUNC.search(decl)
    if not m or not decl.endswith(')') or m[1].startswith('pf_'):
        return None
    if not (m[1] == f'sub_{BASE + a:X}' or m[1].startswith('il2cpp_')):
        return None
    proto = NATIVE.get(a, decl.replace(m[1] + '(', 'F('))
    proto = re.sub(r'\s*\ba\d+\b', '', proto)
    proto = re.sub(r'\b_[A-Z]+\d*\b', lambda m: ALIASES.get(m[0], m[0]), proto)
    proto = proto.replace('()', '(void)')
    return proto.replace('F(', f'pg_{a:08X}(') + ';'


def stage(n):
    return OUT if n == 1 else OUT / ('wave' if n == 2 else f'wave{n}')


def downstream(bodies, decls, n):
    prior = stage(n - 1)
    selected = {
        int(s[4:], 16) - BASE for s in (prior / 'new.txt').read_text().splitlines() if s.startswith('sub_')
    }
    if (prior / 'deferred.json').is_file():
        selected.update(int(k) for k in json.loads((prior / 'deferred.json').read_text()))
    selected = {a for a in selected if prototype(a, decls.get(a, ''))}
    more = {}
    for line in (OUT / 'results.tsv').read_text(encoding='utf8').splitlines()[1:] if n == 2 else ():
        key, _, status, error = line.split('\t', 3)
        if status == 'object' or not any(
            x in error
            for x in (
                'argument',
                'implicit',
                'undeclared',
                'uninitialized',
                'definition is not allowed',
                'incompatible type',
            )
        ):
            continue
        a = int(key, 16)
        if a >= 0x3F7000:
            more[a] = bodies[a]
    for path in sorted((PRIOR / 'c').glob('*.jsonl')):
        for line in path.open(encoding='utf8'):
            m = re.match(r'\{"rva": (\d+),', line)
            if m and int(m[1]) in selected:
                r = json.loads(line)
                if 'c' in r:
                    more[r['rva']] = r['c']
    if n >= 3:
        # First process calls whose downstream declarations are already
        # in the linker graph. Keep deferred methods visible as imports.
        known = set((prior / 'expanded/missing-symbols.txt').read_text().splitlines())
        for index in range(1, n):
            known.update((stage(index) / 'recovered.txt').read_text().splitlines())
        for line in (PRIOR / 'results.tsv').read_text(encoding='utf8').splitlines()[1:]:
            if '\tobject\t' in line:
                known.add(f"sub_{BASE + int(line.split()[0], 16):X}")
        pending = {}
        for a, src in more.items():
            refs = {f'sub_{x}' for x in CODE.findall(src) if int(x, 16) < 0x182BFC000}
            if len(refs - known) > 1:
                pending[a] = len(refs - known)
        for a in pending:
            del more[a]
        (stage(n) / 'deferred.json').write_text(json.dumps(pending))
    (stage(n) / 'wave-input.json').write_text(json.dumps(more))
    return more


def export(ida, workers, native=False, n=1):
    start = time.monotonic()
    bodies, decls = tables()
    doc = json.loads((WORK / 'dump/script.json').read_text(encoding='utf-8-sig'))
    order = sorted(doc['Addresses'])
    ends = dict(zip(order, order[1:] + [0x2BFC000], strict=True))
    # Non-IL2CPP helpers have no Dumper end RVA. Use the Windows x64
    # unwind function bounds rather than a fixed instruction window.
    image = Image(WORK / 'fixture/data' / DLL)
    _, size, offset, _ = image.sections[b'.pdata']
    ends.update(
        {
            a: b
            for a, b, _ in struct.iter_unpack('<III', image.buf[offset : offset + size])
            if a < 0x3F7000 and b > a
        }
    )
    stem = 'native' if native else 'ida'
    wave = n > 1
    stage(n).mkdir(exist_ok=True)
    if wave:
        stem = 'wave'
        bodies = downstream(bodies, decls, n)
        print('Additional requests', len(bodies), flush=True)
        if not bodies:
            return False
    if native:
        bodies = {a: b for a, b in bodies.items() if a < 0x3F7000}
    meta = {r['Address'] for t in ('ScriptMetadata', 'ScriptMetadataMethod', 'ScriptString') for r in doc[t]}
    workers = min(workers, len(bodies))
    groups = [[] for _ in range(workers)]
    size = [0] * workers
    for a in sorted(bodies, key=lambda x: -len(bodies[x])):
        k = size.index(min(size))
        groups[k].append(a)
        size[k] += len(bodies[a])

    def worker(i):
        group = sorted(groups[i])
        folder = stage(n) / f'{stem}-{i}'
        folder.mkdir(exist_ok=True)
        refs = Counter(int(s, 16) - BASE for a in group for s in CODE.findall(bodies[a]))
        selected = set(group) | {a for a, n in refs.items() if wave or n >= 2 or a in bodies or a < 0x3F7000}
        types = {a: p for a in sorted(selected) if (p := prototype(a, decls.get(a, '')))}
        job = {
            'targets': [(a, ends.get(a, a + 12)) for a in group],
            'decls': types,
            'slots': sorted(set(refs) & meta),
        }
        (folder / 'job.json').write_text(json.dumps(job))
        db = folder / 'gap.i64'
        shutil.copyfile(WORK / 'ida/fusion.i64', db)
        print(i, 'IDA requests', len(group), 'types', len(types), 'metadata', len(job['slots']), flush=True)
        subprocess.run(
            [ida, '-A', '-a', f'-L{folder / "ida.log"}', f'-S"{HERE / "ida_gap.py"}"', db],
            check=True,
            cwd=folder,
            stdout=subprocess.DEVNULL,
        )
        print(i, 'IDA complete', round(time.monotonic() - start, 1), flush=True)
        db.unlink(missing_ok=True)

    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        list(pool.map(worker, range(workers)))
    records = list(resolve.records([stage(n) / f'{stem}-{i}/output.jsonl' for i in range(workers)]))
    if len(records) != len(bodies) or {r['rva'] for r in records} != set(bodies):
        raise ValueError('Bad coverage')
    dest = 'wave.jsonl' if wave else 'native.jsonl' if native else 'reanalyzed.jsonl'
    with (stage(n) / dest).open('w', encoding='utf8', newline='\n') as f:
        for r in sorted(records, key=lambda r: r['rva']):
            print(json.dumps(r), file=f)
    print(
        'Re-analyzed',
        len(records),
        'partial',
        sum(bool(r.get('partial')) for r in records),
        'failed',
        sum('error' in r for r in records),
        flush=True,
    )
    return True


if __name__ == '__main__':
    OUT.mkdir(exist_ok=True)
    if '--cached-plan' not in sys.argv:
        collect()
    export(
        Path(sys.argv[1]).resolve(),
        int(sys.argv[2]),
        '--native' in sys.argv,
        int(sys.argv[sys.argv.index('--round') + 1]) if '--round' in sys.argv else 1,
    )
