"""Opt-in compatibility checks against pinned MIT-licensed game repositories.

Run after tools/build.py. Optional local samples stay outside the release.
"""
import argparse
import hashlib
import re
import shutil
import subprocess
import tempfile
import urllib.request
import uuid
import zipfile
from pathlib import Path

from android_scenarios import LLVM, SDK
from packaged_cases import archive_cases, web_cases

BASE = Path(__file__).resolve().parents[1]
BUILD = BASE / 'build'
CACHE = BUILD / 'github-games'
SAMPLES = [
    ('ABanerjee33/TwineGame', 'cd3388d56c1a3f78c59b22ad1622cf68b1f5aac2', 'twine', 'ClimateChangeWarrior.html'),
    ('Feenix33/BitsyGames', '904e55add697a8ee89914ea075127795dd4b9ffd', 'bitsy', 'DialogExperimentBitsy.html'),
    ('Feenix33/BitsyGames', '904e55add697a8ee89914ea075127795dd4b9ffd', 'bitsy', 'HikingTripBitsy.html'),
    ('tofumarinado/the-king-is-back', '0cc69e2228f7c9c11f8668458e9a3781fbd2a5b2', 'bitsy', 'index.html'),
    ('git-ced/literature-monogatari', '786c78af5fc7e9b4b8b41f4a1721b8a042a74457', 'monogatari', 'index.html'),
    ('Tamakimouto/ah-now-i-see', '072187b4e52571df4ba28c5c09c6846aeaabf607', 'monogatari', 'index.html'),
    ('ConnorHenry/RenpyDemo', '24f2d3df657fcf870fef848ad402edc20f868243', 'renpy', 'game/script.rpy'),
    ('rvince452/twine-demo-game', '8d9208ac247a118f0afce44b8da560901bfe1757', '-', 'index.html'),
    ('Periokumene/WitchSin', 'e107513521a1437b3c75458e1233ed0b6ed5d515', 'webgal', 'game/scene/start.txt'),
    ('Ancientwood/xkx', '28a16a05ca282341097f48677104ca6019418f23', 'ink', 'index.html'),
    ('ricky900/electron-snake', '8a455d83fa786884d363657fa94c1c1e42a29e60', 'electron', 'src/index.html'),
    ('zachatrocity/Muon', '20745646934c0631d9e95d0feee35690547a4690', 'nwjs', 'index.html'),
]


def sample(repo, rev, offline):
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / (repo.replace('/', '-') + '.zip')
    if not path.exists() and not offline:
        url = f'https://codeload.github.com/{repo}/zip/{rev}'
        tmp = path.with_suffix('.part')
        with urllib.request.urlopen(url, timeout=60) as response, tmp.open('wb') as out:
            shutil.copyfileobj(response, out)
        tmp.replace(path)
    return path


def bitsy_zip(folder, title, source, license_text, url):
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / (title + '.zip')
    files = {'world.bitsy': source, 'LICENSE': license_text, 'SOURCE.txt': (url + '\n').encode()}
    if path.exists():
        with zipfile.ZipFile(path) as archive:
            if sorted(archive.namelist()) != sorted(files) or any(
                    archive.read(key) != value for key, value in files.items()):
                raise FileExistsError(f'Refusing to replace a different sample at {path}')
        return
    with zipfile.ZipFile(path, 'x', compression=zipfile.ZIP_DEFLATED) as archive:
        for key, value in files.items():
            archive.writestr(key, value)


def public_cases(root, offline, bitsy_folder=None):
    rows = []
    for i, (repo, rev, engine, entry) in enumerate(SAMPLES):
        path = sample(repo, rev, offline)
        prefix = repo.split('/')[1] + '-' + rev + '/'
        name = f'g-{i + 1}'
        stage = root / name
        with zipfile.ZipFile(path) as z:
            license_text = z.read(prefix + 'LICENSE')
            if b'Permission is hereby granted' not in license_text:
                raise ValueError(f'Unexpected license in {repo}')
            assert prefix + entry in z.namelist()
            assert sum(it.file_size for it in z.infolist()) < (512 << 20)
            for it in z.infolist():
                rel = it.filename.removeprefix(prefix)
                if it.is_dir() or (engine == 'bitsy' and entry != rel):
                    continue
                if engine == 'renpy' and not rel.startswith('game/'):
                    continue
                if not it.filename.startswith(prefix) or any(s in ('', '.', '..') or
                        any(c in s for c in '\\:\r\n\t') for s in rel.split('/')):
                    raise ValueError(it.filename)
                file = stage / 'data' / 'export' / rel
                file.parent.mkdir(parents=True, exist_ok=True)
                with z.open(it) as source, file.open('xb') as out:
                    shutil.copyfileobj(source, out)
        rows.append((name, engine, 'export/' + entry))
        if engine == 'bitsy':
            # Exercise the source interpreter independently from the HTML export.
            html = (stage / 'data/export' / entry).read_text(encoding='utf8')
            source = re.search(r'id="exportedGameData"[^>]*>(.*?)</script>', html, re.DOTALL)
            assert source
            raw = root / (name + '-native') / 'data/world.bitsy'
            raw.parent.mkdir(parents=True)
            raw.write_text(source[1].strip() + '\n', encoding='utf8', newline='\n')
            rows.append((name + '-native', engine, 'world.bitsy'))
            if bitsy_folder is not None:
                title = repo.split('/')[-1] if entry == 'index.html' else Path(entry).stem
                bitsy_zip(bitsy_folder, title, raw.read_bytes(), license_text,
                          f'https://github.com/{repo}/blob/{rev}/{entry}')
        print(name, repo, entry, flush=True)
    return rows


