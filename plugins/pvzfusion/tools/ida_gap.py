"""IDA worker for outstanding ELF imports. Use the original declaration at the call boundary."""

import json
import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays as hr
import ida_nalt
import ida_pro
import idc


def run(folder):
    if not hr.init_hexrays_plugin():
        raise RuntimeError('Hex-Rays required')
    ida_auto.enable_auto(True)
    image = ida_nalt.get_imagebase()
    job = json.loads((folder / 'job.json').read_text())
    flags = hr.DECOMP_NO_WAIT | hr.DECOMP_NO_CACHE
    rejected = []
    for key, proto in job['decls'].items():
        a = int(key)
        ea = image + a
        if not ida_funcs.get_func(ea):
            idc.create_insn(ea)
            ida_funcs.add_func(ea)
        if not idc.set_name(ea, f'pg_{a:08X}') or not idc.SetType(ea, proto):
            rejected.append(a)
        elif '__noreturn' in proto:
            idc.set_func_flags(ea, idc.get_func_flags(ea) | ida_funcs.FUNC_NORET)
    (folder / 'rejected.json').write_text(json.dumps(rejected))
    for a in job['slots']:
        name = f'pgslot_{a:08X}'
        if idc.set_name(image + a, name):
            idc.SetType(image + a, 'unsigned __int64 ' + name + ';')
    with (folder / 'output.jsonl').open('w', encoding='utf8', newline='\n') as f:
        for a, end in job['targets']:
            ea = image + a
            try:
                ida_auto.plan_and_wait(ea, image + end, False)
                failure = hr.hexrays_failure_t()
                fn = hr.decompile(ea, failure, flags)
                if fn is None:
                    raise ValueError(failure.desc())
                body = str(fn)
                del fn
                if f'pg_{a:08X}(' not in body.partition('{')[0]:
                    raise ValueError('Unknown function label')
                item = {'rva': a, 'c': body, 'partial': 'JUMPOUT(' in body}
            except Exception as error:  # noqa: BLE001 - collect per-method decompiler errors
                item = {'rva': a, 'error': str(error)[:160]}
            print(json.dumps(item), file=f, flush=True)


if __name__ == '__main__':
    path = Path(idc.get_idb_path()).parent
    try:
        run(path)
    except Exception:  # noqa: BLE001 - record exception and terminate unattended IDA
        (path / 'error.txt').write_text(traceback.format_exc(), encoding='utf8')
        ida_pro.qexit(1)
    ida_pro.qexit(0)
