"""Run original project documents from pinned upstream repositories.

Positive native cases contain only project data. Negative tests also place a
web export next to an invalid original to ensure it cannot replace that entry.
No upstream executables or interpreters are run.
"""
import argparse
import subprocess
import sys
import tempfile
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

from public_games import BASE, BUILD, check, check_android, prepare

NITRO = ('CommitteeOfZero/nitrosharp', 'e3869842bb5bdd5ed95344027297620cd54454a6')
SIGLUS = ('xmoezzz/siglus_rs', '2f35771964d44332365dcea6df308482cc07e3b0')
LIVE = ('pmrowla/pylivemaker', '23a89395d2d30533bcf9bac79b2c2135b31d69d1')
PONG = ('GeeksHubsAcademy/2020-hackathon-zero-python-PongPygame', '635f66e0576f6ddfa8c5c870ffa5fa4e503174a8')
MOVEMENT = ('Rabbid76/PyGameExamplesAndAnswers', '51f57d75119419447af10741fb92bbcdd5bddb91')
MOVE = 'examples/minimal_exmaples_web/pygame_minimal_move_object/main.py'
CONSTRUCT = ('Scirra/Construct-Example-Projects', '76a64fcae935228c57a03b112c256fa8f1903bb6')
MONO = ('tgmgroup/English-Visual-Novel-The-Magic-Door', '33ad77c921f3f32155b4cf1b5b120e1cedc80669')
VNM = ('Gamedirection/ProjectTrolleyProblem', '920f691a354713183b524b9f97cf8c6adec3b505')
RUFFLE = ('ruffle-rs/ruffle', '12387d1c6b8c6671769ab8a48201b34bfd238426')
BUTTON = 'tests/tests/swfs/avm1/button_keypress/test.swf'
DOCUMENTS = ('SUMMARIES', 'RESOURCES', '2C26A99BK03D7A4EC4SAA29EE1DB000A7E1E',
             '3305C56CKBF5BA44BFS8614EE4B277E49F6A', '3FC2C70568A4984D389A6A69669295952B9D',
             'D817084774AB154CCE68B7B2587B0058EBFA')


def original(repo, path, offline):
    slug, rev = repo
    local = BUILD / 'github-games' / rev / path
    if not local.is_file() and not offline:
        url = f'https://raw.githubusercontent.com/{slug}/{rev}/{urllib.parse.quote(path)}'
        with urllib.request.urlopen(url, timeout=30) as response:
            data = response.read()
        local.parent.mkdir(parents=True, exist_ok=True)
        local.write_bytes(data)
    return local.read_bytes()


