"""Pinned Cpp2IL recovery for the local PC 4.2 package."""

import json
import os
import subprocess
from collections import Counter, deque
from pathlib import Path

from .overlay import REVISION, prepare

HERE = Path(__file__).resolve().parent


def checkout(directory):
    def git(*args):
        return subprocess.check_output(['git', '-C', directory, *args], text=True).strip()

    if not directory.exists():
        subprocess.run(['git', 'init', '--quiet', directory], check=True)
    if not (directory / '.git').exists():
        raise ValueError(f'Expected a Cpp2IL git checkout at {directory}')
    if not git('rev-list', '--all', '--max-count=1') and not any(
        p.name != '.git' for p in directory.iterdir()
    ):
        git('fetch', '--depth=1', 'https://github.com/SamboyCoding/Cpp2IL.git', REVISION)
        git('checkout', '--detach', 'FETCH_HEAD')
    if git('rev-parse', 'HEAD') != REVISION or git('status', '--porcelain', '--untracked-files=normal'):
        raise ValueError(f'Expected clean Cpp2IL checkout at {REVISION}. Existing files preserved.')


def game_targets(row, by_signature):
    for call in row['GameCalls']:
        key = (call['Assembly'], call['Signature'])
        if key in by_signature:
            yield by_signature[key]


def blocked_paths(rows, by_signature):
    # A passing caller may still lead into an unresolved callee. Record the
    # first such edge on each observable managed path and stop there.
    roots = {
        'GameAPP::Awake',
        'GameAPP::Start',
        'GameAPP::Update',
        'Board::Awake',
        'Board::Start',
        'Board::Update',
        'Plant::Awake',
        'Plant::Start',
        'Zombie::Awake',
        'Zombie::Start',
    }
    queue = deque(
        (r, [r['Method']]) for r in rows if r['Assembly'] == 'Assembly-CSharp' and r['Method'] in roots
    )
    seen = set()
    blocked = []
    while queue:
        row, path = queue.popleft()
        key = row['Assembly'], row['Token']
        if key in seen:
            continue
        seen.add(key)
        if row['Status'] != 'il-verified':
            blocked.append(
                {
                    'path': path,
                    'assembly': row['Assembly'],
                    'signature': row['Signature'],
                    'token': row['Token'],
                    'status': row['Status'],
                    'reason': row['Detail'],
                }
            )
            continue
        for target in game_targets(row, by_signature):
            queue.append((target, [*path, target['Method']]))
    return blocked


def report(folder):
    rows = [json.loads(line) for line in (folder / 'methods.jsonl').read_text(encoding='utf8').splitlines()]
    counts = Counter(r['Status'] for r in rows)
    assemblies = {}
    for row in rows:
        assemblies.setdefault(row['Assembly'], Counter())[row['Status']] += 1
    expected = {'Assembly-CSharp', 'Core', 'NewPVZ'}
    if set(assemblies) != expected or any(not c['il-verified'] for c in assemblies.values()):
        raise ValueError('Missing game assembly or no verified methods')
    if len({(r['Assembly'], r['Token']) for r in rows}) != len(rows):
        raise ValueError('Incomplete or inconsistent recovery report')
    by_sig = {(r['Assembly'], r['Signature']): r for r in rows}
    if len(by_sig) != len(rows):
        raise ValueError('Ambiguous game method signatures')
    focus = [
        r
        for r in rows
        if r['Assembly'] == 'Assembly-CSharp'
        and r['Method']
        in {
            f'{t}::{m}' for t in ('GameAPP', 'Board', 'Plant', 'Zombie') for m in ('Awake', 'Start', 'Update')
        }
    ]
    if len(focus) < 10:
        raise ValueError('Missing Unity lifecycle methods')
    blocked = blocked_paths(rows, by_sig)
    (folder / 'blocked.json').write_text(json.dumps(blocked, ensure_ascii=False, indent=2), encoding='utf8')
    stats = {
        'cpp2il': REVISION,
        'assemblies': assemblies,
        'mode': folder.name,
        'methods': len(rows),
        'status': counts,
        'unverified': len(rows) - counts['il-verified'],
        'blocked_dependencies': len(blocked),
        'playable': False,
        'runtime': 'offline-managed-analysis',
    }
    (folder / 'summary.json').write_text(json.dumps(stats, indent=2), encoding='utf8')
    out = [
        '# 融合版 4.2 托管代码恢复',
        '',
        f"共检查 {len(rows):,} 个原始方法，{counts['il-verified']:,} 个通过单方法 IL 校验。",
        '单方法校验不验证游戏行为、调用链完整性或 Android 可玩性。表外的程序集仅提供引用信息。',
        f'从启动和场景入口追踪到 {len(blocked)} 个未通过的目标。各目标的一条最短已知路径见 blocked.json。',
        '本流程只分析托管程序集。Android Player 与 FEX 在独立测试中验证，本次未生成可玩包。',
        '',
        '| 程序集 | 总方法数 | 通过单方法 IL 校验 |',
        '| --- | ---: | ---: |',
    ]
    out += [f"| {name} | {c.total():,} | {c['il-verified']:,} |" for name, c in assemblies.items()]
    out += [
        '',
        '| 检查结果 | 方法数 |',
        '| --- | ---: |',
    ]
    out += [f'| {key} | {n:,} |' for key, n in counts.most_common()]
    out += [
        '',
        '## 启动与场景',
        '',
        '| 方法 | RVA | 结果 | 诊断或直接调用中未通过校验的游戏方法 |',
        '| --- | --- | --- | --- |',
    ]
    for r in focus:
        failed = [target['Method'] for target in game_targets(r, by_sig) if target['Status'] != 'il-verified']
        detail = (r['Detail'] or '、'.join(failed)).replace('|', r'\|').replace('\n', ' ')
        if len(detail) > 220:
            detail = detail[:220].rsplit('、', 1)[0] + '…'
        out.append(f"| {r['Method']} | 0x{r['Rva']:X} | {r['Status']} | {detail} |")
    out += [
        '',
        '只追踪程序集和签名均可匹配的游戏方法。虚调用、引擎函数和间接调用仍需要运行时验证。',
        '',
        '每个方法的原始 token、地址、诊断、转换记录和调用签名见 methods.jsonl。',
    ]
    (folder / 'REPORT.md').write_text('\n'.join(out) + '\n', encoding='utf8')
    print(folder / 'REPORT.md', flush=True)
    return stats


def recover(work, dll, metadata, jobs, smoke):
    base = work / 'cpp2il'
    base.mkdir(exist_ok=True)
    checkout(base / 'upstream')
    prepare(base / 'upstream', base / 'overlay')
    artifacts = base / 'artifacts'
    subprocess.run(
        [
            'dotnet',
            'build',
            HERE / 'FusionIL.csproj',
            '-c',
            'Release',
            f'-p:DirectoryBuildTargetsPath={HERE / "Fusion.targets"}',
            '--artifacts-path',
            artifacts,
            '-p:RestoreSources=https://api.nuget.org/v3/index.json',
            '-v:q',
        ],
        cwd=base,
        check=True,
    )
    mode = 'smoke' if smoke else 'all'
    folder = base / mode
    # Comparisons against a previous DLL do not certify this recovery run.
    (folder / 'differential.json').unlink(missing_ok=True)
    env = dict(os.environ, DOTNET_PROCESSOR_COUNT=str(jobs))
    subprocess.run(
        ['dotnet', artifacts / 'bin/FusionIL/release/FusionIL.dll', dll, metadata, folder, mode],
        cwd=base,
        env=env,
        check=True,
    )
    return report(folder)
