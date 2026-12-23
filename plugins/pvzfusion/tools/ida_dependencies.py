"""IDAPython. Resolve native callees referenced outside the IL2CPP method table."""

import json
import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays as hr
import ida_nalt
import ida_pro
import idautils
import idc


def run(directory):
    if not hr.init_hexrays_plugin():
        raise RuntimeError('Hex-Rays x64 required')
    image = ida_nalt.get_imagebase()
    ida_auto.enable_auto(True)
    targets = set(json.loads((directory / 'targets.json').read_text()))
    for _, _, ea, name in idautils.Entries():
        if name and name.startswith('il2cpp_') and 0 < ea - image < 0x3F7000:
            targets.add(ea - image)
    flags = hr.DECOMP_NO_WAIT | hr.DECOMP_NO_CACHE
    retry = {int(k): v for k, v in json.loads((directory / 'retry.json').read_text()).items()}
    with (
        (directory / 'runtime.jsonl').open('w', encoding='utf8', newline='\n') as stream,
        (directory / 'retried.jsonl').open('w', encoding='utf8', newline='\n') as recovered,
    ):
        for rva in sorted(targets | set(retry)):
            ea = image + rva
            try:
                if rva in retry:
                    ida_auto.plan_and_wait(ea, image + retry[rva], True)
                elif rva < 0x1000 or rva >= 0x3F7000:
                    raise ValueError('Not in the runtime text section')
                else:
                    ida_auto.plan_and_wait(ea, min(ea + 256, image + 0x3F7000), False)
                fn = ida_funcs.get_func(ea)
                if not fn:
                    ida_funcs.add_func(ea)
                    fn = ida_funcs.get_func(ea)
                if not fn or fn.start_ea != ea:
                    raise ValueError('No function start')
                fail = hr.hexrays_failure_t()
                result = hr.decompile(ea, fail, flags)
                if result is None:
                    raise ValueError(fail.desc())
                body = str(result)
                row = {'rva': rva, 'c': body, 'partial': 'JUMPOUT(' in body}
                del result
            except Exception as exc:  # noqa: BLE001 - record each IDAPython failure by RVA
                row = {'rva': rva, 'error': str(exc)[:350]}
            output = recovered if rva in retry else stream
            output.write(json.dumps(row, ensure_ascii=False) + '\n')


if __name__ == '__main__':
    root = Path(idc.get_idb_path()).parent
    try:
        run(root)
    except Exception:  # noqa: BLE001 - exit unattended IDA on any script failure
        (root / 'error.log').write_text(traceback.format_exc(), encoding='utf-8')
        ida_pro.qexit(1)
    ida_pro.qexit(0)
