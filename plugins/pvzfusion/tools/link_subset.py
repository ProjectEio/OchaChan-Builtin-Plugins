"""Link only complete, independently compilable IDA exports. No synthetic symbols."""

import json
import subprocess
import sys
from pathlib import Path

BASE = Path(__file__).resolve().parents[3] / 'build/pvzfusion'


def link(llvm):
    response = []
    count = 0
    for family in ('full', 'invokers'):
        path = BASE / family
        for state in sorted((path / 'arm64').glob('*.json')):
            rows = json.loads(state.read_text())
            objects = [row for row in rows.values() if row['status'] == 'object']
            if any(row['partial'] for row in objects):
                raise RuntimeError(f'Unexpected partial IDA function in {state}')
            if objects:
                response.append(state.with_suffix('.o').relative_to(BASE).as_posix())
                count += len(objects)
    if not count:
        raise RuntimeError('No compiled functions')
    (BASE / 'direct.rsp').write_text('\n'.join(response) + '\n')
    lib = 'libpvzfusion_direct.so'
    subprocess.run(
        [
            llvm / 'clang++.exe',
            '--target=aarch64-linux-android34',
            '-shared',
            '-nostdlib++',
            '-Wl,--no-undefined,--strip-all,-z,max-page-size=16384,-soname,' + lib,
            '@direct.rsp',
            '-o',
            lib,
        ],
        cwd=BASE,
        check=True,
    )
    symbols = subprocess.check_output([llvm / 'llvm-nm.exe', '-D', '--defined-only', lib], cwd=BASE)
    exports = [line for line in symbols.splitlines() if b' T ' in line]
    if len(exports) != count:
        raise RuntimeError('Export count mismatch')
    (BASE / 'direct-symbols.txt').write_bytes(symbols)
    print(f'{lib} contains {count} original function symbols')


if __name__ == '__main__':
    link(Path(sys.argv[1]).resolve(strict=True))
