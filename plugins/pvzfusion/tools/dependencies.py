"""Collect original native helper declarations from IDA, without substitute bodies."""

import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = HERE.parents[2] / 'build/pvzfusion'
DEP = BASE / 'dependencies'


def main(ida):
    DEP.mkdir(exist_ok=True)
    symbols = re.compile(rb'(?:sub|unk|loc)_18([0-9A-F]{7})\b')
    targets = set()
    for tree in ['full', 'invokers']:
        for chunk in (BASE / tree / 'source').glob('*.c'):
            for match in symbols.findall(chunk.read_bytes()):
                target = int(match, 16)
                if 0x1000 <= target < 0x3F7000:
                    targets.add(target)
    all_addr = json.loads((BASE / 'dump/script.json').read_text(encoding='utf-8-sig'))['Addresses']
    targets.difference_update(all_addr)
    # Retry only failed entries in a fresh database with the helpers analyzed.
    ordered = sorted(all_addr)
    stop = dict(zip(ordered, ordered[1:] + [0x2BFC000], strict=True))
    retry = {}
    for chunk in (BASE / 'full/arm64').glob('*.json'):
        for key, row in json.loads(chunk.read_text()).items():
            if row['status'] == 'decompile_failed':
                retry[int(key)] = stop[int(key)]
    (DEP / 'retry.json').write_text(json.dumps(retry))
    (DEP / 'targets.json').write_text(json.dumps(sorted(targets)))
    db = DEP / 'runtime.i64'
    shutil.copyfile(BASE / 'ida/fusion.i64', db)
    script = HERE / 'ida_dependencies.py'
    subprocess.run(
        [ida, '-A', '-a', f'-L{DEP / "ida.log"}', f'-S"{script}"', db],
        cwd=DEP,
        check=True,
        stdout=subprocess.DEVNULL,
    )
    print('Native helper requests', len(targets))


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
