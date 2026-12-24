"""Stage the matching installed Unity components for a private Ocha Android build."""

import argparse
import hashlib
import lzma
import struct
import subprocess
import zipfile
from pathlib import Path

if __package__:
    from .android_env import LLVM, ROOT
else:
    from android_env import LLVM, ROOT

BUILD = ROOT / 'build/pvzfusion/fex'
DEFAULT_INSTALLER = BUILD / 'unity/AndroidSupport-2022.3.62f1.exe'
GUID = '47572e0e-ada3-4f89-8e2f-bbcb74e126f0'
BOOT = (
    'gfx-enable-gfx-jobs=0\ngfx-enable-native-gfx-jobs=0\nwait-for-native-debugger=0\n'
    'hdr-display-enabled=0\ngc-max-time-slice=3\nbuild-guid=' + GUID.replace('-', '') + '\n'
).encode('ascii')

# Unity International 2022.3.62f1 (changeset 4af31df58517), Android IL2CPP release variant.
# These NSIS record offsets are valid only for the exact signed international installer.
INSTALLER_SHA = '22bb19f6eedb6d45bb607c926f2f953b788842774602ebe1606e6cb4d9ec81db'
PAYLOADS = {
    'unity default resources': (
        488906,
        1121184,
        'a9a74ab363888de3ea14ef01e780f851a395d4c6f5d5bcebad74a2a3e4785d16',
    ),
    'classes.jar': (342948478, 160365, 'cf2894fdb865036e95c3bf6fe2de8a62a00ced518613bd463be682fc597dc236'),
    'libmain.so': (343087760, 6728, '3cac785f1b02a5debe1fdcd22f42744adf23799d666a4087b25d63c204b85d39'),
    'libunity.so': (343089973, 25175544, 'ad10f8d05ab6542b04098b513332b5a4532784cb823d3d6079d15fa8a8921b5b'),
}


def read_player(installer):
    with installer.open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != INSTALLER_SHA:
            raise ValueError('Expected the pinned Android support installer for 2022.3.62f1c1')
        for name, (offset, size, digest) in PAYLOADS.items():
            stream.seek(offset)
            (length,) = struct.unpack('<I', stream.read(4))
            if length >> 31 != 1 or stream.read(5) != bytes.fromhex('5d00008000'):
                raise ValueError(f'Wrong compressed record for {name}')
            decoder = lzma.LZMADecompressor(
                format=lzma.FORMAT_RAW,
                filters=[
                    {
                        'id': lzma.FILTER_LZMA1,
                        'lc': 3,
                        'lp': 0,
                        'pb': 2,
                        'dict_size': 8 << 20,
                    }
                ],
            )
            data = decoder.decompress(stream.read((length & 0x7FFFFFFF) - 5), max_length=size + 1)
            if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f'Incorrect Android runtime payload {name}')
            yield name, data


def stage(installer, output):
    dest = output / 'lib/arm64-v8a'
    dest.mkdir(parents=True, exist_ok=True)
    assets = output / 'assets'
    (assets / 'bin/Data').mkdir(parents=True, exist_ok=True)
    (assets / 'unity_obb_guid').write_bytes(GUID.encode('ascii'))
    (assets / 'bin/Data/boot.config').write_bytes(BOOT)
    runtime = dict(read_player(installer))
    for name in ('libmain.so', 'libunity.so'):
        (dest / name).write_bytes(runtime[name])
    (assets / 'fusion.default').write_bytes(runtime['unity default resources'])
    subprocess.run(
        [
            LLVM / 'clang++.exe',
            '--target=aarch64-linux-android34',
            '-std=c++20',
            '-O2',
            '-fno-exceptions',
            '-fno-rtti',
            '-fvisibility=hidden',
            '-fPIC',
            '-shared',
            '-static-libstdc++',
            '-Wl,-soname,libil2cpp.so,--exclude-libs,ALL,--no-undefined,-z,max-page-size=16384,-z,relro,-z,now',
            '-Wl,-s',
            ROOT / 'plugins/pvzfusion/fex/loader.cpp',
            '-o',
            dest / 'libil2cpp.so',
            '-llog',
            '-ldl',
        ],
        check=True,
    )
    with zipfile.ZipFile(output / (output.name + '.aar'), 'w', zipfile.ZIP_DEFLATED) as aar:
        aar.writestr('classes.jar', runtime['classes.jar'])
        aar.writestr(
            'AndroidManifest.xml',
            (
                '<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="dev.ocha.fusion">'
                f'<application><meta-data android:name="unity.build-id" android:value="{GUID}"/></application>'
                '</manifest>'
            ),
        )
        aar.writestr(
            'res/values/strings.xml',
            '<resources><string name="game_view_content_description">融合版游戏画面</string></resources>',
        )
        aar.writestr('R.txt', 'int string game_view_content_description 0x0\n')
    print('Staged Android Unity Player in', output)


