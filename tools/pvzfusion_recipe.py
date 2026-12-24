"""Generate a private, streaming Android resource delta from the user's exact PC build.

The installed plugin contains no game executable, full archive or original
texture/audio streams. Never add the local delta to the public build.
"""

import argparse
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from contextlib import contextmanager
from pathlib import Path

if __package__:
    from .pvzfusion_android import BOOT, BUILD, GUID, ROOT
    from .pvzfusion_shaders import checkout
else:
    from pvzfusion_android import BOOT, BUILD, GUID, ROOT
    from pvzfusion_shaders import checkout

BUNDLE = '1f700ae71a00706e3e715734c59ded7bbb2726d1ee90eb3e4cc90f4b6e35d749'
METADATA = 'b98fc5e84b2ce9716773c1ab0a18621991cabbb9bfd23156248371b030ad2563'
ASSEMBLY = 'e28041c9de2a36f884bd28f7ea16cd8635f7e68dd7cfab8968c3893408871c21'
# Verified from two independent conversions of the pinned build. Check the result
# before replacing an existing plugin, including when using a cached conversion.
EXPANSION = '5d581d9fff950e85706040c8cba1c975ba9b941db3ff0bf6856fb29871796c9a'
GAME_DATA = 'PlantsVsZombiesRH_Data'
# Explicit names keep unrelated local files out of private builds. Preserve
# ordering for a byte-identical Android archive on different desktop OSes.
RESOURCES = {
    'app.info': (29, 'e4b44b2423a81f00e6deac7e4d8f157dcb824a36e82082c8e31fd97f8f3e432c'),
    'resources.resource': (47130272, 'bf93bb64f3ec34a9862bf340faa474aaf7dc183873774478f5183af3c379170e'),
    'RuntimeInitializeOnLoads.json': (
        2419,
        '724e12c074a0d847617268eff332cd6d344f99ce4ef6fe0415acfa90fc1a993b',
    ),
    'ScriptingAssemblies.json': (4089, 'a33453cebdc52ee35d9e461498a57780bd234df82431eb825819ee001be68826'),
    'sharedassets0.resource': (1095232, '89e1a1a23b64abe97dfbc26832c459e30b151daebeb5f1db7bb1ce1fcc6e90dc'),
    'il2cpp_data/Metadata/global-metadata.dat': (14444160, METADATA),
    'il2cpp_data/Resources/0Harmony.dll-resources.dat': (
        551,
        'c17d55aa2abf41a63668a3d212c55578c2dd6f17a2f1006f9a24251623bffc4d',
    ),
    'il2cpp_data/Resources/mscorlib.dll-resources.dat': (
        337563,
        'c5baa176a5b72cd545266340e42102d393a5e43d38c95796bc828918bb95277f',
    ),
    'il2cpp_data/Resources/Newtonsoft.Json.dll-resources.dat': (
        900,
        '531de49e73ddea25554c9f656f54da2a665946f3fec57048e0cfe3b9e49b03f8',
    ),
    'il2cpp_data/Resources/System.Data.dll-resources.dat': (
        93718,
        '98a7950ec6de3242c2e190dfa630188dfa32511a125542b94baa952d1c757d49',
    ),
    'il2cpp_data/Resources/System.Drawing.dll-resources.dat': (
        25453,
        '7c33aa707bc3fdc83991b81a97d6fc622b140762a767300f08f616c2c0a91255',
    ),
}
INPUTS = {**RESOURCES, 'data.unity3d': (456324097, BUNDLE)}
PREFIX = 'assets/bin/Data/'
MAGIC = b'OCHA4F01'
END, LITERAL, COPY, SKIP, EXTERNAL, DEFAULT, XOR = range(7)


def sha(file):
    with file.open('rb') as src:
        return hashlib.file_digest(src, 'sha256').hexdigest()


def check(base):
    for rel, (size, digest) in INPUTS.items():
        path = base / rel
        if path.stat().st_size != size or sha(path) != digest:
            raise ValueError(f'Unexpected Fusion 4.2 file {path}')
    if sha(base.parent / 'GameAssembly.dll') != ASSEMBLY:
        raise ValueError('Unexpected Fusion 4.2 GameAssembly.dll')


