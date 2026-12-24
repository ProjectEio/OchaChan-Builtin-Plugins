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
DEFAULT_INSTALLER = BUILD / 'unity/AndroidSupport-2022.3.62f1c1.exe'
GUID = '47572e0e-ada3-4f89-8e2f-bbcb74e126f0'
BOOT = (
    'gfx-enable-gfx-jobs=0\ngfx-enable-native-gfx-jobs=0\nwait-for-native-debugger=0\n'
    'hdr-display-enabled=0\ngc-max-time-slice=3\nbuild-guid=' + GUID.replace('-', '') + '\n'
).encode('ascii')

# Unity China 2022.3.62f1c1_b0109b07edb8, Android IL2CPP release variant.
# These NSIS record offsets are valid only for the exact signed installer.
INSTALLER_SHA = '84d06c87b494e70509f0577e273e992bd737efab260884b9190e6b7c7117e9e3'
PAYLOADS = {
    'unity default resources': (
        370506,
        1121184,
        'a9a74ab363888de3ea14ef01e780f851a395d4c6f5d5bcebad74a2a3e4785d16',
    ),
    'classes.jar': (342935816, 160368, '0c3bebf73d081fbfa0653e76405b018f41db49772875ff27c5f17b8a8a5931a0'),
    'libmain.so': (343075092, 6736, '651ae221c6e14b37e5688d73fdca2e1d1c6609e026e8aa7fba12633005f7ef26'),
    'libunity.so': (343077308, 25197056, '006cae00803d392171d2dc8b53725b19750045dd0ae7dbd5284264fb97645ad1'),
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


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('installer', type=Path, nargs='?', default=DEFAULT_INSTALLER)
    parser.add_argument('--output', type=Path, default=ROOT / 'build/pvzfusion_android')
    args = parser.parse_args()
    stage(args.installer, args.output)
