"""Build the desktop shader translator for private Fusion 4.2 conversions."""

import argparse
import concurrent.futures
import hashlib
import os
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
from pathlib import Path

if __package__:
    from .android_env import wrap_compiler
    from .pvzfusion_android import BUILD
else:
    from android_env import wrap_compiler
    from pvzfusion_android import BUILD

TOOLKIT = '6a243dc6eb41396efbe9e42bd9b31ebec747f3ca'
TOOLKIT_URL = 'https://github.com/Producdevity/portmaster-unity-toolkit.git'
HLSLCC = '3ea1fcd6bd0ac445bc078de0bf32f0950188577b'
HLSLCC_URL = f'https://codeload.github.com/Unity-Technologies/HLSLcc/tar.gz/{HLSLCC}'
HLSLCC_SHA = 'f07b9c04c1090216b0d434d3b87ad986b2231257ecb76f42de9dd4c12224f2a0'


def checkout(toolkit, offline):
    if not toolkit.exists():
        if offline:
            raise FileNotFoundError(f'Offline checkout missing {toolkit}')
        toolkit.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=toolkit.parent) as staging:
            dest = Path(staging) / 'pmunity'
            subprocess.run(['git', 'init', '--quiet', dest], check=True)
            subprocess.run(['git', '-C', dest, 'fetch', '--depth=1', TOOLKIT_URL, TOOLKIT], check=True)
            subprocess.run(['git', '-C', dest, 'checkout', '--detach', TOOLKIT], check=True)
            dest.rename(toolkit)
    revision = subprocess.check_output(['git', '-C', toolkit, 'rev-parse', 'HEAD'], text=True).strip()
    if revision != TOOLKIT:
        raise ValueError(f'Expected portmaster-unity-toolkit {TOOLKIT} in {toolkit}')


def source(archive, offline):
    if archive.is_file():
        data = archive.read_bytes()
    elif offline:
        raise FileNotFoundError(f'Offline HLSLcc source missing {archive}')
    else:
        with urllib.request.urlopen(HLSLCC_URL, timeout=120) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != HLSLCC_SHA:
        raise ValueError(f'Unexpected HLSLcc source in {archive}')
    if not archive.exists():
        archive.parent.mkdir(parents=True, exist_ok=True)
        archive.write_bytes(data)


def compile_tool(source_dir, toolkit, output, jobs):
    flags = [
        '-I' + str(source_dir / p) for p in ('.', 'include', 'src', 'src/cbstring', 'src/internal_includes')
    ]
    flags.extend(['-w', '-O2', '-DNDEBUG', '-D_CRT_SECURE_NO_WARNINGS'])
    wrapper = toolkit / 'tools/hlslcc/pmhlslcc.cpp'
    if os.name == 'nt':
        # DXBC and GLSL lengths refer to bytes. CRT text mode changes LF and
        # truncates input at 0x1a, corrupting the long-running pipe protocol.
        text = wrapper.read_text(encoding='utf8')
        marker = 'int main(int argc, char **argv)\n{'
        if text.count(marker) != 1:
            raise ValueError('Unexpected pmhlslcc source')
        binary_stdio = '\n_setmode(_fileno(stdin),_O_BINARY);\n_setmode(_fileno(stdout),_O_BINARY);\n'
        wrapper = source_dir.parent / 'pmhlslcc.cpp'
        wrapper.write_text(
            '#include <io.h>\n#include <fcntl.h>\n' + text.replace(marker, marker + binary_stdio),
            encoding='utf8',
        )

    def compile_one(file):
        obj = source_dir.parent / (file.name + '.o')
        compiler = 'clang' if file.suffix == '.c' else 'clang++'
        subprocess.run([*wrap_compiler(compiler), *flags, '-c', file, '-o', obj], cwd=obj.parent, check=True)
        return obj

    files = [source_dir / 'src/cbstring' / n for n in ('bsafe.c', 'bstraux.c', 'bstrlib.c')]
    files.extend(sorted((source_dir / 'src').glob('*.cpp')))
    files.append(wrapper)
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        objects = list(pool.map(compile_one, files))
    binary = source_dir.parent / output.name
    subprocess.run(['clang++', *objects, '-o', binary], cwd=binary.parent, check=True)
    binary.replace(output)


def build(toolkit, archive, output, jobs, offline):
    if not shutil.which('clang++') or not shutil.which('clang'):
        raise FileNotFoundError('Install desktop LLVM clang and clang++ first')
    checkout(toolkit, offline)
    source(archive, offline)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as staging:
        with tarfile.open(archive) as tar:
            tar.extractall(staging, filter='data')
        compile_tool(Path(staging) / ('HLSLcc-' + HLSLCC), toolkit, output, jobs)
    print('Built', output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--offline', action='store_true', default=os.getenv('OCHA_OFFLINE') == '1')
    parser.add_argument('--toolkit', type=Path, default=BUILD / 'pmunity')
    parser.add_argument('--archive', type=Path, default=BUILD / 'hlslcc.tgz')
    parser.add_argument('--output', type=Path, default=BUILD / 'pmhlslcc.exe')
    parser.add_argument('-j', type=int, default=4)
    args = parser.parse_args()
    build(args.toolkit.resolve(), args.archive.resolve(), args.output.resolve(), args.j, args.offline)