def projects(root, offline, wolf=None):
    rows = []

    def put(name, path, content):
        file = root / name / 'data/Book' / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(content)

    for variant in ('original', 'missing', 'unknown'):
        name = 'nss-' + variant
        for script in ('boot.nss', 'gfx.nss', 'ui.nss'):
            if variant == 'missing' and script == 'ui.nss':
                continue
            data = original(NITRO, 'manual_tests/nss/' + script, offline)
            if variant == 'unknown' and script == 'ui.nss':
                data = data.replace(b'CreateWindow(', b'UnknownWindow(')
            put(name, 'nss/' + script, data)
        rows.append((name, 'nitroplus' if variant == 'original' else '-', ''))

    # Pair the two original SS manual examples using their documented scene names.
    scripts = 'crates/siglus_script_compiler/tests/fixtures/'
    for variant in ('start', 'exit', 'missing', 'invalid'):
        name = 'siglus-' + variant
        put(name, 'Gameexe.ini', original(SIGLUS, 'crates/siglus_gameexe_compiler/tests/fixtures/Gameexe.ini', offline))
        put(name, '_menu.ss', original(SIGLUS, scripts + 'manual_menu.ss', offline))
        if variant != 'missing':
            data = original(SIGLUS, scripts + 'manual_scenario.ss', offline)
            if variant == 'invalid':
                data += b'\n$unknown()\n'
            put(name, '５月１４日.ss', data)
        rows.append((name, 'siglus' if variant in ('start', 'exit') else '-', ''))

    for route in range(3):
        name = f'magic-door-{route}'
        for file in ('js/script.js', 'js/storage.js', 'assets/scenes/1.png'):
            put(name, file, original(MONO, file, offline))
        rows.append((name, 'monogatari', ''))
    for variant in ('json', 'cache', 'broken'):
        name = 'trolley-' + variant
        for uid in DOCUMENTS:
            path = f'data/{uid}.json'
            data = original(VNM, 'ttp/' + path, offline)
            if variant == 'cache':
                data = f"GS.dataCache['{uid}'] = ".encode() + data + b';'
                path += '.js'
            if variant == 'broken' and uid == DOCUMENTS[3]:
                data = data[:100]
            put(name, path, data)
        rows.append((name, '-' if variant == 'broken' else 'vnmaker', ''))
    for name, script in {
        'dynamic': b"monogatari.script({Start: [function(){return true;}, 'Hello']});",
        'cycle': b"monogatari.script({Start: ['jump Start']});",
        'unknown': b"monogatari.script({Start: ['jump Missing']});",
        'truncated': b"monogatari.script({Start: ['Hello',",
    }.items():
        put(name, 'js/script.js', script)
        rows.append((name, '-', ''))
    put('swf-keypress', 'input.swf', original(RUFFLE, BUTTON, offline))
    rows.append(('swf-keypress', 'flash', ''))
    for variant in ('original', 'missing-image', 'unknown-action'):
        name = 'c3-' + variant
        files = ['project.c3proj', 'eventSheets/Event sheet 1.json', 'layouts/Layout 1.json']
        files += [f'objectTypes/{obj}.json' for obj in
                  ('Keyboard', 'ScoreText', 'SnakeBody', 'SnakeHead', 'ToEat', 'Wall')]
        files += [f'images/{obj}-animation 1-000.png' for obj in
                  ('snakebody', 'snakehead', 'toeat', 'wall')]
        for path in files:
            if variant == 'missing-image' and path.startswith('images/wall-'):
                continue
            data = original(CONSTRUCT, 'example-projects/simple-snake-game/' + path, offline)
            if variant == 'unknown-action':
                data = data.replace(b'"move-forward"', b'"unimplemented-action"')
            put(name, path, data)
        if variant != 'original':
            put(name, 'index.html', b'<script src="c2runtime.js"></script>')
            put(name, 'c2runtime.js', b'function cr_createRuntime(){}')
        rows.append((name, 'construct' if variant == 'original' else '-', ''))
    for chart in ('gamemain.lsb', '00000001.lsb'):
        put('live-incomplete', chart, original(LIVE, 'tests/data/' + chart, offline))
    rows.append(('live-incomplete', '-', ''))
    put('pong', 'pong.py', original(PONG, 'pong.py', offline))
    put('movement', 'main.py', original(MOVEMENT, MOVE, offline))
    rows.extend([('pong', 'pygame', ''), ('movement', 'pygame', '')])
    for name, bad in [('unsupported', b'pygame.sprite.Group()'), ('malformed', b'pygame.Rect(0, ) +')]:
        data = original(PONG, 'pong.py', offline).replace(b'ball_start()', bad, 1)
        put(name, 'main.py', data)
        rows.append((name, '-', ''))
    if wolf:
        with zipfile.ZipFile(wolf) as source:
            for item in ('BasicData/Game.dat', 'BasicData/SysDatabase.dat', 'MapData/TitleMap.mps'):
                put('wolf-3724', 'Data/' + item, source.read('WOLF_RPG_Editor3/Data/' + item))
        rows.append(('wolf-3724', '-', ''))
    prepare(root, rows)
    (root / 'plugins.txt').write_text('nitroplus\nsiglus\nmonogatari\nvnmaker\nflash\nconstruct\npygame\nwolf\nlivemaker\n', encoding='utf8', newline='\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--offline', action='store_true')
    parser.add_argument('--serial')
    parser.add_argument('--wolf', type=Path, help='Official WolfRPGEditor_3.724_full.zip')
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        work = Path(temp)
        projects(work, options.offline, options.wolf)
        if options.serial:
            check_android(work, options.serial)
        else:
            check(work)
            sys.path.insert(0, str(BASE / 'tools'))
            from charsets import generate_cp932
            generate_cp932(work)
            subprocess.run(['clang++', '-std=c++20', '-D_CRT_SECURE_NO_WARNINGS', '-Wall', '-Wextra',
                            '-I', 'sdk/include', '-I', 'plugins', '-I', 'plugins/shared', '-I', work,
                            'tests/project_logic.cpp', '-o', work / 'logic.exe'], cwd=BASE, check=True)
            subprocess.run([work / 'logic.exe', work], check=True)
            subprocess.run(['clang', '-c', 'plugins/shared/puff/puff.c', '-o', work / 'puff.obj'],
                           cwd=BASE, check=True)
            subprocess.run(['clang++', '-std=c++20', '-D_CRT_SECURE_NO_WARNINGS',
                            '-I', 'sdk/include', '-I', 'plugins/shared', '-I', 'plugins/flash/src',
                            'tests/flash_vm.cpp', work / 'puff.obj', '-o', work / 'flash.exe'],
                           cwd=BASE, check=True)
            subprocess.run([work / 'flash.exe', work / 'swf-keypress/data/Book/input.swf'], check=True)