@contextmanager
def game_source(game, work):
    """Read only the expected files, never use a ZIP path as a destination."""
    if game.is_dir():
        yield game / GAME_DATA
        return
    with zipfile.ZipFile(game) as archive, tempfile.TemporaryDirectory(dir=work) as tmp:
        names = {}
        for item in archive.infolist():
            name = item.filename.replace('\\', '/')
            if name in names:
                raise ValueError('Duplicate ZIP entry')
            names[name] = item
        roots = [key[: -len('GameAssembly.dll')] for key in names if key.split('/')[-1] == 'GameAssembly.dll']
        if len(roots) != 1:
            raise ValueError('Select the PC zip containing a single Fusion 4.2 copy')
        required = {
            'GameAssembly.dll': 62642176,
            'PlantsVsZombiesRH.exe': 666624,
            'UnityPlayer.dll': 31105872,
            GAME_DATA + '/boot.config': 130,
        }
        required.update({GAME_DATA + '/' + k: v[0] for k, v in INPUTS.items()})
        for rel, size in required.items():
            item = names.get(roots[0] + rel)
            if not item or item.file_size != size or item.flag_bits & 1:
                raise ValueError(f'Unexpected or missing game file {rel}')
            path = Path(tmp) / rel
            path.parent.mkdir(exist_ok=True, parents=True)
            with archive.open(item) as src, path.open('xb') as dst:
                shutil.copyfileobj(src, dst, 1024 * 1024)
        yield Path(tmp) / GAME_DATA


def android_settings(path):
    import UnityPy

    settings = UnityPy.load(path.read_bytes()).file
    settings._m_target_platform = 13
    for obj in settings.objects.values():
        if obj.type.name == 'BuildSettings':
            # The China player has fields that do not exist in the stock type tree.
            raw = obj.get_raw_data()
            if len(raw) != 224 or raw[-8:] != struct.pack('<II', 1, 2):
                raise ValueError('Unexpected China Player BuildSettings')
            obj.set_raw_data(raw[:-4] + struct.pack('<I', 11))  # OpenGLES3
        elif obj.type.name == 'PlayerSettings':
            tree = obj.read_typetree()
            for key, val in {
                'm_MTRendering': False,
                'mobileMTRenderingBaked': False,
                'androidUseSwappy': False,
                'playerMinOpenGLESVersion': 2,
                'androidBlitType': 2,
            }.items():
                if key in tree:
                    tree[key] = val
            obj.save_typetree(tree)
        elif obj.type.name == 'GraphicsSettings':
            tree = obj.read_typetree()
            table = tree.get('m_ShaderDefinesPerShaderCompiler', [])
            desktop = next((row for row in table if row['shaderPlatform'] == 4), None)
            if desktop and not any(row['shaderPlatform'] == 9 for row in table):
                table.append(dict(desktop, shaderPlatform=9))
                obj.save_typetree(tree)
    return settings.save()


def zip_entry(label):
    # Fix the central-directory OS byte even if a cache is built on another OS.
    result = zipfile.ZipInfo(label)
    result.create_system = 0
    return result


def generate_obb(base, work, archive, obb):
    """Emit STORED entries in the original block order so Android needs no random reads."""
    source, converted = work / 'conv', work / 'gles'
    extra = {}
    with zipfile.ZipFile(obb, 'w') as z:

        def info(name):
            label = PREFIX + name
            v = zip_entry(label)
            v.external_attr = 0o100644 << 16
            pad = -(z.fp.tell() + 30 + len(label)) % 4
            if pad:
                v.extra = struct.pack('<HH', 0xD935, pad) + bytes(pad)
            return v

        def add(name, path):
            with path.open('rb') as src, z.open(info(name), 'w') as dest:
                shutil.copyfileobj(src, dest, 1024 * 1024)

        for _, size, _, name in archive.files:
            original = source / name
            if original.stat().st_size != size:
                raise ValueError(f'Unexpected unpacked size for {name}')
            if name.endswith('.resS'):
                add(name, original)
            elif name == 'globalgamemanagers':
                z.writestr(info(name), android_settings(original))
            else:
                path = converted / name
                data = bytearray((path if path.is_file() else original).read_bytes())
                if data[48:62] != b'2022.3.62f1c1\0' or struct.unpack_from('<I', data, 62)[0] != 19:
                    raise ValueError(f'Unexpected serialized file {name}')
                struct.pack_into('<I', data, 62, 13)
                z.writestr(info(name), data)
                del data
        z.writestr(info('boot.config'), BOOT)
        add('unity default resources', ROOT / 'build/pvzfusion_android/assets/fusion.default')
        guid = '-'.join(METADATA[i:j] for i, j in ((0, 8), (8, 12), (12, 16), (16, 20), (20, 32)))
        z.writestr(info('unity_app_guid'), guid)
        for rel in RESOURCES:
            name = rel.replace('il2cpp_data/', 'Managed/', 1)
            extra[name] = rel
            add(name, base / rel)
        z.writestr(zip_entry('unity_obb_guid'), GUID)
        z.writestr(zip_entry('assets/' + GUID), b'')
    return extra


