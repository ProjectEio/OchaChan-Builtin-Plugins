"""Static AMD64 to AArch64 translation using Remill instruction semantics and Clang.

Capstone supplies operand locations and direct edges. The instruction effects
come from the upstream Remill selectors. Never import Hex-Rays C or IDBs.
"""

import argparse
import concurrent.futures
import json
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

from all import DLL, HERE, WORK, extract
from data_link import BASE, TARGET, Image

sys.path.insert(0, str(WORK / 'vendor'))
import capstone as cs
from capstone import x86_const as x86

UPSTREAM = '66c488c9911fd9b368e4d0c9647d74239f8bba8b'
ROOT = WORK / 'remill'
SOURCE = ROOT / 'upstream'
INCLUDE = HERE.parent / 'include'
SMOKE = {
    0x485F20,
    0x4860B0,
    0x487220,
    0x48B240,
    0x4915B0,
    0x491600,
    0x4EDF40,
    0x4EF440,
    0x4F1100,
    0x73A060,
    0x74B9E0,
    0x74BAC0,
    0x782480,
    0x7824A0,
    0x781C00,
    0x782070,
    0xB6E5A0,
    0x74B9C0,
    0x74BAA0,
    0x74B580,
}
ALIASES = {'E': 'Z', 'NE': 'NZ', 'A': 'NBE', 'AE': 'NB', 'G': 'NLE', 'GE': 'NL'}
REG = {}
for group in (
    'rax eax ax al ah',
    'rbx ebx bx bl bh',
    'rcx ecx cx cl ch',
    'rdx edx dx dl dh',
    'rdi edi di dil',
    'rsi esi si sil',
    'rbp ebp bp bpl',
    'rsp esp sp spl',
    *(f'r{i} r{i}d r{i}w r{i}b' for i in range(8, 16)),
):
    fields = group.split()
    for reg, suffix in zip(fields, ['qword', 'dword', 'word', 'byte.low', 'byte.high'], strict=False):
        REG[reg] = 's.gpr.' + fields[0] + '.' + suffix


class Unsupported(Exception):
    pass


def command(args, folder=ROOT):
    result = subprocess.run(
        args,
        cwd=folder,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        encoding='utf8',
        errors='replace',
        check=False,
    )
    if result.returncode:
        raise RuntimeError(result.stdout[:1250])
    return result.stdout


def selectors(cc):
    # Select from Remill's own instantiated operand forms, including the
    # zero extension of 32-bit GPR writes and scalar/vector distinctions.
    pp = command([*cc, '-E', '-P', SOURCE / 'lib/Arch/X86/Runtime/Instructions.cpp'])
    choices = {}
    for name, sig in re.findall(r'ISEL_(\w+) \[\[gnu::used\]\] = ([^;]+);', pp):
        op = name.split('_')[0]
        types = re.findall(r'\b(?:R|M|I|MV|V)\d+W?\b', sig)
        if types:
            choices.setdefault((op, tuple(types)), name)
    if ('MOV', ('R32W', 'M32')) not in choices:
        raise ValueError('No Remill selectors')
    return choices


def condition(mnemonic, prefix):
    suffix = mnemonic[len(prefix) :]
    if suffix not in ['E', 'NE', 'A', 'AE', 'G', 'GE', 'B', 'BE', 'L', 'LE', 'O', 'NO', 'S', 'NS', 'P', 'NP']:
        raise Unsupported('condition')
    return prefix + ALIASES.get(suffix, suffix)


