"""Run bounded parallel IDA retries, then verify every incremental link and rebuild the test SO."""

import argparse
import json
import re
from pathlib import Path

import closed
import compile_all as cc
import data_link
import gaps
import link_gaps
import resolve


def validate(llvm, count):
    initial = gaps.inputs()
    before = initial
    status = []
    recovered = set()
    causes = {}
    for n in range(1, count + 1):
        root = gaps.stage(n)
        cc.WORK = root
        added = set(
            data_link.checked(
                [llvm / 'llvm-nm.exe', '--defined-only', '-g', '-j', 'recovered.o']
            ).splitlines()
        )
        raw = (root / 'expanded/link.log').read_text(encoding='utf8')
        missing = set(re.findall(r'^ld.lld: error: undefined symbol: (\S+)', raw, re.M))
        if (
            added != before - missing
            or recovered & added
            or missing != set((root / 'expanded/missing-symbols.txt').read_text().splitlines())
        ):
            raise RuntimeError(f'Inconsistent linker inputs at pass {n}')
        for line in (root / 'results.tsv').read_text(encoding='utf8').splitlines()[1:]:
            _, sym, _, diagnostic = line.split('\t', 3)
            causes[sym] = diagnostic
        for obj in (root / 'objects.rsp').read_text().splitlines():
            key = Path(obj).stem
            rows = resolve.records([root / 'c' / f'{key}.jsonl'])
            state = json.loads((root / 'arm64' / f'{key}.json').read_text())
            exact = cc.emit(
                {row['rva']: row['c'] for row in rows if state[str(row['rva'])]['status'] == 'object'}
            )
            if exact != (root / 'arm64' / f'{key}.c').read_text(encoding='utf8'):
                raise RuntimeError(f'Body verification failed at pass {n}, unit {key}')
        status.append([n, len(before), len(added), len(missing - before), len(missing)])
        recovered.update(added)
        before = missing
    root = gaps.stage(count)
    # Re-run the final strict link instead of trusting an earlier success or failure.
    data_link.link(llvm, root / 'expanded', root / 'expanded.o')
    if before != set((root / 'expanded/missing-symbols.txt').read_text().splitlines()):
        raise RuntimeError('Strict relink changed the outstanding symbols')
    cc.WORK = root
    defined = set(
        data_link.checked([llvm / 'llvm-nm.exe', '--defined-only', '-g', '-j', 'expanded.o']).splitlines()
    )
    if not recovered <= defined or defined & before:
        raise RuntimeError('Missing original or conflicting definition')
    closed.link(llvm, root / 'expanded.o')
    with (gaps.OUT / 'outstanding.tsv').open('w', encoding='utf8', newline='\n') as stream:
        print('symbol\torigin\tlast diagnostic', file=stream)
        for name in sorted(before):
            print(
                name,
                'initial' if name in initial else 'downstream',
                causes.get(name, 'unresolved dependency'),
                sep='\t',
                file=stream,
            )
    result = {
        'stages': status,
        'recovered': len(recovered),
        'initial_resolved': len(initial - before),
        'remaining_original': len(before & initial),
        'downstream': len(before - initial),
        'remaining': len(before),
        'directory': (root / 'expanded').relative_to(gaps.OUT).as_posix(),
    }
    (gaps.OUT / 'verified.json').write_text(json.dumps(result, indent=2))
    print(result, flush=True)


def run(llvm, ida, workers):
    gaps.OUT.mkdir(exist_ok=True)
    gaps.collect()
    count = 0
    for n in range(1, 8):
        if n != 5:
            if not gaps.export(ida, workers if n <= 3 else min(workers, 2), n=n):
                break
            if n == 1 and (gaps.OUT / 'native.jsonl').exists():
                gaps.export(ida, 1, native=True)
        if not link_gaps.compile_pass(llvm, ida.parent, workers, n):
            break
        count = n
        if not (gaps.stage(n) / 'expanded/missing-symbols.txt').stat().st_size:
            break
    if not count:
        raise RuntimeError('No linkable additional definitions')
    validate(llvm, count)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--llvm', type=Path, required=True)
    parser.add_argument('--ida', type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--verify', type=int, help='Recheck N existing rounds without another IDA export')
    args = parser.parse_args()
    path = args.llvm.resolve(strict=True)
    if args.verify:
        validate(path, args.verify)
    elif args.ida and args.jobs > 0:
        run(path, args.ida.resolve(strict=True), args.jobs)
    else:
        parser.error('Supply --ida and positive --jobs, or use --verify N')