class Delta:
    def __init__(self):
        self.stream = io.BytesIO()

    def command(self, code, size, data=b''):
        if size:
            self.stream.write(struct.pack('>BI', code, size))
            self.stream.write(data)

    def spans(self, raw, target):
        # Keep large unchanged ranges as copies. XOR masks for serialized
        # object tables contain mostly zeroes and compress efficiently.
        chunk = 262144
        common = min(len(raw), len(target))
        for pos in range(0, common, chunk):
            end = min(pos + chunk, common)
            before, after = raw[pos:end], target[pos:end]
            if before == after:
                self.command(COPY, len(before))
            else:
                diff = int.from_bytes(before, 'little') ^ int.from_bytes(after, 'little')
                self.command(XOR, len(before), diff.to_bytes(len(before), 'little'))
        self.command(SKIP, len(raw) - common)
        self.command(LITERAL, len(target) - common, target[common:])

    def file(self, name, raw, target):
        if name != 'resources.assets':
            self.spans(raw, target)
            return
        # Resynchronize after each resized Shader. The streamed textures
        # are separate and never enter this code path.
        import UnityPy

        first = UnityPy.load(raw).file
        second = UnityPy.load(target).file
        old, new = 0, 0
        for obj in sorted(first.objects.values(), key=lambda value: value.byte_start):
            updated = second.objects[obj.path_id]
            if obj.byte_size == updated.byte_size:
                continue
            a, b = obj.byte_start + obj.byte_size, updated.byte_start + updated.byte_size
            if a < old or b < new:
                raise ValueError('Changed object order')
            self.spans(raw[old:a], target[new:b])
            old, new = a, b
        self.spans(raw[old:], target[new:])

    def assemble(self, work, archive, extra, obb):
        start = archive.blocks[0][0]
        self.stream.write(struct.pack('>II', start, len(archive.blocks)))
        offset = start
        for pos, packed, plain, flags in archive.blocks:
            mode = flags & 63
            if pos != offset or mode not in (0, 2, 3) or max(packed, plain) > 131072:
                raise ValueError('Unsupported UnityFS stream')
            self.stream.write(struct.pack('>IIB', packed, plain, mode))
            offset += packed
        with zipfile.ZipFile(obb) as z, obb.open('rb') as blob:
            cursor = 0
            current = 0
            for i, entry in enumerate(z.infolist()):
                name = entry.filename.removeprefix(PREFIX)
                end = entry.header_offset + len(entry.FileHeader())
                if blob.tell() != cursor or entry.compress_type != zipfile.ZIP_STORED:
                    raise ValueError('Non-streaming expansion file')
                self.command(LITERAL, end - cursor, blob.read(end - cursor))
                if i < len(archive.files):
                    pos, size, _, archive_name = archive.files[i]
                    if pos != current or name != archive_name:
                        raise ValueError('Non-contiguous UnityFS files')
                    current += size
                    if name.endswith('.resS'):
                        self.command(COPY, size)
                    else:
                        self.file(name, (work / 'conv' / name).read_bytes(), z.read(entry))
                elif name in extra:
                    self.command(EXTERNAL, entry.file_size, extra[name].encode('ascii') + b'\0')
                elif name == 'unity default resources':
                    self.command(DEFAULT, entry.file_size)
                else:
                    self.command(LITERAL, entry.file_size, z.read(entry))
                cursor = end + entry.file_size
                blob.seek(cursor)
            tail = blob.read()
            self.command(LITERAL, len(tail), tail)
        self.stream.write(bytes([END]))
        payload = zlib.compress(self.stream.getvalue(), 6)
        actual = sha(obb)
        if actual != EXPANSION:
            raise ValueError(
                f'Unexpected Android expansion SHA-256 {actual}. '
                'Check the Unity module and shader tool versions, then retry with an empty --work directory.'
            )
        header = MAGIC + struct.pack('>I', obb.stat().st_size) + bytes.fromhex(actual)
        print('Expansion', obb.stat().st_size, header[12:].hex(), 'compressed delta', len(payload))
        return header + payload