class Translator:
    def __init__(self, forms):
        self.forms = forms
        self.image = Image(WORK / 'fixture/data' / DLL)
        self.dis = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_64)
        self.dis.detail = True
        self.const = {}

    def address(self, i, op, write):
        m = op.mem
        if m.segment or i.addr_size != 8:
            raise Unsupported('address mode')
        if m.base == x86.X86_REG_RIP:
            a = i.address + i.size + m.disp - BASE
            info = self.image.scalar(a, op.size)
            if write or i.mnemonic == 'lea' or not info or info[0] != b'.rdata':
                raise Unsupported('global or metadata')
            key = f'k_{a:x}_{op.size}'
            self.const[key] = info[1]
            return f'addr_t({key})'
        if not m.base:
            raise Unsupported('absolute address')
        base = REG.get(i.reg_name(m.base))
        if not base:
            raise Unsupported('base register')
        if m.index:
            index = REG.get(i.reg_name(m.index))
            if not index:
                raise Unsupported('index register')
            base += f'+{index}*{m.scale}'
        return f'{base}+({m.disp})'

    def operand(self, i, op, write, vector=False):
        width = op.size * 8
        if op.type == x86.X86_OP_IMM and not write:
            return f'I{width}', f'0x{op.imm & 0xFFFFFFFFFFFFFFFF:X}ULL'
        if op.type == x86.X86_OP_MEM:
            kind = 'M' if not vector else 'MV'
            if i.mnemonic == 'lea':
                width = 8
            return f'{kind}{width}' + ('W' if write else ''), self.address(i, op, write)
        if op.type != x86.X86_OP_REG:
            raise Unsupported('operand')
        reg = i.reg_name(op.reg)
        if reg.startswith('xmm'):
            return 'V128W' if write else 'V128', f'&s.vec[{int(reg[3:])}].xmm'
        if reg not in REG:
            raise Unsupported('register')
        expr = REG[reg]
        if write and width == 32:
            expr = expr.replace('.dword', '.qword')
        return ('V' if vector else 'R') + str(width) + ('W' if write else ''), ('&' if write else '') + expr

    def translate(self, i):
        op = i.mnemonic.upper()
        operands = i.operands
        if op == 'NOP':
            return ''
        if op in ('CDQE', 'CDQ', 'CQO'):
            return f'ISEL_{op}(nullptr,s);'
        if op == 'MOVABS':
            op = 'MOV'
        if op.startswith('CMOV'):
            op = condition(op, 'CMOV')
        if op.startswith('SET'):
            op = condition(op, 'SET')
        simd = any(o.type == x86.X86_OP_REG and i.reg_name(o.reg).startswith('xmm') for o in operands)

        def arg(idx, write=False):
            return self.operand(i, operands[idx], write, simd and not op.startswith('CVT'))

        direct = None
        if op in ('PUSH', 'POP') and operands[0].type == x86.X86_OP_REG and operands[0].size == 8:
            args = [arg(0, op == 'POP')]
            direct = 'PUSH_GPRv_50_64' if op == 'PUSH' else 'POP_GPRv_58_64'
        elif op in ('TEST', 'CMP', 'COMISS', 'UCOMISS', 'COMISD', 'UCOMISD'):
            args = [arg(0), arg(1)]
        elif op in ('NOT', 'NEG', 'INC', 'DEC'):
            args = [arg(0, True), arg(0)]
        elif op.startswith('SET'):
            args = [arg(0, True)]
        elif op in (
            'MOV',
            'MOVSX',
            'MOVSXD',
            'MOVZX',
            'LEA',
            'MOVD',
            'MOVQ',
            'MOVAPS',
            'MOVUPS',
            'MOVAPD',
            'MOVUPD',
            'MOVSS',
            'MOVSD',
            'MOVDQA',
            'MOVDQU',
            'CVTDQ2PS',
        ) or op.startswith('CMOV'):
            if len(operands) != 2 or (op == 'MOVSD' and not simd):
                raise Unsupported(op)
            args = [arg(0, True), arg(1)]
            if op in ('MOVSS', 'MOVSD') and all(t[0].startswith('V') for t in args):
                direct = 'MOVSD_XMM_XMMsd_XMMsd_0F10' if op == 'MOVSD' else 'MOVSS_XMMss_XMMss_0F10'
            if op == 'CVTDQ2PS' and args[1][0].startswith('M'):
                args[1] = ('MV128', args[1][1])
        elif op == 'IMUL' and len(operands) == 3:
            args = [arg(0, True), arg(1), arg(2)]
        elif (
            op
            in (
                'ADD',
                'SUB',
                'XOR',
                'OR',
                'AND',
                'IMUL',
                'SHL',
                'SHR',
                'SAR',
                'ADDSS',
                'SUBSS',
                'MULSS',
                'DIVSS',
                'ADDSD',
                'SUBSD',
                'MULSD',
                'DIVSD',
                'XORPS',
                'XORPD',
                'ANDPS',
                'ORPS',
                'PXOR',
                'ADDPS',
                'SUBPS',
                'MULPS',
                'DIVPS',
                'MINSS',
                'MAXSS',
            )
            and len(operands) == 2
        ):
            args = [arg(0, True), arg(0), arg(1)]
            if args[-1][0] == 'I8' and op in ('SHL', 'SHR', 'SAR'):
                args[-1] = (f'I{operands[0].size * 8}', args[-1][1])
        elif op == 'SHUFPS':
            args = [arg(0, True), arg(0), arg(1), arg(2)]
            direct = 'SHUFPS_XMMps_' + ('XMMps' if args[2][0] == 'V128' else 'MEMps') + '_IMMb'
        elif op == 'UNPCKLPS':
            args = [arg(0, True), arg(0), arg(1)]
            direct = 'UNPCKLPS_XMMps_' + ('XMMq' if args[2][0] == 'V128' else 'MEMdq')
        elif op in ('CVTSS2SD', 'CVTSD2SS', 'CVTSI2SS', 'CVTSI2SD'):
            args = [arg(0, True), arg(0), arg(1)]
            source = args[2][0]
            if op.startswith('CVTSI'):
                suffix = ('GPR' + source[1:] if source.startswith('R') else 'MEM') + (
                    'd' if operands[1].size == 4 else 'q'
                )
            else:
                suffix = ('XMM' if source == 'V128' else 'MEM') + op[3:5].lower()
            direct = op + '_XMM' + op[-2:].lower() + '_' + suffix
        elif op in ('CVTTSS2SI', 'CVTTSD2SI'):
            kind = op[4:6].lower()
            args = [arg(0, True), arg(1)]
            direct = f'{op}_GPR{operands[0].size * 8}{"d" if operands[0].size == 4 else "q"}_{"XMM" if operands[1].type == x86.X86_OP_REG else "MEM"}{kind}'
        else:
            raise Unsupported('instruction ' + op)
        form = tuple(t for t, _ in args)
        if op == 'CMP' and form[0].startswith('M') and form[1].startswith('R'):
            direct = 'CMP_MEMv_GPRv_' + str(operands[0].size * 8)
        if op in ('DIVSS', 'MULSS') and form == ('V128W', 'V128', 'MV32'):
            # Use the upstream template with the actual 4-byte source width.
            # The generic memory selector would also read 12 adjacent bytes.
            return op + '<V128W,V128,MV32>(nullptr,s,' + ','.join('{' + v + '}' for _, v in args) + ');'
        name = direct or self.forms.get((op, form))
        if not name:
            raise Unsupported('selector ' + op + ' ' + ','.join(form))
        return 'ISEL_' + name + '(nullptr,s,' + ','.join('{' + v + '}' for _, v in args) + ');'

    def lift(self, a, limit):
        raw = self.image.buf
        for section in (b'il2cpp', b'.text'):
            start, vs, off, rs = self.image.sections[section]
            if start <= a < start + min(vs, rs):
                pos = off + a - start
                end = min(limit, start + min(vs, rs))
                break
        else:
            raise Unsupported('non-code')
        pending = [a]
        nodes = {}
        ranges = set()
        has_ret = False
        self.const = {}
        self.deps = set()
        while pending:
            pc = pending.pop()
            if pc in nodes:
                continue
            if not a <= pc < end:
                raise Unsupported('external edge')
            if len(nodes) >= 128:
                raise Unsupported('large graph')
            p = pos + pc - a
            i = next(self.dis.disasm(raw[p : p + min(15, end - pc)], BASE + pc, 1), None)
            if i is None:
                raise Unsupported('decode')
            nxt = pc + i.size
            if ranges.intersection(range(pc, nxt)):
                raise Unsupported('overlap')
            ranges.update(range(pc, nxt))
            if i.mnemonic == 'call':
                if i.operands[0].type != x86.X86_OP_IMM:
                    raise Unsupported('indirect call')
                target = i.operands[0].imm - BASE
                if target not in self.labels:
                    raise Unsupported('native import')
                self.deps.add(target)
                body = f'ISEL_CALL_NEAR_RELBRd_64(nullptr,s,{{{BASE + target}ULL}},{{&s.gpr.rip.qword}},{{{BASE + nxt}ULL}},{{&resume}});rm_{target:08X}(s);if(s.gpr.rip.qword!=resume){{__remill_error(s,resume,nullptr);return;}}goto L{nxt:x};'
                pending.append(nxt)
            elif i.mnemonic == 'ret' and not i.operands:
                body = 'ISEL_RET_NEAR_64(nullptr,s,{&s.gpr.rip.qword});return;'
                has_ret = True
            elif i.mnemonic.startswith('j'):
                if i.operands[0].type != x86.X86_OP_IMM:
                    raise Unsupported('indirect jump')
                target = i.operands[0].imm - BASE
                if i.mnemonic == 'jmp' and target != a and target in self.labels:
                    self.deps.add(target)
                    nodes[pc] = (
                        f'ISEL_JMP_RELBRd(nullptr,s,{{{BASE + target}ULL}},{{&s.gpr.rip.qword}});rm_{target:08X}(s);return;'
                    )
                    has_ret = True
                    continue
                if target <= pc:
                    raise Unsupported('back edge')
                pending.append(target)
                if i.mnemonic == 'jmp':
                    body = f'goto L{target:x};'
                else:
                    cond = condition(i.mnemonic.upper(), 'J')
                    body = f'ISEL_{cond}_RELBRb(nullptr,s,{{&taken}},{{{BASE + target}ULL}},{{{BASE + nxt}ULL}},{{&s.gpr.rip.qword}});if(taken)goto L{target:x};goto L{nxt:x};'
                    pending.append(nxt)
            else:
                body = self.translate(i) + f'goto L{nxt:x};'
                pending.append(nxt)
            nodes[pc] = body
        if not has_ret:
            raise Unsupported('no return')
        lines = [f'extern "C" void rm_{t:08X}(State &);' for t in sorted(self.deps)]
        lines.extend([f'extern "C" void rm_{a:08X}(State &s) {{', 'uint8_t taken; uint64_t resume;'])
        for key, b in self.const.items():
            lines.append(f'alignas(16) static const uint8_t {key}[]={{' + ','.join(str(x) for x in b) + '};')
        lines.extend(f'L{pc:x}: {body}' for pc, body in sorted(nodes.items()))
        return '\n'.join([*lines, '}']) + '\n', len(nodes)


