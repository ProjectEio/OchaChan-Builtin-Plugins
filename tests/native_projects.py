"""Run four pinned, unmodified public source projects on the native plugins.

Game files are opt-in test inputs cached under build/ only. Nothing is installed
or launched from a downloaded repository. SHA-256 pins cover all staged files.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import tempfile
import urllib.parse
import urllib.request
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from packaged_cases import EXPORTS
from public_games import BASE, BUILD, check, check_android, prepare

REPOS = {
    'britzl/pong': ('efb040048f6fa9232d934ecccbc19295b6fe1f82', 'defold-pong'),
    'britzl/breakout': ('dc5b94a9f169d05e4898b76d98a66310e6ae7b39', 'defold-breakout'),
    'britzl/ludobits': ('83362c9020f291e9e4a64add2a6a38391aa5d3e8', 'defold-breakout'),
    'randalthor17/pong-gamemaker': ('c72ecc82cf29512683ae4c78ecfd145ed8a2bff6', 'gm-pong'),
    'skyhacker2/SnakeGameLua': ('265f920572c097d19c8a6860457700006fb123e5', 'cocos-snake'),
}
PROJECTS = {'defold-pong': 'defold', 'defold-breakout': 'defold',
            'gm-pong': 'gamemaker', 'cocos-snake': 'cocos2d'}


def stage(root, offline):
    def book(name):
        return root / name / 'data' / 'Book'

    def fetch(row):
        repo, sha, path = row.split('\t')
        rev, name = REPOS[repo]
        cached = BUILD / 'engine-research/native26' / repo.replace('/', '--') / path
        if cached.exists() or offline:
            data = cached.read_bytes()
        else:
            url = f'https://raw.githubusercontent.com/{repo}/{rev}/{urllib.parse.quote(path)}'
            with urllib.request.urlopen(url, timeout=30) as response:
                data = response.read(16 << 20)
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError(f'Unexpected source content in {repo}/{path}')
        if not cached.exists():
            cached.parent.mkdir(parents=True, exist_ok=True)
            cached.write_bytes(data)
        dest = book(name) / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)

    with ThreadPoolExecutor(max_workers=6) as pool:
        lines = Path(__file__).with_suffix('.tsv').read_text(encoding='utf8').splitlines()
        list(pool.map(fetch, lines))
    rows = [(name, key, '') for name, key in PROJECTS.items()]

    def invalid(name, original, path, replacement=None):
        target = book(name)
        shutil.copytree(book(original), target)
        if replacement is None:
            (target / path).unlink()
        else:
            (target / path).write_bytes(replacement)
        rows.append((name, '-', ''))

    invalid('defold-dependency', 'defold-breakout', 'ludobits/m/input.lua')
    invalid('defold-syntax', 'defold-pong', 'pong/pong.collection', b'instances { id: "X"')
    invalid('defold-pixels', 'defold-pong', 'assets/images/ball.png', b'\x89PNG')
    invalid('defold-font', 'defold-pong', 'assets/font/smallest_pixel-7.ttf')
    invalid('defold-limit', 'defold-pong', 'pong/ball.script', b'while true do end')
    invalid('defold-library', 'defold-pong', 'pong/ball.script', b'require("../outside")')
    sprite = next(book('gm-pong').glob('sprites/spr_bar/*.png'))
    invalid('gm-sprite', 'gm-pong', sprite.relative_to(book('gm-pong')))
    invalid('gm-event', 'gm-pong', 'objects/obj_ball/Step_0.gml')
    invalid('gm-syntax', 'gm-pong', 'objects/obj_ball/Step_0.gml', b'if (x < 0) {')
    invalid('gm-recursion', 'gm-pong', 'objects/obj_ball/Create_0.gml', b'function f(){f();} f();')
    invalid('cocos-missing', 'cocos-snake', 'res/map_select_bg.jpg')
    invalid('cocos-bytecode', 'cocos-snake', 'src/main.lua', b'\x1bLua')
    invalid('cocos-path', 'cocos-snake', 'src/main.lua', b'require("../outside")')
    invalid('cocos-limit', 'cocos-snake', 'src/main.lua', b'while true do end')
    invalid('cocos-memory', 'cocos-snake', 'src/main.lua', b'local a = ("x"):rep(64*1024*1024)')
    # A recognized but incomplete project must not run an adjacent export instead.
    for original, damaged in [('defold-pong', 'defold-font'), ('gm-pong', 'gm-event'),
                              ('cocos-snake', 'cocos-missing')]:
        markers, asset = EXPORTS[PROJECTS[original]]
        target = book(damaged)
        (target / 'index.html').write_text(
            f'<!doctype html><!--{markers}--><script src="./boot.js?v=1"></script>', encoding='utf8')
        (target / 'boot.js').write_text("document.title='loaded';", encoding='utf8')
        if asset:
            (target / asset).write_bytes(b'\0')
    prepare(root, rows)
    # Exercise only the requested modules independently of other optional downloads.
    (root / 'plugins.txt').write_text('\n'.join(sorted(set(PROJECTS.values()))),
                                      encoding='utf8', newline='\n')


def check_imports(root):
    for case in (root / 'cases.tsv').read_text(encoding='utf8').splitlines():
        name = case.split('\t')[0]
        folder = root / name / 'data'
        with zipfile.ZipFile(root / f'{name}.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
            for path in sorted(folder.rglob('*')):
                if path.is_file():
                    archive.write(path, path.relative_to(folder).as_posix())
    cmd = [shutil.which('flutter') or 'flutter', 'test', '--no-pub', '--reporter', 'expanded', 'test/engine_pack_test.dart']
    subprocess.run(cmd, cwd=BASE, check=True, env={**os.environ, 'OCHA_TEST_PROJECTS': str(root)})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--serial')
    parser.add_argument('--flutter', action='store_true')
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='native-projects-') as work:
        folder = Path(work)
        stage(folder, args.offline)
        if args.serial:
            check_android(folder, args.serial)
        else:
            check(folder)
        if args.flutter:
            check_imports(folder)