def make_delta(base, work, toolkit, hlslcc, reuse):
    check(base)
    checkout(toolkit, offline=True)
    src = toolkit / 'convert'
    sys.path.insert(0, str(src))
    from pmunity.unpack import Archive

    archive = Archive(base / 'data.unity3d')
    if not reuse:
        if (work / 'gles').exists() and any((work / 'gles').iterdir()):
            raise FileExistsError('Choose an empty --work directory or use --reuse-conversion')
        unpacked = work / 'conv'
        unpacked.mkdir(parents=True, exist_ok=True)
        archive.extract(unpacked)
        env = dict(os.environ, PMHLSLCC=str(hlslcc.resolve()), PYTHONUTF8='1')
        env['PYTHONPATH'] = os.pathsep.join([str(src), env.get('PYTHONPATH', '')])
        subprocess.run(
            [
                sys.executable,
                '-B',
                '-m',
                'pmunity',
                'shaders',
                unpacked,
                work / 'gles',
                '--from',
                'd3d11',
                '--any-unity-version',
            ],
            env=env,
            check=True,
        )
    for item in (
        'resources.assets',
        'globalgamemanagers.assets',
        'sharedassets0.assets',
        'Resources/unity_builtin_extra',
    ):
        if not (work / 'gles' / item).is_file():
            raise FileNotFoundError('Missing converted shader data ' + item)
    with tempfile.TemporaryDirectory(dir=work) as temp:
        obb = Path(temp) / 'fusion.obb'
        extra = generate_obb(base, work, archive, obb)
        result = Delta().assemble(work, archive, extra, obb)
        obb.replace(work / 'fusion.obb')
        return result


def package(delta, module, output):
    if module.resolve() == output.resolve():
        raise ValueError('Keep the private plugin separate from the public build')
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(module) as z:
        if 'assets/fusion42.dat' in z.namelist() or 'pvzfusion.so' not in z.namelist() or z.testzip():
            raise ValueError('Expected the base ARM64 plugin')
    if len(delta) <= 44 or not delta.startswith(MAGIC) or delta[12:44].hex() != EXPANSION:
        raise ValueError('Expected Fusion 4.2 resource delta')
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        partial = Path(temp) / 'pvzfusion.zip'
        shutil.copyfile(module, partial)
        with zipfile.ZipFile(partial, 'a') as z:
            z.writestr(zip_entry('assets/fusion42.dat'), delta)
        partial.replace(output)
    print('Local plugin', output, output.stat().st_size, 'bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path, help='PC game ZIP or folder containing GameAssembly.dll')
    parser.add_argument('--work', type=Path, default=BUILD)
    parser.add_argument('--toolkit', type=Path, default=BUILD / 'pmunity')
    parser.add_argument('--hlslcc', type=Path, default=BUILD / 'pmhlslcc.exe')
    parser.add_argument('--reuse-conversion', action='store_true')
    parser.add_argument('--module', type=Path, default=ROOT / 'dist/engines/pvzfusion.zip')
    parser.add_argument('--output', type=Path, default=ROOT / 'dist/local/fusion42/pvzfusion.zip')
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    with game_source(args.game, args.work) as base:
        delta = make_delta(
            base, args.work.resolve(), args.toolkit.resolve(), args.hlslcc.resolve(), args.reuse_conversion
        )
    (args.work / 'fusion42.dat').write_bytes(delta)
    package(delta, args.module, args.output)
