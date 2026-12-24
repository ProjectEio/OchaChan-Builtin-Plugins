"""Stage a read-only game fixture and build a separate GLES test plugin for Windows."""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from android_scenarios import LLVM, ROOT, SDK

headers = LLVM.parent / 'sysroot/usr/include'
swift = SDK / 'emulator/lib64/gles_swiftshader'


def build(work):
    # Include Khronos headers only. The desktop compiler provides all standard headers.
    for name in ['EGL', 'GLES3', 'KHR']:
        shutil.copytree(headers / name, work / name, dirs_exist_ok=True)
    libs = []
    for lib in ['libEGL', 'libGLESv2']:
        dll = lib + '.dll'
        names = subprocess.check_output(['llvm-readobj', '--coff-exports', swift / dll], text=True)
        exports = re.findall(r'Name: ((?:egl|gl)\w+)', names)
        if not exports:
            raise ValueError('SwiftShader exports unavailable')
        definition = work / (lib + '.def')
        definition.write_text('LIBRARY ' + dll + '\nEXPORTS\n' + '\n'.join(exports) + '\n')
        path = work / (lib + '.lib')
        subprocess.run(['llvm-dlltool', '-m', 'i386:x86-64', '-d', definition, '-l', path], check=True)
        libs.append(path)
    subprocess.run(['clang++', '-std=c++20', '-O2', '-shared', '-fno-exceptions', '-fno-rtti',
                    '-D_CRT_SECURE_NO_WARNINGS', '-I', work, '-I', 'sdk/include', '-I', 'plugins/shared',
                    '-I', 'plugins/unity/include', '-I', 'third_party/lzma', 'tests/scene_capture.cpp',
                    *libs, '-o', work / 'unity.dll'], cwd=ROOT, check=True)
    (work / 'swiftshader.txt').write_text(str(swift.resolve()), encoding='utf8')


def stage(work):
    src = Path(os.environ.get('OCHA_SCENE_SESSION', ROOT / 'local/hoshizora/session'))
    identifier = (src / 'id').read_text().strip()
    if not re.fullmatch(r'g-[a-f0-9-]+', identifier):
        raise ValueError(identifier)
    src = src / 'library' / identifier
    game = work / 'library' / identifier
    game.mkdir(parents=True)
    for name in ('index.tsv', 'title.txt'):
        shutil.copyfile(src / name, game / name)
    # Hard-link input assets only. All mutable session data is local to this test run.
    shutil.copytree(src / 'data', game / 'data', copy_function=os.link)


if __name__ == '__main__':
    work = Path(sys.argv[1]).resolve()
    work.mkdir(parents=True, exist_ok=True)
    build(work)
    if '--compile-only' not in sys.argv:
        stage(Path(sys.argv[2]))
