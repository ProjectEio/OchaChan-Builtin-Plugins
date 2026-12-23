"""IDAPython worker for the user's own offline GameAssembly.i64 database."""

import json
import time
import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays as hr
import ida_nalt
import ida_pro
import idc


def export(work):
    if not hr.init_hexrays_plugin():
        raise RuntimeError('Hex-Rays x64 required')
    root = work.parent
    image = ida_nalt.get_imagebase()
    flags = hr.DECOMP_NO_WAIT | hr.DECOMP_NO_CACHE
    ida_auto.enable_auto(True)
    while True:
        task = next(work.glob('*.job'), None)
        if task is None:
            if (work / 'stop').exists():
                return
            time.sleep(0.15)
            continue
        batch = task.stem
        out = root / 'c' / (batch + '.jsonl')
        temp = out.with_suffix('.partial')
        window = json.loads(task.read_text())
        first = window['addresses'][0]
        ida_auto.plan_and_wait(image + first, image + window['stop'], False)
        with temp.open('w', encoding='utf-8', newline='\n') as stream:
            for rva in window['addresses']:
                ea = image + rva
                try:
                    fn = ida_funcs.get_func(ea)
                    if not fn or fn.start_ea != ea:
                        ida_auto.plan_and_wait(ea, ea + 16, False)
                        fn = ida_funcs.get_func(ea)
                    if not fn:
                        ida_funcs.add_func(ea)
                        fn = ida_funcs.get_func(ea)
                    if not fn or fn.start_ea != ea:
                        raise ValueError('function start unavailable')
                    failure = hr.hexrays_failure_t()
                    cfunc = hr.decompile(ea, failure, flags)
                    if cfunc is None:
                        raise ValueError(failure.desc())
                    body = str(cfunc)
                    if not body.strip() or '{' not in body:
                        raise ValueError('empty function body')
                    item = {'rva': rva, 'c': body, 'partial': 'JUMPOUT(' in body}
                    del cfunc
                except Exception as error:  # noqa: BLE001 - record each IDAPython failure by RVA
                    item = {'rva': rva, 'error': str(error)[:350]}
                stream.write(json.dumps(item, ensure_ascii=False) + '\n')
        temp.replace(out)
        task.unlink()
        hr.clear_cached_cfuncs()


if __name__ == '__main__':
    directory = Path(idc.get_idb_path()).parent
    try:
        export(directory)
    except Exception:  # noqa: BLE001 - exit unattended IDA on any script failure
        (directory / 'error.log').write_text(traceback.format_exc(), encoding='utf-8')
        ida_pro.qexit(1)
    ida_pro.qexit(0)
