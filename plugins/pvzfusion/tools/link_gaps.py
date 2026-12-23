"""Compile original IDA bodies under the calling units' declarations. Recount actual imports."""

import concurrent.futures
import json
import re
import sys
import time
from collections import Counter
from pathlib import Path

import compile_all as cc
import data_link
import gaps
import resolve

ROOT = gaps.OUT
PRIOR = gaps.PRIOR
BASE = gaps.BASE
ALIAS = re.compile(r'\b(pg(?:slot)?_([0-9A-F]{8})|unk_(18[A-F0-9]{7}))\b')


def prepare(rows, decls, compiler):
    original = {}
    for h in sorted((PRIOR / 'headers').glob('*.h')):
        for line in h.read_text(encoding='utf8').splitlines():
            if line.startswith('extern '):
                continue
            m = resolve.DECL.search(line)
            if m:
                original[m[1]] = line
    # Only allow aliases that can be matched by address, never guessed function bodies.
    for a, head in decls.items():
        m = gaps.FUNC.search(head)
        if m and m[1] == f'sub_{BASE + a:X}' and resolve.declaration(head):
            original.setdefault(m[1], head + ';')
    text = '\n'.join(r.get('c', '') for r in rows)
    tokens = set(resolve.SYMBOL.findall(text))
    # The earlier no-argument, void declaration was IDA's unresolved
    # jump thunk. Its callers use the pointer-sized result of this helper.
    original['sub_18036FA80'] = '__int64 __fastcall sub_18036FA80(void *);'
    original['sub_1802F8F60'] = '__int64 __fastcall sub_1802F8F60(void *);'
    original['sub_1803F79A0'] = 'void sub_1803F79A0(void);'
    original['mono_object_unbox_internal'] = decls[0x324B50] + ';'
    tokens.update(('mono_object_unbox_internal', 'sub_1803F79A0', 'sub_1802F8F60'))
    aliases = {}
    for name, pg, unk in set(ALIAS.findall(text)):
        a = int(pg, 16) if pg else int(unk, 16) - BASE
        if name.startswith('pgslot_'):
            target = f'qword_{BASE + a:X}'
        elif a in (0x3F79A0, 0x2F8F60):
            target = f'sub_{BASE + a:X}'
        elif a in decls:
            m = gaps.FUNC.search(decls[a])
            if not m:
                continue
            target = m[1]
            if target != f'sub_{BASE + a:X}' and not target.startswith('il2cpp_'):
                continue
        else:
            continue
        tokens.add(target)
        aliases[name] = target
    header = ROOT / 'imports.h'
    resolve.emit_header(header, tokens, original)
    for _ in range(5):
        ret = cc.invoke([*compiler, '-fsyntax-only', header])
        if ret.returncode == 0:
            break
        excluded = {int(x) for x in re.findall(r'imports.h:(\d+):\d+: error:', ret.stdout)}
        if not excluded:
            raise RuntimeError(ret.stdout[:450])
        lines = header.read_text(encoding='utf8').splitlines()
        header.write_text(
            ''.join(line + '\n' for i, line in enumerate(lines, 1) if i not in excluded), encoding='utf8'
        )
    else:
        raise ValueError('Bad imports.h')
    with header.open('a', encoding='utf8', newline='\n') as f:
        for name, target in sorted(aliases.items()):
            print(f'#define {name} {target}', file=f)
    return header


def abi_candidates(prior):
    missing = set((prior / 'expanded/missing-symbols.txt').read_text().splitlines())
    selected = {}
    for i in range(1, 5):
        folder = gaps.stage(i)
        take = set()
        for line in (folder / 'results.tsv').read_text(encoding='utf8').splitlines()[1:]:
            addr, name, _, error = line.split('\t', 3)
            if name in missing and any(
                s in error
                for s in (
                    'pointer to integer conversion assigning',
                    'COERCE',
                    '_mm_',
                    'DWORD1',
                    'DWORD2',
                    'definition is not allowed',
                )
            ):
                take.add(int(addr, 16))
        for row in resolve.records(sorted((folder / 'c').glob('0*.jsonl'))):
            if row['rva'] in take and row.get('c'):
                selected[row['rva']] = row
    return selected