def build_smoke_or_all(llvm, jobs, smoke):
    output = ROOT / ('smoke' if smoke else 'all')
    output.mkdir(parents=True, exist_ok=True)
    if command(['git', 'rev-parse', 'HEAD'], SOURCE).strip() != UPSTREAM:
        raise ValueError('Use the pinned Remill commit')
    clang = llvm / 'clang++.exe'
    cc = [
        clang,
        TARGET,
        '-std=c++17',
        '-I',
        SOURCE / 'include',
        '-I',
        SOURCE,
        '-I',
        INCLUDE,
        '-I',
        output,
        '-DADDRESS_SIZE_BITS=64',
        '-DHAS_FEATURE_AVX=0',
        '-DHAS_FEATURE_AVX512=0',
        '-fno-exceptions',
        '-fno-rtti',
        '-fno-strict-aliasing',
        '-fPIC',
        '-Wno-everything',
        '-ferror-limit=4',
        '-ffunction-sections',
        '-fdata-sections',
        '-fvisibility=hidden',
    ]
    tr = Translator(selectors(cc))
    doc = json.loads((WORK / 'dump/script.json').read_text(encoding='utf-8-sig'))
    addresses = sorted(set(doc['Addresses']))
    tr.labels = set(addresses)
    labels = {r['Address']: r['Name'] for r in doc['ScriptMethod']}
    results = {}
    accepted = {}
    dependencies = {}
    counts = Counter()
    for index, a in enumerate(addresses):
        if smoke and a not in SMOKE:
            continue
        limit = min(a + 1024, addresses[index + 1] if index + 1 < len(addresses) else 0x2BFC000)
        try:
            body, n = tr.lift(a, limit)
            accepted[a] = body
            dependencies[a] = tr.deps
            results[a] = ('translated', n)
        except Unsupported as e:
            results[a] = (str(e), 0)
        counts[results[a][0]] += 1
        if not smoke and index % 25000 == 0:
            print('scanned', index, 'translated', len(accepted), flush=True)
    # Resolve whole direct-call graphs. Leave recursion, open paths and
    # unbounded chains unlinked, without substituting empty callees.
    ready = set()
    for _ in range(16):
        next_ready = {a for a, refs in dependencies.items() if refs <= ready}
        if ready == next_ready:
            break
        ready = next_ready
    for a in set(accepted) - ready:
        del accepted[a]
        results[a] = ('unresolved callee', 0)
    counts = Counter(status for status, _ in results.values())
    with (output / 'calls.tsv').open('w', encoding='utf8', newline='\n') as f:
        for a, refs in dependencies.items():
            for t in sorted(refs):
                print(hex(a), hex(t), int(a in ready), sep='\t', file=f)
    with (output / 'methods.tsv').open('w', encoding='utf8', newline='\n') as f:
        print('rva\tmethod\tresult\tinstructions', file=f)
        for a, (result, n) in results.items():
            print(hex(a), labels.get(a, ''), result, n, sep='\t', file=f)
    print('Candidates', len(accepted), 'of', len(results), counts.most_common(6), flush=True)
    if SMOKE - set(accepted):
        raise ValueError({hex(a): results.get(a) for a in SMOKE - set(accepted)})
    units = []
    keys = sorted(accepted)
    for j in range(0, len(keys), 512):
        name = f'block_{j // 512:04d}'
        src = '#include "pfz_remill.hpp"\n' + ''.join(accepted[a] for a in keys[j : j + 512])
        units.append((name, src))
    with (output / 'entries.inc').open('w', encoding='utf8', newline='\n') as f:
        for a in keys:
            print(f'extern "C" void rm_{a:08X}(State &);', file=f)
        print('const Entry entries[] = {', file=f)
        for a in keys:
            print(f'{{0x{a:08X},rm_{a:08X}}},', file=f)
        print('};', file=f)
    units.append(('dispatch', '#include "pfz_dispatch.hpp"\n'))

    def compile_unit(item):
        name, src = item
        (output / f'{name}.cpp').write_text(src, encoding='utf8', newline='\n')
        command([*cc, '-O2', '-emit-llvm', '-c', name + '.cpp', '-o', name + '.bc'], output)
        command([clang, TARGET, '-O2', '-fPIC', '-c', name + '.bc', '-o', name + '.o'], output)
        return name + '.o'

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        objs = list(pool.map(compile_unit, units))
    (output / 'objects.rsp').write_text('\n'.join(objs) + '\n')
    lib = 'libpvzfusion_remill.so'
    command(
        [
            clang,
            TARGET,
            '-shared',
            '-nostdlib++',
            '-Wl,--no-undefined,--gc-sections,-z,max-page-size=16384,-soname,' + lib,
            '@objects.rsp',
            '-o',
            lib + '.tmp',
        ],
        output,
    )
    actual = set(command([llvm / 'llvm-nm.exe', '-j', '--defined-only', lib + '.tmp'], output).splitlines())
    if {s for s in actual if s.startswith('rm_')} != {f'rm_{a:08X}' for a in keys}:
        raise ValueError('ELF function coverage mismatch')
    (output / (lib + '.tmp')).replace(output / lib)
    summary = {
        'remill': UPSTREAM,
        'scanned': len(results),
        'linked': len(accepted),
        'instructions': sum(n for _, n in results.values()),
        'reasons': counts,
    }
    (output / 'summary.json').write_text(json.dumps(summary, indent=2))
    print(
        'ARM64',
        output / lib,
        summary['linked'],
        'functions',
        summary['instructions'],
        'instructions',
        flush=True,
    )


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--llvm', type=Path, required=True)
    parser.add_argument('--smoke', action='store_true')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--zip', type=Path)
    opts = parser.parse_args()
    if opts.zip:
        extract(opts.zip)
    build_smoke_or_all(opts.llvm.resolve(strict=True), opts.jobs, opts.smoke)
