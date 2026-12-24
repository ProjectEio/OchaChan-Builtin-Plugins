"""Compare the plug-in's PC hit regions to a local STEINS;GATE Game.exe.

Only reads numeric layout, media indices, colors and glyph advances. Does not load the executable, load DLLs or
access installed software. The generated header is sufficient for Android.
"""
import argparse
from itertools import batched
from pathlib import Path
from struct import Struct

ROW = Struct("<8i")
HEADER = Path(__file__).resolve().parents[1] / "plugins/mages/src/pc_layout.hpp"
# Table name, record count, unique signature row (id, parent, local, x, y, w, h, flags).
TABLES = [
    ("title", 14, (0, 65535, 0, 1555, 114, 198, 46, 9)),
    ("system", 12, (0, 65535, 0, 96, 177, 321, 57, 9)),
    ("dialogue", 4, (1, 65535, 0, 0, 1036, 110, 44, 9)),
    ("album", 20, (1, 65535, 0, 171, 150, 366, 208, 9)),
    ("music", 21, (1, 65535, 0, 333, 255, 1443, 42, 9)),
    ("movies", 11, (9, 65535, 0, 1791, 594, 37, 337, 9)),
    ("settings", 46, (1, 65535, 0, 82, 94, 100, 100, 0)),
    ("tips", 8, (2, 65535, 0, 522, 144, 34, 795, 9)),
    ("backlog", 4, (1, 65535, 0, 213, 141, 1485, 840, 9)),
    ("save", 23, (0, 65535, 0, 112, 129, 790, 168, 9)),
    ("phone", 48, (1, 65535, 0, 1360, 217, 414, 476, 0)),
    ("help", 3, (1, 65535, 0, 1692, 935, 60, 32, 9)),
]


def regions(data, name, count, signature):
    pattern = ROW.pack(*signature)
    pos = data.find(pattern)
    if pos < 0 or pos % 4 or data.find(pattern, pos + 1) >= 0:
        raise ValueError(f"Unrecognised PC {name} table")
    # The PC file lists the page tabs before the eight save slots.
    start = pos - ROW.size * (6 if name == "save" else signature[0])
    end = start + count * ROW.size
    if start < 0 or end + ROW.size > len(data):
        raise ValueError(f"Truncated PC {name} table")
    rows = sorted(ROW.iter_unpack(data[start:end]))
    if ROW.unpack_from(data, end)[0] != (48 if name == "phone" else -1):
        raise ValueError(f"Incorrect PC {name} table size")
    rects = []
    for index, (ident, parent, local, x, y, w, h, _) in enumerate(rows):
        if ident != index or local not in (0, 1) or (local and not 0 <= parent < index):
            raise ValueError(f"Invalid PC {name} region {index}")
        if local:
            x += rects[parent][0]
            y += rects[parent][1]
        if x < 0 or y < 0 or w <= 0 or h <= 0 or x + w > 1920 or y + h > 1080:
            raise ValueError(f"Out-of-bounds PC {name} region {index}")
        rects.append((x, y, w, h))
    return rects


def generate(data):
    if data[:2] != b"MZ":
        raise ValueError("Expected Game.exe")
    lines = [
        "#pragma once",
        "// Numeric PC design coordinates. Verify with tools/steinsgate_layout.py.",
        "// Child hit regions have been translated to absolute coordinates.",
        "namespace ocha::mages::layout {",
        "struct Box {",
        "    int x, y, w, h;",
        "};",
        "constexpr float px(float value) { return value * (2.f / 3.f); }",
        "// clang-format off",
    ]
    for name, count, signature in TABLES:
        lines.append(f"inline constexpr Box {name}[] = {{")
        for i, (x, y, w, h) in enumerate(regions(data, name, count, signature)):
            lines.append(f"    {{{x:4}, {y:4}, {w:4}, {h:4}}}, // {i}")
        lines.append("};")
    # Small media tables live next to the menu definitions in this build.
    # The song list uses non-loop OGG entries and is not sorted by MPK id.
    for label, signature, fmt, upper in (
        ("tracks", bytes([0, 1, 3, 5, 43, 47, 7, 41, 45]), "<35B", 83),
        ("reels", Struct("<6i").pack(32, 34, 35, 1, 3, 4), "<12i", 38),
    ):
        pos = data.find(signature)
        layout = Struct(fmt)
        if pos < 0 or pos + layout.size > len(data) or data.find(signature, pos + 1) >= 0:
            raise ValueError(f"Unrecognised PC table {label}")
        indices = layout.unpack_from(data, pos)
        if min(indices) < 0 or max(indices) >= upper or len(set(indices)) != len(indices):
            raise ValueError(f"Invalid PC table {label}")
        lines.append(f"inline constexpr unsigned char {label}[] = {{")
        lines.extend("    " + ", ".join(map(str, row)) + "," for row in batched(indices, 12))
        lines.append("};")
    # SC3 inline styles index foreground and outline colors separately.
    # The PC stores 24-bit RGB pairs. The Android renderer also uses RGB
    # tints but writes cached glyphs into little-endian RGBA pixels.
    signature = Struct("<6I").pack(0xffffff, 0, 0x5080ff, 0, 0xff7080, 0)
    pos = data.find(signature)
    colors = Struct("<80I")
    if pos < 0 or pos + colors.size > len(data) or data.find(signature, pos + 1) >= 0:
        raise ValueError("Unrecognised PC text palette")
    values = colors.unpack_from(data, pos)
    if max(values) > 0xffffff:
        raise ValueError("Invalid PC text palette")
    lines.append("inline constexpr unsigned textColors[][2] = {")
    lines.extend(f"    {{0x{ink:06x}, 0x{edge:06x}}}," for ink, edge in batched(values, 2))
    lines.append("};")
    # Latin and punctuation widths, in 1/32 em. The CJK range is uniformly full width.
    sig = bytes([32] + [17] * 127 + [22, 14, 20, 20, 21])
    base = data.find(sig)
    if base < 0 or data.find(sig, base + 1) >= 0:
        raise ValueError("Unrecognised PC font metrics")
    widths = data[base:base + 384]
    if len(widths) != 384 or min(widths) <= 0 or max(widths) > 32:
        raise ValueError("Invalid PC font metrics")
    lines.append("inline constexpr unsigned char advance[] = {")
    lines.extend("    " + ", ".join(f"{width:2}" for width in row) + "," for row in batched(widths, 16))
    lines.append("};")
    lines.extend(["// clang-format on", "} // namespace ocha::mages::layout", ""])
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--write", action="store_true", help="Regenerate the checked-in header")
    args = parser.parse_args()
    if args.game.stat().st_size > 64 * 1024 * 1024:
        parser.error("Unexpected Game.exe size")
    header = generate(args.game.read_bytes())
    if args.write:
        HEADER.write_text(header, encoding="utf-8", newline="\n")
    if HEADER.read_text(encoding="utf-8") != header:
        parser.error(f"PC coordinates differ from {HEADER}")
    print(f"Verified {sum(table[1] for table in TABLES)} PC regions in {len(TABLES)} tables")


if __name__ == "__main__":
    main()
