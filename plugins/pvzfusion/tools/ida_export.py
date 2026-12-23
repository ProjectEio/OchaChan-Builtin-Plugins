"""Run inside IDA Pro with the PC 4.2 GameAssembly.dll, using Il2CppDumper RVAs."""

import json
import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays
import ida_nalt
import ida_pro
import idc

METHODS = (
    ('GridManager$$GetColumnFromX', 'int', 'column', 'Grid *grid, float x'),
    ('GridManager$$GetRowFromYNormal', 'int', 'row', 'Grid *grid, float y'),
    ('Brain$$TakeDamage', 'void', 'bite', 'Brain *brain, int damage'),
    ('Zombie$$get_CurrentAllHealth', '__int64', 'health', 'Body *body'),
    ('Zombie$$get_TotalAllHealth', '__int64', 'capacity', 'Body *body'),
    ('Zombie$$get_Alive', 'bool', 'alive', 'Body *body'),
)


def export(folder):
    if not ida_hexrays.init_hexrays_plugin():
        raise RuntimeError('Hex-Rays x64 required')
    ida_auto.enable_auto(True)
    if idc.parse_decls(
        """
        typedef struct { char pad[32]; float x, y, width, height[2]; int cols, rows;
                         unsigned char narrow; char reserved[19]; float slope; } Grid;
        typedef struct { char pad[36]; int hp; } Brain;
        typedef struct { char pad[120]; int state; char unused[52]; __int64 hp, maxHP;
                         int armor, maxArmor, shield, maxShield; char tail[135];
                         unsigned char dead; } Body;
    """,
        0,
    ):
        raise ValueError('Failed to set the IL2CPP layout')
    items = json.loads((folder.parent / 'dump/script.json').read_text(encoding='utf-8-sig'))
    functions = {m['Name']: m['Address'] for m in items['ScriptMethod']}
    for symbol, result, name, args in METHODS:
        address = ida_nalt.get_imagebase() + functions[symbol]
        ida_auto.plan_and_wait(address, address + 12, False)
        if not ida_funcs.get_func(address):
            ida_funcs.add_func(address)
        if not idc.set_name(address, 'pf_' + name) or not idc.SetType(
            address, f'{result} __fastcall pf_{name}({args});'
        ):
            raise ValueError(symbol)
        code = str(ida_hexrays.decompile(address))
        (folder / (name + '.c')).write_text(code, encoding='utf8', newline='\n')


if __name__ == '__main__':
    work = Path(idc.get_idb_path()).parent
    try:
        export(work)
    except Exception:  # noqa: BLE001 - exit unattended IDA on any script failure
        (work / 'export-error.txt').write_text(traceback.format_exc(), encoding='utf8')
        ida_pro.qexit(1)
    ida_pro.qexit(0)
