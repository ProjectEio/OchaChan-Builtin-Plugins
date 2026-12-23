"""IDAPython. Apply signatures before decompilation in a private copy of the IDB."""

import json
import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays as hr
import ida_nalt
import ida_pro
import idc


def export(folder):
    if not hr.init_hexrays_plugin():
        raise RuntimeError('Hex-Rays x64 required')
    base = ida_nalt.get_imagebase()
    spec = json.loads((folder / 'plan.json').read_text())
    ida_auto.enable_auto(True)
    rejected = {}
    for k, decl in spec['types'].items():
        ea = base + int(k)
        name = f'pfz_{int(k):08X}'
        if not ida_funcs.get_func(ea):
            idc.create_insn(ea)
            ida_funcs.add_func(ea)
        if not idc.set_name(ea, name) or not idc.SetType(ea, decl):
            rejected[k] = decl
            continue
        if '__noreturn' in decl:
            idc.set_func_flags(ea, idc.get_func_flags(ea) | ida_funcs.FUNC_NORET)
    (folder / 'rejected.json').write_text(json.dumps(rejected, indent=2))
    for a in spec['slots']:
        name = f'pfslot_{base + a:X}'
        if not idc.set_name(base + a, name) or not idc.SetType(base + a, f'unsigned __int64 {name};'):
            raise ValueError(f'Cannot name metadata slot {a:x}')
    flags = hr.DECOMP_NO_WAIT | hr.DECOMP_NO_CACHE
    with (folder / 'c/0000.jsonl').open('w', encoding='utf8', newline='\n') as f:
        for k, end in spec['targets'].items():
            ea = base + int(k)
            try:
                ida_auto.plan_and_wait(ea, base + end, False)
                fn = ida_funcs.get_func(ea)
                if k in rejected or not fn or fn.start_ea != ea:
                    raise ValueError('Missing entry or type')
                failure = hr.hexrays_failure_t()
                code = hr.decompile(ea, failure, flags)
                if code is None:
                    raise ValueError(failure.desc())
                body = str(code)
                if '{' not in body or f'pfz_{int(k):08X}(' not in body.split('{', 1)[0]:
                    raise ValueError('Unexpected IDA signature')
                row = {'rva': int(k), 'c': body, 'partial': 'JUMPOUT(' in body}
                del code
            except Exception as exc:  # noqa: BLE001 - record IDAPython failures per entry
                row = {'rva': int(k), 'error': str(exc)[:250]}
            print(json.dumps(row, ensure_ascii=False), file=f, flush=True)
    hr.clear_cached_cfuncs()


if __name__ == '__main__':
    work = Path(idc.get_idb_path()).parent
    try:
        export(work)
    except Exception:  # noqa: BLE001 - save the traceback and exit unattended IDA
        (work / 'error.log').write_text(traceback.format_exc(), encoding='utf8')
        ida_pro.qexit(1)
    ida_pro.qexit(0)
