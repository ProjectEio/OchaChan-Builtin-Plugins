"""Differential CPU tests for the original PE and the generated ARM64 ELF.
Only exercise known methods with no OS, scene or file operations.
"""

import argparse
import json
import random
import re
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'plugins/pvzfusion/tools'))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'build/pvzfusion/vendor'))

import unicorn as uc
from all import ROOT
from all import WORK as BASE_DIR
from data_link import BASE, Image
from remill_aot import SMOKE
from unicorn import arm64_const as arm
from unicorn import x86_const as amd

OBJ = 0x300000
STACK = 0x400000
STATE = 0x500000
EXIT = 0x600000
ELF = 0x10000000
RSP = STACK + 0x808
BOOL = {0x485F20, 0x4915B0, 0x491600, 0x782480, 0x7824A0, 0x74B580}
LONG = {0x74B9E0, 0x74BAC0, 0x74B9C0, 0x74BAA0}
INT = {0x781C00, 0x782070, 0x6B3BA0}
FLOAT = {0x479700, 0x479830}
# Two grid calculations, a damage calculation, and a call followed by
# a tail jump from GoldBungiZombie.Blocked to Zombie.ChangeStatus.
CALLERS = FLOAT | {0x6B3BA0, 0x6CFDB0}


def machines(lib, llvm):
    image = Image(BASE_DIR / 'fixture/data/GameAssembly.dll')
    x = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_64)
    for name in (b'il2cpp', b'.rdata'):
        rva, vs, off, size = image.sections[name]
        x.mem_map(BASE + rva, (vs + 4095) & ~4095)
        x.mem_write(BASE + rva, image.buf[off : off + min(size, vs)])
    binary = lib.read_bytes()
    if binary[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<H', binary, 18)[0] != 183:
        raise ValueError('Need an AArch64 ELF')
    y = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
    pos = struct.unpack_from('<Q', binary, 32)[0]
    size, count = struct.unpack_from('<HH', binary, 54)
    for i in range(count):
        kind, _, off, va, _, file_size, mem_size = struct.unpack_from('<IIQQQQQ', binary, pos + size * i)
        if kind != 1:
            continue
        start = va & ~4095
        y.mem_map(ELF + start, ((va - start + mem_size + 4095) & ~4095))
        y.mem_write(ELF + va, binary[off : off + file_size])
    for machine in (x, y):
        for page in (OBJ, STACK, STATE, EXIT):
            machine.mem_map(page, 4096)
        machine.mem_write(RSP, struct.pack('<Q', EXIT))
    symbols = subprocess.check_output([llvm / 'llvm-nm.exe', '--defined-only', lib], text=True)
    offsets = {
        int(rva, 16): int(off, 16)
        for off, rva in re.findall(r'^([\da-f]+) [tT] rm_([\dA-F]+)$', symbols, re.M)
    }
    return x, y, offsets


def verify(mode, llvm):
    folder = BASE_DIR / 'remill' / mode
    x, y, offsets = machines(folder / 'libpvzfusion_remill.so', llvm)
    rng = random.Random(420)
    cases = 0
    targets = SMOKE | CALLERS if mode == 'all' else SMOKE
    for a in sorted(targets):
        for k in range(32):
            initial = bytearray(1024)

            def put(offset, fmt, value, initial=initial):
                struct.pack_into('<' + fmt, initial, offset, value)

            for p in (
                120,
                176,
                184,
                192,
                196,
                200,
                204,
                252,
                256,
                260,
                272,
                280,
                312,
                316,
                476,
                484,
                488,
                692,
            ):
                put(p, 'i', rng.randint(-3, 10))
            for p in (60, 343, 600, 697, 698):
                put(p, 'B', rng.randrange(2))
            for p, v in (
                (32, -5.5),
                (36, 3.5),
                (40, 1.0),
                (44, 1.5),
                (48, 1.0),
                (80, 0.25 if k % 3 else 0.0),
                (348, 0.75),
                (360, 0.25),
                (364, 0.5),
            ):
                put(p, 'f', v)
            put(52, 'i', 9)
            put(56, 'i', 5)
            if a == 0x6B3BA0:
                put(208, 'i', (k - 8) * 17)
            if a == 0x6CFDB0:
                put(120, 'i', k % 5)
            if k == 0:
                put(176, 'q', 0x2000000123)
            bits = struct.unpack('<I', struct.pack('<f', (k - 16) * 0.5))[0]
            arg = k % 2 if a == 0x485F20 else (k - 13) & 0xFFFFFFFF
            x.mem_write(OBJ, bytes(initial))
            y.mem_write(OBJ, bytes(initial))
            for reg, value in (
                (amd.UC_X86_REG_RAX, 0),
                (amd.UC_X86_REG_RCX, OBJ),
                (amd.UC_X86_REG_RDX, arg),
                (amd.UC_X86_REG_RSP, RSP),
                (amd.UC_X86_REG_XMM1, bits),
                (amd.UC_X86_REG_R8, 0),
            ):
                x.reg_write(reg, value)
            x.emu_start(BASE + a, EXIT, count=256)
            # Static offsets are checked against the pinned Remill layout at build time.
            state = bytearray(3504)
            for off, value in ((2248, OBJ), (2264, arg), (2312, RSP), (2472, BASE + a), (80, bits)):
                struct.pack_into('<Q', state, off, value)
            y.mem_write(STATE, bytes(state))
            y.reg_write(arm.UC_ARM64_REG_X0, STATE)
            y.reg_write(arm.UC_ARM64_REG_SP, STACK + 0xFF0)
            y.reg_write(arm.UC_ARM64_REG_LR, EXIT)
            y.emu_start(ELF + offsets[a], EXIT, count=4096)
            if x.reg_read(amd.UC_X86_REG_RIP) != EXIT or y.reg_read(arm.UC_ARM64_REG_PC) != EXIT:
                raise ValueError(f'Instruction limit at {a:x}')
            guest = y.mem_read(STATE, len(state))

            def qword(off, guest=guest):
                return struct.unpack_from('<Q', guest, off)[0]

            mask = 255 if a in BOOL else 0xFFFFFFFF if a in INT else 0xFFFFFFFFFFFFFFFF if a in LONG else 0
            if (
                (qword(2216) ^ x.reg_read(amd.UC_X86_REG_RAX)) & mask
                or (a in FLOAT and (qword(16) ^ x.reg_read(amd.UC_X86_REG_XMM0)) & 0xFFFFFFFF)
                or qword(2472) != EXIT
                or qword(2312) != x.reg_read(amd.UC_X86_REG_RSP)
                or x.mem_read(OBJ, len(initial)) != y.mem_read(OBJ, len(initial))
            ):
                raise ValueError(f'Differential mismatch RVA {a:#x} case {k}')
            cases += 1
    result = {'mode': mode, 'rvas': len(targets), 'cases': cases, 'backend': 'Unicorn CPU differential'}
    (folder / 'differential.json').write_text(json.dumps(result, indent=2))
    print('PASS', result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--mode', choices=('smoke', 'all'), default='all')
    parser.add_argument('--llvm', type=Path)
    args = parser.parse_args()
    if args.llvm is None:
        sys.path.insert(0, str(ROOT / 'tools'))
        from android_env import LLVM

        args.llvm = LLVM
    verify(args.mode, args.llvm)
