"""Run inside IDA Pro on the supported Windows x64 build, never on the PCK."""

import traceback
from pathlib import Path

import ida_auto
import ida_funcs
import ida_hexrays
import ida_nalt
import ida_pro
import idc

FUNCTIONS = (
    ("bt_ticks", 0x7DC0, 71, "unsigned __int64 __usercall bt_ticks@<rax>(unsigned __int64 *ctx@<rcx>);"),
    ("bt_delay", 0xB930, 44, "void __usercall bt_delay(unsigned int usec@<edx>);"),
    ("bt_get8", 0x1C1E0D0, 31, "unsigned char __usercall bt_get8@<al>(bt_cursor *cursor@<rcx>);"),
    ("bt_read", 0x1C2FB70, 242, ("unsigned __int64 __usercall bt_read@<rax>(bt_cursor *cursor@<rcx>, "
     "unsigned char *dst@<rdx>, unsigned __int64 count@<r8>);")),
)


def export(folder):
    if not ida_hexrays.init_hexrays_plugin():
        raise RuntimeError("Hex-Rays x64 is required")
    ida_auto.enable_auto(True)
    if idc.parse_decls("typedef struct { unsigned __int64 reserved[2]; unsigned char *data; "
                       "unsigned __int64 length, pos; } bt_cursor;", 0):
        raise ValueError("Cannot declare the PC file cursor")
    # Original copy and message calls. Neither references a PC object on Android.
    for rva, declaration in (
        (0x1EC6CD0, "void __usercall bt_copy(void *dst@<rcx>, void *src@<rdx>, unsigned __int64 n@<r8>);"),
        (0x1A212C0, ("void __usercall bt_warn(const char *fn@<rcx>, const char *file@<rdx>, "
                    "int line@<r8d>, const char *msg@<r9>);")),
        (0x1A21560, ("void __usercall bt_error(const char *fn@<rcx>, const char *file@<rdx>, "
                    "int line@<r8d>, const char *msg@<r9>);")),
    ):
        address = ida_nalt.get_imagebase() + rva
        idc.set_name(address, declaration.split("(")[0].split()[-1])
        if not idc.SetType(address, declaration):
            raise ValueError(declaration)
    for name, rva, size, declaration in FUNCTIONS:
        address = ida_nalt.get_imagebase() + rva
        ida_auto.plan_and_wait(address, address + size, False)
        function = ida_funcs.get_func(address)
        # The delay routine has two tail calls separated by alignment padding.
        if not function:
            ida_funcs.add_func(address, address + size)
            function = ida_funcs.get_func(address)
        if not function or function.start_ea != address:
            raise ValueError(f"Unexpected function range for {name}")
        idc.set_name(address, name)
        if not idc.SetType(address, declaration):
            raise ValueError(declaration)
        code = str(ida_hexrays.decompile(address))
        (folder / (name + ".c")).write_text(code, encoding="utf8", newline="\n")


if __name__ == "__main__":
    directory = Path(idc.get_idb_path()).parent
    try:
        export(directory)
    except Exception:  # noqa: BLE001 - every IDAPython failure must terminate unattended idat
        (directory / "export-error.txt").write_text(traceback.format_exc(), encoding="utf8")
        ida_pro.qexit(1)
    ida_pro.qexit(0)