def _jdk_tool(name):
    import os
    import shutil

    java_home = os.getenv('JAVA_HOME')
    if java_home:
        candidate = Path(java_home) / 'bin' / (name + ('.exe' if os.name == 'nt' else ''))
        if candidate.is_file():
            return candidate
    found = shutil.which(name)
    if found:
        return Path(found)
    raise FileNotFoundError(f'Set JAVA_HOME or install {name}')


def stage_plugin_android(runtime_dir, host_dir, out_dir):
    """Build android/classes.dex, android/resources.apk, and stage player.properties + fusion.default."""
    import os
    import shutil
    import tempfile

    sdk = Path(os.environ['ANDROID_HOME'])
    build_tools = sdk / 'build-tools/35.0.0'
    android_jar = sdk / 'platforms/android-35/android.jar'
    javac = _jdk_tool('javac')
    jar = _jdk_tool('jar')
    d8 = build_tools / ('d8.bat' if os.name == 'nt' else 'd8')
    aapt2 = build_tools / ('aapt2.exe' if os.name == 'nt' else 'aapt2')
    plugin_android = ROOT / 'plugins/pvzfusion/android'

    out_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out_dir) as temp:
        work = Path(temp)
        host_cls = work / 'host-classes'
        plugin_cls = work / 'plugin-classes'
        res_dir = work / 'res/values'
        assets_dir = work / 'assets/bin/Data'
        for d in (host_cls, plugin_cls, res_dir, assets_dir):
            d.mkdir(parents=True, exist_ok=True)

        # Compile against host contracts (GameFiles + PluginActivityDelegate).
        subprocess.run(
            [
                javac,
                '-encoding',
                'UTF-8',
                '--release',
                '17',
                '-cp',
                android_jar,
                '-d',
                host_cls,
                host_dir / 'android/app/src/main/java/dev/ocha/GameFiles.java',
                host_dir / 'android/app/src/main/java/dev/ocha/PluginActivityDelegate.java',
            ],
            check=True,
        )
        unity_jar = work / 'unity-classes.jar'
        with zipfile.ZipFile(runtime_dir / 'pvzfusion_android.aar') as aar:
            unity_jar.write_bytes(aar.read('classes.jar'))
        subprocess.run(
            [
                javac,
                '-encoding',
                'UTF-8',
                '--release',
                '17',
                '-cp',
                os.pathsep.join([str(android_jar), str(host_cls), str(unity_jar)]),
                '-d',
                plugin_cls,
                plugin_android / 'java/dev/ocha/FusionActivity.java',
                plugin_android / 'java/dev/ocha/FusionArchive.java',
            ],
            check=True,
        )
        plugin_jar = work / 'fusion-plugin.jar'
        subprocess.run([jar, 'cf', plugin_jar, '-C', plugin_cls, '.'], check=True)
        dex_dir = work / 'dex'
        dex_dir.mkdir()
        subprocess.run(
            [d8, '--min-api', '34', '--lib', android_jar, '--output', dex_dir, plugin_jar, unity_jar],
            check=True,
        )
        shutil.copy2(dex_dir / 'classes.dex', out_dir / 'classes.dex')

        manifest = work / 'AndroidManifest.xml'
        manifest.write_text(
            '<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="dev.ocha.fusion">'
            f'<application><meta-data android:name="unity.build-id" android:value="{GUID}"/></application>'
            '</manifest>',
            encoding='utf-8',
        )
        (res_dir / 'strings.xml').write_text(
            '<resources><string name="game_view_content_description">融合版游戏画面</string></resources>',
            encoding='utf-8',
        )
        shutil.copy2(runtime_dir / 'assets/bin/Data/boot.config', assets_dir / 'boot.config')
        shutil.copy2(runtime_dir / 'assets/unity_obb_guid', work / 'assets/unity_obb_guid')
        res_zip = work / 'res.zip'
        subprocess.run([aapt2, 'compile', '--dir', work / 'res', '-o', res_zip], check=True)
        subprocess.run(
            [
                aapt2,
                'link',
                '--package-id',
                '0x7e',
                '--allow-reserved-package-id',
                '--manifest',
                manifest,
                '-I',
                android_jar,
                '-A',
                work / 'assets',
                '--auto-add-overlay',
                '-o',
                out_dir / 'resources.apk',
                res_zip,
            ],
            check=True,
        )

    shutil.copy2(plugin_android / 'player.properties', out_dir / 'player.properties')
    (out_dir / 'assets').mkdir(parents=True, exist_ok=True)
    shutil.copy2(runtime_dir / 'assets/fusion.default', out_dir / 'assets/fusion.default')
    print('Staged PluginHostActivity bundle in', out_dir)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('installer', type=Path, nargs='?', default=DEFAULT_INSTALLER)
    parser.add_argument('--output', type=Path, default=ROOT / 'build/pvzfusion_android')
    parser.add_argument('--plugin-android', type=Path, help='Also build PluginHostActivity bundle here')
    parser.add_argument('--host', type=Path, default=ROOT.parent / 'OchaChan')
    args = parser.parse_args()
    if args.plugin_android:
        stage_plugin_android(args.output, args.host, args.plugin_android)
    else:
        stage(args.installer, args.output)
