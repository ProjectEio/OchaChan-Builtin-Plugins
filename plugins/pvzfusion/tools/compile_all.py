"""Direct Android compilation of local IDA output, retaining failures per address."""

import argparse
import concurrent.futures
import hashlib
import json
import re
import subprocess
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
INCLUDE = HERE.parent / 'include'
WORK = HERE.parents[2] / 'build/pvzfusion/full'
DIAG = re.compile(r'pf_([A-F0-9]{8})\.c:(\d+):\d+: (?:fatal )?error: (.+)')
FLAGS = [
    '--target=aarch64-linux-android34',
    '-std=gnu++20',
    '-x',
    'c++',
    '-fms-extensions',
    '-fno-exceptions',
    '-fno-rtti',
    '-fno-strict-aliasing',
    '-fPIC',
    '-ffunction-sections',
    '-fdata-sections',
    '-O1',
    '-w',
    '-ferror-limit=0',
    '-fno-color-diagnostics',
    '-fno-caret-diagnostics',
]


def invoke(cmd):
    return subprocess.run(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        encoding='utf8',
        errors='replace',
        cwd=WORK,
        check=False,
    )


def emit(rows):
    return ''.join(f'#line 1 "pf_{rva:08X}.c"\n{body}\n\n' for rva, body in rows.items())


def compile_chunk(key, compiler, *, refresh=False):
    folder = WORK / 'arm64'
    destination = folder / (key + '.json')
    if destination.exists() and not refresh:
        return
    records = [json.loads(s) for s in (WORK / 'c' / (key + '.jsonl')).read_text(encoding='utf8').splitlines()]
    rows = {r['rva']: r['c'] for r in records if 'c' in r}
    meta = {
        r['rva']: {
            'error': r.get('error', ''),
            'partial': r.get('partial', False),
            'status': 'decompile_failed' if 'error' in r else 'pending',
        }
        for r in records
    }
    source = WORK / 'source' / (key + '.c')
    source.write_text(emit(rows), encoding='utf-8', newline='\n')
    accepted = folder / (key + '.c')
    obj = folder / (key + '.o')
    log = folder / (key + '.log')
    log.write_text('', encoding='utf-8')
    # First send every exported body to the compiler. Retry the unmodified
    # survivors as a new translation unit. Never substitute implementations.
    unit = source
    while rows:
        result = invoke([*compiler, '-c', unit, '-o', obj])
        if not result.returncode:
            if unit == source:
                accepted.write_bytes(source.read_bytes())
            for rva in rows:
                meta[rva]['status'] = 'object'
            break
        with log.open('a', encoding='utf8') as stream:
            stream.write(result.stdout)
        failed = {}
        for m in DIAG.finditer(result.stdout):
            rva = int(m[1], 16)
            if rva in rows:
                failed.setdefault(rva, m[3][:240])
        if not failed:
            raise RuntimeError(f'Unattributed compiler error for {key}: see {log}')
        for rva, reason in failed.items():
            meta[rva].update(status='compile_failed', error=reason)
            del rows[rva]
        accepted.write_text(emit(rows), encoding='utf8', newline='\n')
        unit = accepted
    if not rows:
        obj.unlink(missing_ok=True)
        accepted.write_bytes(b'')
    tmp = destination.with_suffix('.tmp')
    tmp.write_text(json.dumps(meta), encoding='utf-8')
    tmp.replace(destination)


def main():
    global WORK
    parser = argparse.ArgumentParser()
    parser.add_argument('--llvm', type=Path, required=True, help='NDK llvm bin directory')
    parser.add_argument('--ida', type=Path, required=True, help='Local IDA installation directory')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--follow', action='store_true')
    parser.add_argument('--invokers', action='store_true')
    args = parser.parse_args()
    if args.invokers:
        WORK = WORK.parent / 'invokers'
    folder = WORK / 'arm64'
    folder.mkdir(exist_ok=True)
    (WORK / 'source').mkdir(exist_ok=True)
    compiler = [
        args.llvm.resolve() / 'clang++.exe',
        *FLAGS,
        '-I',
        INCLUDE,
        '-I',
        args.ida.resolve() / 'include',
        '-include',
        'pfz_ida.hpp',
    ]
    test = invoke([*compiler, '-fsyntax-only', WORK.parent / 'ida/column.c'])
    if test.returncode:
        raise RuntimeError('Check NDK and Hex-Rays headers: ' + test.stdout[:500])
    count = json.loads((WORK / 'manifest.json').read_text())['chunks']
    finished = set()
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        while True:
            ready = sorted({p.stem for p in (WORK / 'c').glob('*.jsonl')} - finished)
            for _ in pool.map(lambda k: compile_chunk(k, compiler), ready):
                pass
            finished.update(ready)
            if not args.follow or len(finished) == count:
                break
            time.sleep(2)
    print(f'Compiled {len(finished)} / {count} batches')
    if len(finished) == count:
        report(args.llvm.resolve())


def report(llvm):
    folder = WORK / 'arm64'
    summary = {'object': 0, 'compile_failed': 0, 'decompile_failed': 0, 'partial': 0}
    states = {}
    with (WORK / 'results.tsv').open('w', encoding='utf8', newline='\n') as out:
        print('RVA\tstatus\tjumpout\tdiagnostic', file=out)
        for file in sorted(folder.glob('*.json')):
            for rva, row in json.loads(file.read_text()).items():
                if int(rva) in states:
                    raise ValueError(f'Duplicate RVA {rva}')
                status = row['status']
                states[int(rva)] = status
                summary[status] += 1
                summary['partial'] += int(row['partial'])
                print(f"0x{int(rva):08X}\t{status}\t{int(row['partial'])}\t{row['error']}", file=out)
    script = (WORK.parent / 'dump/script.json').read_bytes()
    info = json.loads((WORK / 'manifest.json').read_text())
    if info['script'] != hashlib.sha256(script).hexdigest():
        raise ValueError('Script metadata changed during export')
    document = json.loads(script.decode('utf-8-sig'))
    methods = document['ScriptMethod']
    if WORK.name == 'invokers':
        other = sorted(set(document['Addresses']) - {m['Address'] for m in methods})
        methods = [{'Address': rva, 'Name': ''} for rva in other]
    if {m['Address'] for m in methods if m['Address']} != states.keys():
        raise ValueError('Results do not cover every IL2CPP method address')
    with (WORK / 'methods.tsv').open('w', encoding='utf8', newline='\n') as out:
        print('RVA\tstatus\tmethod', file=out)
        for m in methods:
            print(f"0x{m['Address']:08X}\t{states[m['Address']]}\t{m['Name']}", file=out)
    rsp = WORK / 'objects.rsp'
    rsp.write_text(''.join(f'arm64/{p.name}\n' for p in sorted(folder.glob('*.o'))))
    # Fail strictly at the native link boundary. No dummy externs or trap stubs.
    lib = WORK / 'libpvzfusion_methods.so'
    lib.unlink(missing_ok=True)
    link = invoke(
        [
            llvm / 'clang++.exe',
            '--target=aarch64-linux-android34',
            '-shared',
            '-Wl,--no-undefined,--error-limit=0,-z,max-page-size=16384',
            '-Wl,-soname,libpvzfusion_methods.so',
            '-nostdlib++',
            '@objects.rsp',
            '-o',
            lib,
        ]
    )
    (WORK / 'link.log').write_text(link.stdout, encoding='utf-8')
    summary['linked_objects'] = not link.returncode
    summary['complete'] = summary['object'] == len(states) and not summary['partial'] and not link.returncode
    (WORK / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    main()