def cartridges(root, offline):
    releases = [
        ('nothing', ('https://raw.githubusercontent.com/pippinbarr/the-nothings-suite/'
         '9331b632faeb8730e8f36fe24a021a0c63262096/gbstudio/build/rom/game.gb'),
         '45fb318bd79604a837e8e7a17becf8fe93cc17aea9bade7cba06478d14fb1139'),
        ('space', 'https://github.com/BotRandomness/SpaceGB/releases/download/v1.0.0/space.gb',
         'edaa2b14b5b52022b71a0819c8a610bb88267bca71a162e716574a11f7b2a858'),
    ]
    CACHE.mkdir(parents=True, exist_ok=True)
    rows = []
    for name, url, digest in releases:
        source = CACHE / (name + '.gb')
        if source.exists() or offline:
            data = source.read_bytes()
        else:
            with urllib.request.urlopen(url, timeout=60) as response:
                data = response.read((8 << 20) + 1)
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f'Unexpected game data at {source}')
        if not source.exists():
            source.write_bytes(data)
        target = root / ('gb-' + name) / 'data/rom/game.gb'
        target.parent.mkdir(parents=True)
        target.write_bytes(data)
        rows.append(('gb-' + name, 'gbstudio', 'rom/game.gb'))
    return rows


def prepare(root, rows):
    plugins = sorted(f.parent.name for f in (BASE / 'plugins').glob('*/ocha.ini'))
    (root / 'plugins.txt').write_text('\n'.join(plugins), encoding='utf8', newline='\n')
    cases = []
    for name, engine, _entry in rows:
        stage = root / name
        data = stage / 'data'
        index = ''.join(f'{p.stat().st_size}\t{p.relative_to(data).as_posix()}\n'
                        for p in sorted(data.rglob('*')) if p.is_file())
        (stage / 'index.tsv').write_text(index, encoding='utf8', newline='\n')
        (stage / 'title.txt').write_text(name, encoding='utf8')
        cases.append(f'{name}\t{engine}\n')
    (root / 'cases.tsv').write_text(''.join(cases), encoding='utf8', newline='\n')


def check(root):
    exe = root / 'public-games.exe'
    subprocess.run(['clang++', '-std=c++20', '-DOCHA_WEB_HOST_TEST', '-D_CRT_SECURE_NO_WARNINGS',
                    '-I', 'sdk/include', '-I', 'native', 'tests/public_games.cpp', 'native/engine.cpp',
                    'native/elf_loader.cpp', '-o', exe], cwd=BASE, check=True)
    subprocess.run([exe, BUILD / 'plugins', root], check=True)


def check_android(root, serial):
    clang = LLVM / 'clang++.exe'
    adb = [SDK / 'platform-tools/adb.exe', '-s', serial]
    remote = '/data/local/tmp/ocha-cases-' + uuid.uuid4().hex
    subprocess.run([clang, '--target=aarch64-linux-android34', '-std=c++20', '-O2',
                    '-static-libstdc++', '-I', 'sdk/include', '-I', 'native', 'tests/public_games.cpp',
                    'native/engine.cpp', 'native/elf_loader.cpp', '-landroid', '-lmediandk', '-llog', '-ldl',
                    '-o', root / 'check'], cwd=BASE, check=True)
    plugins = (root / 'plugins.txt').read_text().splitlines()
    libs = [BUILD / 'plugins' / (key + '.so') for key in plugins]
    libs += [BUILD / 'host_libs/arm64-v8a' / lib for lib in ('libvorbis.so', 'liblzma.so')]
    subprocess.run([*adb, 'shell', 'mkdir', remote], check=True)
    try:
        subprocess.run([*adb, 'push', root, *libs, remote + '/'], check=True, stdout=subprocess.DEVNULL)
        work = remote + '/' + root.name
        subprocess.run([*adb, 'shell', 'chmod', '700', work + '/check'], check=True)
        subprocess.run([*adb, 'shell', work + '/check', remote, work], check=True)
    finally:
        subprocess.run([*adb, 'shell', 'rm', '-r', remote], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--offline', action='store_true')
    parser.add_argument('--synthetic-only', action='store_true')
    parser.add_argument('--bitsy-zips', type=Path, help='Write importable Bitsy games with source and license')
    parser.add_argument('--serial', help='Run the native dispatch checks directly on this ARM64 device')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        root = Path(temp)
        rows = archive_cases(root) + web_cases(root)
        if not args.synthetic_only:
            rows += public_cases(root, args.offline, args.bitsy_zips)
            rows += cartridges(root, args.offline)
        prepare(root, rows)
        if args.serial:
            check_android(root, args.serial)
        else:
            check(root)
