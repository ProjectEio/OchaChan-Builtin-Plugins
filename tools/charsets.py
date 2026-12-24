"""Generate the character tables used by the native script readers."""
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def _write_table(path, text):
    # Avoid invalidating readers in other builds, or exposing partial headers.
    if path.is_file() and path.read_text(encoding="ascii") == text:
        return
    with TemporaryDirectory(dir=path.parent) as folder:
        staged = Path(folder) / path.name
        staged.write_text(text, encoding="ascii", newline="\n")
        staged.replace(path)


def generate_cp932(tmp):
    table = []
    for first in (*range(0x81, 0xa0), *range(0xe0, 0xfd)):
        for second in range(64, 253):
            char = bytes((first, second)).decode("cp932", errors="replace")[0]
            table.append(str(ord(char)))
    _write_table(
        tmp / "cp932.inc",
        "".join(",".join(table[i:i + 24]) + ",\n" for i in range(0, len(table), 24)),
    )


def _double_byte_rows(codec):
    for lead in range(0x81, 0xff):
        row = [bytes((lead, trail)).decode(codec, "replace") for trail in range(0x40, 0xff)]
        # Invalid pairs and two independent single-byte characters have no entry.
        yield ",".join(str(ord(s)) if len(s) == 1 else "0" for s in row)


def generate_gbk(tmp):
    _write_table(tmp / "pvz_gbk.inc", "".join(row + ",\n" for row in _double_byte_rows("gbk")))


def generate_system4(tmp):
    # Android's libc does not provide Windows-31J / GBK conversion for AliceStart.ini.
    tables = []
    for codec in ("gbk", "cp932"):
        tables.append(f"constexpr unsigned short {codec}[][191] = {{\n")
        tables.extend("{" + row + "},\n" for row in _double_byte_rows(codec))
        tables.append("};\n")
    _write_table(tmp / "system4_charset.inc", "".join(tables))


if __name__ == "__main__":
    output = Path(sys.argv[1])
    generate_cp932(output)
    generate_system4(output)
