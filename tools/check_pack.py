"""Verify one Android plugin per ZIP and write a human-readable inventory."""
import argparse
import csv
import io
import re
import subprocess
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .android_env import LLVM, ROOT
    from .engine_pack import (
        ALL_ENGINES,
        manifest_fields,
        native_player,
        read_manifest,
        recipe,
        verify_entries,
    )
    from .plugin_manifest import is_arm64_module
else:
    from android_env import LLVM, ROOT
    from engine_pack import ALL_ENGINES, manifest_fields, native_player, read_manifest, recipe, verify_entries
    from plugin_manifest import is_arm64_module

OUT = ROOT / "build"


def check_exports(paths):
    output = subprocess.check_output(
        [LLVM / 'llvm-readelf.exe', '--wide', '--dyn-syms', *paths],
        text=True, encoding='utf-8',
    )
    expected = {'ocha_module_register'}
    tables = output.lstrip().split('\nFile: ')
    for path, table in zip(paths, tables, strict=True):
        functions = set()
        for line in table.splitlines():
            match line.split():
                case [_, _, _, 'FUNC', 'GLOBAL', 'DEFAULT', section, name]:
                    if section.isdigit() and name.startswith('ocha_'):
                        functions.add(name)
        if functions != expected:
            raise ValueError(f'{path} expected {expected}, found {functions}')


def verify_plugin(key, file, built):
    binary = key + '.so'
    with ZipFile(file) as z:
        verify_entries(key, z)
        fields = manifest_fields(key, z.read("ocha.ini").decode("utf-8-sig"))
        data = z.read(binary)
    if not is_arm64_module(data):
        raise ValueError(f'Expected an ARM64 shared object in {file}')
    if data != built.read_bytes():
        raise ValueError(f'Stale package {file}')
    return fields


def verify_host(path):
    with ZipFile(path) as apk:
        required = {f'lib/arm64-v8a/lib{lib}.so' for lib in
                    ('ocha', 'ocha_import', 'vorbis', 'lzma', 'SDL2', 'system3', 'xsystem35',
                     'xsystem4', 'c++_shared', 'rlvm')}
        required.update(('assets/licenses/rlvm-android', 'assets/licenses/Ocha-RealLive.txt'))
        required.update(('lib/arm64-v8a/libocha_media.so', 'assets/licenses/ocha-media'))
        required.update(('lib/arm64-v8a/libgodot_android.so', 'assets/licenses/godot-LICENSE.txt',
                         'assets/licenses/godot-COPYRIGHT.txt'))
        for name in ('easyrpg', 'lutro', 'retro8', 'tic80'):
            required.update((f'lib/arm64-v8a/libocha_{name}.so', f'assets/licenses/{name}'))
        required.update(('assets/fonts/HanaMinA.ttf', 'assets/licenses/xsystem4',
                         'assets/licenses/system3-sdl2', 'assets/licenses/xsystem35',
                         'assets/mda/AMUS_AB.MDA', 'assets/fonts/MTLc3m.ttf',
                         'assets/licenses/Ocha-System4.txt'))
        if apk.testzip() or required - set(apk.namelist()):
            raise ValueError('APK failed integrity or native library checks')

def main():
    dist = ROOT / 'dist'
    parser = argparse.ArgumentParser()
    parser.add_argument('--apk', type=Path, default=dist / 'Ocha.apk')
    parser.add_argument('--host-only', action='store_true')
    args = parser.parse_args()
    verify_host(args.apk)
    if args.host_only:
        print('Verified ARM64 host, native runtimes, assets and license files')
        return
    keys = ALL_ENGINES
    built = {key: OUT / 'plugins' / (key + '.so') for key in keys}
    check_exports(list(built.values()))
    info = io.StringIO(newline='')
    writer = csv.writer(info)
    writer.writerow(['插件包', '显示名称', '版本', '支持范围', '部分入口或文件特征',
                     '具备原生游戏运行路径', '可接入本地网页导出', '仅识别或索引', '独立媒体播放'])
    # Web exports and media decoders do not count as execution of an original game.
    remaining = io.StringIO(newline='')
    pending = csv.writer(remaining)
    pending.writerow(['插件包', '显示名称', '当前能力', '支持范围', '入口特征'])
    folder = dist / 'engines'
    for key in keys:
        file = folder / (key + '.zip')
        fields = verify_plugin(key, file, built[key])
        source = ROOT / 'plugins' / key
        _, expected = read_manifest(key)
        if fields != expected:
            raise ValueError(f'{key} package manifest differs from source')
        config = recipe(key)
        if "hints" in config:
            hints = list(config["hints"])
        else:
            cpp = (source / 'src/plugin.cpp').read_text(encoding='utf-8-sig')
            hints = re.findall(r'ocha_create_detector\(\s*"([^"]+)"', cpp)
        player = source / "src/player.hpp"
        media = player.is_file() and "ocha::media::Player" in player.read_text(encoding="utf-8-sig")
        native = not media and native_player(key)
        for name in ("singleFiles", "zipFiles"):
            hints.extend("." + ext.strip() for ext in fields.get(name, "").split(",") if ext.strip())
        web = (source / 'src/web.hpp').is_file()
        if web:
            hints.extend(('.html', '.htm'))
        features = ' | '.join(dict.fromkeys(hints))
        writer.writerow([file.name, fields['name'], fields['version'], fields['description'],
                         features,
                         '是' if native else '', '是' if web else '',
                         '' if native or web or media else '是', '是' if media else ''])
        if not native:
            mode = '媒体播放' if media else '本地网页导出' if web else '仅识别或索引'
            pending.writerow([file.name, fields['name'], mode, fields['description'], features])
    (folder / 'remaining.csv').write_text(remaining.getvalue(), encoding='utf-8-sig', newline='')
    (folder / 'plugins.csv').write_text(info.getvalue(), encoding='utf-8-sig', newline='')
    print(f'Verified APK and {len(keys)} independent ARM64 ZIPs in {folder}')


if __name__ == '__main__':
    main()
