"""Check the Android plugin's x64 execution against the original 4.2 machine code."""

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'plugins/pvzfusion/tools'))

from all import EXPECTED
from pvzfusion_cpp2il import DLL, METHODS, WORK, Image, compare_original


def bits(value):
    return struct.unpack('<i', struct.pack('<f', value))[0]


def verify(log, *, with_unity=True):
    rows = [json.loads(line) for line in log.read_text(encoding='utf-8-sig').splitlines()]
    data = {r['stage']: r['value'] for r in rows}
    game = data['imported']
    if (
        len(rows) != len(data)
        or data['installed'] != 'pvzfusion'
        or game['engine_id'] != 'pvzfusion'
        or game['version'] != '4.2'
        or data['preview'] != [20, 617315701]
        or [int(game['count']), int(game['size'])] != data['preview']
    ):
        raise ValueError('Expected an isolated import of the complete 4.2 archive')
    stages = ['installed', 'preview', 'imported']
    if with_unity:
        stages.extend(['unity-before', 'unity-load'])
        loaded = data.get('unity-load', {})
        if (
            data.get('unity-before') != []
            or loaded.get('nativeLoader') is not True
            or set(loaded.get('mapped', [])) != {'libmain.so', 'libunity.so', 'libil2cpp.so'}
        ):
            raise ValueError('The Android Unity Player did not load on demand')
    stages.extend(['fex-input', 'fex-bridge', 'fex-vectors'])
    if game['playable'] == 'no':
        stages.append('error')
        if not game.get('reason') or data.get('error') != 'Bad state: ' + game['reason']:
            raise ValueError('Expected Engine.start to report the imported launch restriction')
    elif game['playable'] == 'yes':
        stages.extend(['session-opened', 'session-closed'])
        if not data.get('session-opened') or data.get('session-closed') is not True:
            raise ValueError('Incomplete Android session')
    else:
        raise ValueError('Missing Android launch status')
    if list(data) != stages:
        raise ValueError(f'Unexpected Android test sequence: {list(data)}')
    path = WORK / 'fixture/data' / DLL
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != EXPECTED[DLL][1] or data['fex-input'] != digest:
        raise ValueError('Device and reference need the same 4.2 DLL')
    status, exports, imports, relocs, tls, callbacks, runs, calls, page = data['fex-bridge']
    if (status, exports, imports, relocs, tls, callbacks, runs, calls, page) != (
        0,
        241,
        227,
        488827,
        0,
        2,
        128,
        6,
        4096,
    ):
        raise ValueError(f"Unexpected Android bridge result {data['fex-bridge']}")
    results = data['fex-vectors']
    if len(results) != runs * len(METHODS):
        raise ValueError('Unexpected Android result count')
    vectors = []
    for k in range(runs):
        i = k - 64
        release = i / 16
        end = release + (k % 3 - 1) / 8 + 0.1
        group = results[k * len(METHODS) : (k + 1) * len(METHODS)]
        vectors.append([i, *group, bits(i / 8), bits(release), bits(end)])
    compare_original(Image(path), vectors, 'FEXCore')
    report = {
        'dll_sha256': digest,
        'backend': 'Android ARM64 FEXCore vs Unicorn x64',
        'exports_found': exports,
        'imports_unbound': imports,
        'dir64_relocations': relocs,
        'tls_callbacks': tls,
        'il2cpp_exports_executed': calls,
        'native_callbacks': callbacks,
        'methods': list(METHODS),
        'cases': len(results),
        'page_size': page,
        'native_player': data.get('unity-load'),
        'host_playable': game['playable'],
        'session_opened': 'session-opened' in data,
        'launch_error': data.get('error'),
    }
    log.with_name('differential.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2), encoding='utf8'
    )
    print(
        f"PASS {len(results)} comparisons, {calls} IL2CPP exports, {callbacks} callbacks, host playable={report['host_playable']}"
    )


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('log', type=Path, default=WORK / 'fex/native-player.jsonl', nargs='?')
    parser.add_argument('--without-unity', action='store_true', help='Only for a FEX-only test run')
    args = parser.parse_args()
    verify(args.log, with_unity=not args.without_unity)