def check_lp64(compiler, path):
    # No blanket integer-conversion waiver. Only accept diagnostics about
    # storing an object address in an unsigned 64-bit slot, never a call,
    # return, narrowed pointer or integer-to-pointer conversion.
    result = cc.invoke([*compiler, '-fsyntax-only', path])
    warnings = []
    for line in result.stdout.splitlines():
        if 'warning:' not in line:
            continue
        if (
            "incompatible pointer to integer conversion assigning to 'uint64' (aka 'unsigned long long') from "
            not in line
            or '[-Wint-conversion]' not in line
        ):
            raise ValueError(line[:230])
        warnings.append(line)
    if result.returncode:
        raise RuntimeError(result.stdout[:360])
    path.with_suffix('.lp64').write_text('\n'.join(warnings), encoding='utf8')


def compile_pass(llvm, ida, workers, n=1):
    global ROOT
    wave = n > 1
    plan = gaps.stage(max(1, n - 1))
    ROOT = gaps.stage(n)
    ROOT.mkdir(exist_ok=True)
    cc.WORK = ROOT
    for folder in ('arm64', 'source', 'c'):
        (ROOT / folder).mkdir(exist_ok=True)
    old, decls = gaps.tables()
    if n == 5:
        retried = abi_candidates(plan)
        old = {a: r['c'] for a, r in retried.items()}
    elif wave:
        old = {int(k): v for k, v in json.loads((ROOT / 'wave-input.json').read_text()).items()}
        retried = {r['rva']: r for r in resolve.records([ROOT / 'wave.jsonl'])}
    else:
        retried = {r['rva']: r for r in resolve.records([ROOT / 'reanalyzed.jsonl'])}
        if (ROOT / 'native.jsonl').exists():
            retried.update({r['rva']: r for r in resolve.records([ROOT / 'native.jsonl'])})
    if set(retried) != set(old):
        raise ValueError('Incomplete reanalysis')
    flags = ['-std=gnu11' if x == '-std=gnu++20' else 'c' if x == 'c++' else x for x in cc.FLAGS if x != '-w']
    compiler = [
        llvm / 'clang.exe',
        *flags,
        '-I',
        cc.INCLUDE,
        '-I',
        ida / 'include',
        '-Wno-everything',
        '-Werror=implicit-function-declaration',
        '-Werror=incompatible-pointer-types',
        '-Werror=int-conversion',
        '-Werror=return-type',
        '-Werror=uninitialized',
        '-include',
        'pfz_ida.hpp',
        '-include',
        'pfz_vectors.h',
    ]
    first = list(retried.values())
    second = [
        {'rva': a, 'c': body, 'partial': False}
        for a, body in old.items()
        if 'JUMPOUT(' not in body and n != 5
    ]
    header = prepare(first + second, decls, compiler)
    compiler.extend(['-include', header])
    if n >= 5:
        compiler.extend(['-include', 'pfz_gap.h'])
    if n == 5:
        compiler.extend(['-Wint-conversion', '-Wno-error=int-conversion'])
    states = {}
    names = {}
    objects = []

    def chunk(job):
        key, rs = job
        path = ROOT / 'c' / (key + '.jsonl')
        with path.open('w', encoding='utf8', newline='\n') as f:
            for row in rs:
                if row.get('partial'):
                    row = {'rva': row['rva'], 'error': 'IDA JUMPOUT', 'partial': True}
                elif '__asm' in row.get('c', ''):
                    row = {'rva': row['rva'], 'error': 'x64 inline assembly'}
                print(json.dumps(row), file=f)
        if n == 5:
            check = path.with_suffix('.c')
            check.write_text(cc.emit({r['rva']: r['c'] for r in rs}), encoding='utf8', newline='\n')
            ret = cc.invoke([*compiler, '-fsyntax-only', check])
            rejected = set()
            for line in ret.stdout.splitlines():
                if 'warning:' not in line:
                    continue
                if (
                    "incompatible pointer to integer conversion assigning to 'uint64' (aka 'unsigned long long') from "
                    in line
                    and '[-Wint-conversion]' in line
                ):
                    continue
                m = re.match(r'pf_([0-9A-F]+)\.c:', line)
                if not m:
                    raise ValueError(line[:200])
                rejected.add(int(m[1], 16))
            if rejected:
                with path.open('w', encoding='utf8', newline='\n') as f:
                    for row in rs:
                        if row['rva'] in rejected:
                            row = {'rva': row['rva'], 'error': 'unsupported conversion'}
                        print(json.dumps(row), file=f)
        cc.compile_chunk(key, compiler, refresh=True)
        path = ROOT / 'arm64' / key
        if n == 5:
            check_lp64(compiler, path.with_suffix('.c'))
        statuses = json.loads(path.with_suffix('.json').read_text())
        selected = {r['rva']: r['c'] for r in rs if statuses[str(r['rva'])]['status'] == 'object'}
        if cc.emit(selected) != path.with_suffix('.c').read_text(encoding='utf8'):
            raise ValueError('Changed original IDA body')
        return key, statuses, selected

    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        for i, items in enumerate((first, second)):
            items = [r for r in items if r['rva'] not in names]
            jobs = [(f'{i}{j // 160:03d}', items[j : j + 160]) for j in range(0, len(items), 160)]
            for key, status, accepted in pool.map(chunk, jobs):
                if accepted:
                    objects.append('arm64/' + key + '.o')
                for k, r in status.items():
                    if not i or r['status'] == 'object':
                        states[int(k)] = r
                for a in accepted:
                    names[a] = gaps.FUNC.search(decls[a])[1]
            print('Compiler pass', i + 1, len(names), 'accepted', flush=True)
    with (ROOT / 'results.tsv').open('w', encoding='utf8', newline='\n') as f:
        print('rva\tsymbol\tstatus\tdiagnostic', file=f)
        for a, r in sorted(states.items()):
            print(hex(a), gaps.FUNC.search(decls[a])[1], r['status'], r['error'], sep='\t', file=f)
    if not objects:
        return False
    (ROOT / 'objects.rsp').write_text('\n'.join(objects) + '\n')
    checked = data_link.checked
    checked([llvm / 'ld.lld.exe', '-r', '@objects.rsp', '-o', 'recovered.o'])
    actual = set(checked([llvm / 'llvm-nm.exe', '-g', '--defined-only', '-j', 'recovered.o']).splitlines())
    if actual != set(names.values()):
        raise ValueError('Method definition does not match its original symbol')
    parent = plan / 'expanded.o' if wave else PRIOR / 'GameAssembly.arm64.o'
    checked([llvm / 'ld.lld.exe', '-r', parent, 'recovered.o', '-o', 'expanded.o'])
    data_link.link(llvm, ROOT / 'expanded', ROOT / 'expanded.o')
    missing = set((ROOT / 'expanded/missing-symbols.txt').read_text().splitlines())
    before = set((plan / 'expanded/missing-symbols.txt').read_text().splitlines()) if wave else gaps.inputs()
    extra = missing - before
    left = missing & before
    if before - left != actual:
        raise ValueError('Import and definition sets differ')
    counts = {
        'previous': len(before),
        'recovered': len(actual),
        'remaining_original': len(left),
        'introduced': len(extra),
        'remaining': len(missing),
        'initial_resolved': len(gaps.inputs() - missing),
        'new_total': len(missing - gaps.inputs()),
    }
    for filename, symbols in (('new', extra), ('remaining', left), ('recovered', actual)):
        (ROOT / (filename + '.txt')).write_text(''.join(x + '\n' for x in sorted(symbols)))
    (ROOT / 'summary.json').write_text(json.dumps(counts, indent=2))
    print(counts)
    print(Counter(r['error'][:58] for r in states.values() if r['error']).most_common(8))
    return True


if __name__ == '__main__':
    start = time.monotonic()
    compile_pass(
        Path(sys.argv[1]).resolve(),
        Path(sys.argv[2]).resolve(),
        int(sys.argv[3]),
        int(sys.argv[sys.argv.index('--round') + 1]) if '--round' in sys.argv else 1,
    )
    print('Elapsed seconds', round(time.monotonic() - start, 1))
