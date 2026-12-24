"""Run ordinary C++ ELF modules with the actual Android linker on a connected device."""
import argparse
import shutil
import subprocess
import tempfile
import uuid
from pathlib import Path

from android_scenarios import LLVM, ROOT, SDK


def run(*cmd):
    subprocess.run([str(x) for x in cmd], cwd=ROOT, check=True)


def check(tmp, args):
    runner = tmp / 'test'
    bundle = runner / 'plugins'
    bundle.mkdir(parents=True)
    cxx = [LLVM / 'clang++.exe', '--target=aarch64-linux-android34',
           '-std=c++20', '-O2', '-Wall', '-Wextra', '-I', 'sdk/include', '-I', 'native']
    engine = ['native/elf_loader.cpp', 'native/engine.cpp', '-ldl', '-static-libstdc++']
    run(*cxx, 'tests/elf_loader_test.cpp', *engine, '-o', runner / 'check')
    run(*cxx, 'tests/frame_transport.cpp', 'native/bridge.cpp', *engine, '-o', runner / 'frames')
    run(LLVM / 'clang.exe', '--target=aarch64-linux-android34', '-std=c11', '-O2',
        '-Wall', '-Wextra', '-fPIC', '-shared', '-I', 'sdk/include', 'tests/pipeline.c',
        '-o', runner / 'pipeline.so')
    dep = 'libocha_fixture_dep.so'
    plugin = bundle / 'fixture.so'
    common = [*cxx, '-fPIC', '-shared', 'tests/elf_plugin.cpp', '-Wl,-rpath,$ORIGIN']
    run(*common, '-DOCHA_TEST_DEPENDENCY', '-Wl,-soname,' + dep, '-o', bundle / dep)
    run(*common, '-fno-builtin-memset', '-Wl,--pack-dyn-relocs=android+relr',
        '-L', bundle, '-locha_fixture_dep', '-o', plugin)
    elf = subprocess.check_output([LLVM / 'llvm-readelf.exe', '--wide', '--dynamic',
                                   '--dyn-syms', plugin], encoding='utf-8')
    assert any(' UND ' in line and ' memset' in line for line in elf.splitlines())
    assert '$ORIGIN' in elf and dep in elf and 'RELR' in elf
    shutil.copy2(LLVM.parent / 'sysroot/usr/lib/aarch64-linux-android/libc++_shared.so', bundle)
    shutil.copy2(plugin, runner / 'missing.so')
    shutil.copy2(bundle / 'libc++_shared.so', runner)
    binaries = []
    if args.modules:
        shutil.copy2(args.modules / 'libocha.so', runner)
        for manifest in sorted((ROOT / 'plugins').glob('*/ocha.ini')):
            name = manifest.parent.name + '.so'
            shutil.copy2(args.modules / name, bundle)
            binaries.append(name)
    adb = [SDK / 'platform-tools/adb.exe']
    if args.serial:
        adb += ['-s', args.serial]
    remote = '/data/local/tmp/ocha-linker-' + uuid.uuid4().hex
    run(*adb, 'shell', 'mkdir', remote)
    try:
        run(*adb, 'push', runner, remote + '/')
        base = remote + '/test/'
        run(*adb, 'shell', 'chmod', '700', base + 'check', base + 'frames')
        run(*adb, 'shell', base + 'check', base + 'missing.so', base + 'plugins/fixture.so',
            *([base + 'libocha.so'] if args.modules else []),
            *(base + 'plugins/' + name for name in binaries))
        run(*adb, 'shell', base + 'frames', base + 'pipeline.so', base + 'scratch')
    finally:
        run(*adb, 'shell', 'rm', '-r', remote)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--serial')
    parser.add_argument('--modules', type=Path, help='also load all plugins from this CMake output')
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), parser.parse_args())
