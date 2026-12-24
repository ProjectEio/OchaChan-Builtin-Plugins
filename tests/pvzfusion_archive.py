"""Run the production streaming UnityFS decoder on a host JVM without Android storage."""

import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/pvzfusion/fex'


sys.path.insert(0, str(ROOT / 'tools'))


def check_bundle(directory, work):
    """Exercise the files installed by the user, independent of any conversion cache."""
    from pvzfusion_android import BOOT, GUID, PAYLOADS
    from pvzfusion_recipe import EXPANSION, MAGIC

    def library(z, path, symbols):
        data = z.read(path)
        if data[:6] != b'\x7fELF\x02\x01' or data[18:20] != b'\xb7\0':
            raise ValueError(f'Expected ARM64 ELF {path}')
        if any(s + b'\0' not in data for s in symbols):
            raise ValueError(f'Missing fusion entry point in {path}')

    with (
        zipfile.ZipFile(directory / 'OchaChan.apk') as apk,
        zipfile.ZipFile(directory / 'pvzfusion.zip') as plugin,
    ):
        for z in (apk, plugin):
            if z.testzip() or len(z.namelist()) != len(set(z.namelist())):
                raise ValueError(f'Damaged archive {z.filename}')
            if any(
                s.lower().endswith(
                    (
                        '.obb',
                        'gameassembly.dll',
                        'data.unity3d',
                        'plantsvszombiesrh.exe',
                        'global-metadata.dat',
                        '.p12',
                        '.jks',
                    )
                )
                for s in z.namelist()
            ):
                raise ValueError(f'Unexpected private content in {z.filename}')
        if 'assets/fusion42.dat' in apk.namelist() or any(
            s.endswith('/pvzfusion.so') for s in apk.namelist()
        ):
            raise ValueError('Plugin bundled into host')
        if (
            apk.read('assets/unity_obb_guid') != GUID.encode()
            or apk.read('assets/bin/Data/boot.config') != BOOT
        ):
            raise ValueError('Wrong Android player configuration')
        for path, key in (
            ('lib/arm64-v8a/libmain.so', 'libmain.so'),
            ('lib/arm64-v8a/libunity.so', 'libunity.so'),
            ('assets/fusion.default', 'unity default resources'),
        ):
            data = apk.read(path)
            if hashlib.sha256(data).hexdigest() != PAYLOADS[key][2]:
                raise ValueError(f'Wrong Android runtime {key}')
        library(apk, 'lib/arm64-v8a/libil2cpp.so', [b'Java_dev_ocha_FusionActivity_prepare', b'il2cpp_init'])
        library(plugin, 'pvzfusion.so', [b'pvzfusion_player_begin', b'pvzfusion_player_status'])
        if any(
            s not in ('ocha.ini', 'pvzfusion.so', 'assets/fusion42.dat')
            and not s.startswith('assets/licenses/')
            for s in plugin.namelist()
        ):
            raise ValueError('Unexpected file in local plugin')
        if not plugin.read('assets/licenses/FEXCore/LICENSE'):
            raise ValueError('Missing FEXCore license')
        if (
            plugin.read('ocha.ini').splitlines()
            != (ROOT / 'plugins/pvzfusion/ocha.ini').read_bytes().splitlines()
        ):
            raise ValueError('Plugin manifest differs from the source tree')
        (work / 'fusion.default').write_bytes(apk.read('assets/fusion.default'))
        recipe = plugin.read('assets/fusion42.dat')
        if not recipe.startswith(MAGIC) or recipe[12:44].hex() != EXPANSION:
            raise ValueError('Expected local Fusion 4.2 data')
        (work / 'fusion42.dat').write_bytes(recipe)
    print('PASS Android ARM64 player, plugin, licenses and local data')


def run(full, bundle, game):
    jdk = Path(os.environ['JAVA_HOME']) / 'bin'
    BUILD.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        work = Path(tmp)
        context = work / 'Context.java'
        context.write_text(
            'package android.content; public abstract class Context {'
            ' public abstract java.io.File getFilesDir(); }'
        )
        assets = work / 'AssetManager.java'
        assets.write_text(
            'package android.content.res; import java.io.*; public class AssetManager {'
            ' private final File dir; public AssetManager(File dir){this.dir=dir;}'
            ' public InputStream open(String name) throws IOException {'
            ' return new FileInputStream(new File(dir, name)); }}'
        )
        subprocess.run(
            [
                jdk / 'javac',
                '-encoding',
                'UTF-8',
                '-d',
                work,
                context,
                assets,
                ROOT / 'android/app/src/main/java/dev/ocha/GameFiles.java',
                ROOT / 'plugins/pvzfusion/android/java/dev/ocha/FusionArchive.java',
                ROOT / 'tests/android/FusionArchiveTest.java',
            ],
            check=True,
        )
        args = [jdk / 'java', '-Xmx40m', '-cp', work, 'dev.ocha.FusionArchiveTest']
        actual = work / 'data.obb'
        if bundle:
            from pvzfusion_recipe import EXPANSION, check, game_source, sha

            check_bundle(bundle, work)
            with game_source(game, work) as folder:
                check(folder)
                subprocess.run([*args, work / 'fusion42.dat', folder, actual, work], check=True)
            if sha(actual) != EXPANSION:
                raise ValueError('Wrong expansion from packaged inputs')
            print('PASS packaged Android expansion', actual.stat().st_size)
            return
        if full:
            args.extend(
                [
                    BUILD / 'fusion42.dat',
                    BUILD.parent / 'fixture/data/PlantsVsZombiesRH_Data',
                    actual,
                    ROOT / 'build/pvzfusion_android/assets',
                ]
            )
        subprocess.run(args, check=True)
        if full:
            with actual.open('rb') as out, (BUILD / 'fusion.obb').open('rb') as ref:
                if hashlib.file_digest(out, 'sha256').digest() != hashlib.file_digest(ref, 'sha256').digest():
                    raise ValueError('Cached expansion differs from local reference')
            print('PASS byte-for-byte Android expansion', actual.stat().st_size)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument('--full', action='store_true')
    source.add_argument(
        '--bundle', type=Path, help='Verify the delivered APK and ZIP using the original PC game'
    )
    parser.add_argument('--game', type=Path, default=BUILD.parent / 'fixture/data')
    options = parser.parse_args()
    run(options.full, options.bundle, options.game)
