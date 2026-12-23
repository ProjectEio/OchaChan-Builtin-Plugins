"""Follow actual ELF relocations. Export only independent subgraphs for device tests."""

import json
import re
import sys
from collections import defaultdict, deque
from pathlib import Path

import compile_all as cc
from all import WORK
from data_link import TARGET, checked, undefined
from typed import ENTRY

LIB = 'libpvzfusion_native.so'
COMPILER_RT = {
    '__aarch64_cas4_acq_rel',
    '__aarch64_ldadd4_acq_rel',
    '__aarch64_swp4_acq_rel',
    '__divti3',
    'memset',
}


def graph(llvm, obj):
    # Work on the *unmapped* object so routines need neither PE storage
    # nor an initialized metadata table to qualify. The full link is separate.
    defined = set(checked([llvm / 'llvm-nm.exe', '-g', '--defined-only', '-j', obj]).splitlines())
    external = undefined(llvm, obj) - COMPILER_RT
    deps = defaultdict(set)
    parents = defaultdict(set)
    current = None
    sections = set()
    text = checked([llvm / 'llvm-readelf.exe', '-rW', obj])
    for s in text.splitlines():
        if s.startswith('Relocation section'):
            m = re.match(r"Relocation section '\.rela\.text\.([^']+)'", s)
            current = m[1] if m else None
            if current:
                sections.add(current)
        elif current and 'R_AARCH64_' in s:
            target = s.split()[4].removeprefix('.text.')
            deps[current].add(target)
            parents[target].add(current)
    if not sections:
        raise ValueError('ELF function relocations missing')
    blocked = set(external)
    todo = deque(external)
    while todo:
        for user in parents[todo.popleft()]:
            if user not in blocked:
                blocked.add(user)
                todo.append(user)
    return defined - blocked, deps, external


def startup(deps, external):
    doc = json.loads((WORK / 'dump/script.json').read_text(encoding='utf-8-sig'))
    labels = {f"pfz_{r['Address']:08X}": r['Name'] for r in reversed(doc['ScriptMethod'])}
    entries = {r['Name']: f"pfz_{r['Address']:08X}" for r in doc['ScriptMethod'] if r['Name'] in ENTRY}
    labels.update(
        {
            'pfz_00324C30': 'il2cpp_runtime_class_init',
            'pfz_00325450': 'il2cpp_value_box',
            'pfz_00323F80': 'il2cpp_array_element_size',
            'pfz_0036FA60': 'IL2CPP metadata initialization',
            'pfz_0036FCC0': 'IL2CPP null reference exception',
            'pfz_0031A2F0': 'IL2CPP object allocation',
            'pfz_0036EDE0': 'IL2CPP write barrier',
        }
    )
    with (WORK / 'typed/startup.tsv').open('w', encoding='utf8', newline='\n') as stream:
        print('method\tunlinked function\tname\tpath', file=stream)
        for name, root in entries.items():
            seen = {root}
            todo = deque([(root, [root])])
            while todo:
                at, path = todo.popleft()
                if at in external:
                    print(name, at, labels.get(at, ''), ' -> '.join(path), sep='\t', file=stream)
                    continue
                for dep in sorted(deps[at]):
                    if dep.startswith(('pfz_', 'sub_', 'il2cpp_')) and dep not in seen:
                        seen.add(dep)
                        todo.append((dep, [*path, dep]))


def link(llvm, source=None):
    cc.WORK = WORK
    objs = ['typed/arm64/0000.o', source or 'resolved/GameAssembly.arm64.o']
    typed, deps, external = graph(llvm, objs[0])
    startup(deps, external)
    original, _, _ = graph(llvm, objs[1])
    # Never bind an untyped method to a changed prototype. Keep the two
    # namespaces separate, prefer the typed export when both cover an RVA.
    selected = {s for s in typed if re.fullmatch('pfz_[0-9A-F]{8}', s)}
    seen = {int(s[4:], 16) for s in selected}
    for symbol in original:
        m = re.fullmatch(r'sub_18([0-9A-F]{7})', symbol)
        if m and int(m[1], 16) not in seen:
            selected.add(symbol)
    selected.update(
        original.intersection({'pf_column', 'pf_row', 'pf_health', 'pf_alive', 'pf_capacity', 'pf_bite'})
    )
    if not selected:
        raise RuntimeError('No independent functions')
    script = WORK / 'native.map'
    script.write_text('{\n global:\n' + ''.join(f'  {s};\n' for s in sorted(selected)) + ' local: *;\n};\n')
    tmp = WORK / (LIB + '.partial')
    (WORK / LIB).unlink(missing_ok=True)
    checked(
        [
            llvm / 'clang++.exe',
            TARGET,
            '-nostdlib++',
            '-shared',
            '-Wl,--no-undefined,--gc-sections,--strip-all,-z,max-page-size=16384,-soname,' + LIB,
            '-Wl,--version-script=native.map',
            *objs,
            '-o',
            tmp,
        ]
    )
    actual = set(checked([llvm / 'llvm-nm.exe', '-D', '--defined-only', '-j', tmp]).splitlines())
    if actual != selected:
        raise ValueError('Export mismatch')
    tmp.replace(WORK / LIB)
    (WORK / 'native-symbols.txt').write_text(''.join(x + '\n' for x in sorted(selected)))
    print(LIB, len(selected), 'exports including', len(typed), 'typed methods')


if __name__ == '__main__':
    link(Path(sys.argv[1]).resolve())
