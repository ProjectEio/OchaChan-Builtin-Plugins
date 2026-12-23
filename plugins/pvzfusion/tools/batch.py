"""One resumable Hex-Rays pass over all distinct ScriptMethod addresses."""

import argparse
import concurrent.futures
import hashlib
import json
import queue
import shutil
import subprocess
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = HERE.parents[2] / 'build/pvzfusion'
OUT = BASE / 'full'
LOCK = threading.Lock()


def write(path, data):
    pending = path.with_suffix('.tmp')
    pending.write_text(json.dumps(data), encoding='utf-8')
    pending.replace(path)


def worker(i, args, tasks):
    folder = OUT / f'ida-{i}'
    folder.mkdir(exist_ok=True)
    db = folder / 'game.i64'
    for name in ('stop', 'error.log'):
        (folder / name).unlink(missing_ok=True)
    for old in folder.glob('*.job'):
        old.unlink()
    shutil.copyfile(args.database, db)
    cmd = [args.ida, '-A', '-a', f'-L{folder / "ida.log"}', f'-S"{HERE / "ida_batch.py"}"', db]
    with subprocess.Popen(
        cmd, cwd=folder, stdout=subprocess.DEVNULL, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0)
    ) as proc:
        try:
            while not tasks.empty():
                try:
                    index, rvas = tasks.get_nowait()
                except queue.Empty:
                    break
                job = folder / f'{index:04}.job'
                write(job, rvas)
                while job.exists():
                    if proc.poll() is not None:
                        raise RuntimeError(f'IDA exited with {proc.returncode}, check {folder}')
                    time.sleep(0.12)
                with LOCK, (OUT / 'progress.log').open('a') as f:
                    print(time.strftime('%H:%M:%S'), i, index, len(rvas['addresses']), tasks.qsize(), file=f)
        finally:
            (folder / 'stop').touch()
        if proc.wait():
            raise RuntimeError(f'IDA exit error for {folder}')


def main():
    global OUT
    parser = argparse.ArgumentParser()
    parser.add_argument('--ida', required=True, type=Path)
    parser.add_argument('--database', type=Path, default=BASE / 'ida/fusion.i64')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--invokers', action='store_true')
    args = parser.parse_args()
    args.ida = args.ida.resolve(strict=True)
    args.database = args.database.resolve(strict=True)
    if not 1 <= args.jobs <= 8:
        parser.error('Use one to eight IDA processes')
    if args.invokers:
        OUT = BASE / 'invokers'
    (OUT / 'c').mkdir(parents=True, exist_ok=True)
    script = BASE / 'dump/script.json'
    source = script.read_bytes()
    document = json.loads(source.decode('utf-8-sig'))
    methods = document['ScriptMethod']
    rvas = sorted({m['Address'] for m in methods if m['Address']})
    if len(rvas) != 119944 or min(rvas) < 0x3F7000 or max(rvas) >= 0x2BFC000:
        raise ValueError('Unexpected build or method range')
    if args.invokers:
        rvas = sorted(set(document['Addresses']) - set(rvas))
        if len(rvas) != 6280 or min(rvas) < 0x1000 or max(rvas) >= 0x3F7000:
            raise ValueError('Unexpected invoker range')
    manifest = {
        'script': hashlib.sha256(source).hexdigest(),
        'methods': len(methods),
        'routines': len(rvas),
        'chunks': (len(rvas) + 127) // 128,
    }
    info = OUT / 'manifest.json'
    if info.exists() and json.loads(info.read_text()) != manifest:
        raise ValueError('Existing output belongs to a different profile')
    write(info, manifest)
    tasks = queue.Queue()
    for i in range(manifest['chunks']):
        if not (OUT / 'c' / f'{i:04}.jsonl').exists():
            high = (
                rvas[(i + 1) * 128]
                if (i + 1) * 128 < len(rvas)
                else (0x27ED00 if args.invokers else 0x2BFC000)
            )
            tasks.put((i, {'addresses': rvas[i * 128 : i * 128 + 128], 'stop': high}))
    print(f'{len(rvas)} distinct functions, {tasks.qsize()} batches remaining', flush=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = [pool.submit(worker, i, args, tasks) for i in range(min(args.jobs, tasks.qsize()))]
        for job in jobs:
            job.result()
    if len(list((OUT / 'c').glob('*.jsonl'))) != manifest['chunks']:
        raise RuntimeError('Incomplete export, run again to resume')
    print('All addresses processed', flush=True)


if __name__ == '__main__':
    main()
