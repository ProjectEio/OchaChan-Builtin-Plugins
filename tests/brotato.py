"""Check the Brotato plugin and run a standalone smoke test against the packaged ARM64 shim."""

import argparse
import struct
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.android_env import LLVM, ROOT, SDK
from tools.build import HOST_FLAGS
from tools.check_pack import check_exports, verify_plugin

API = {"brotato_" + name for name in
       ("ticks_usec", "delay_usec", "get8", "read", "mount_pack", "pack_data")}


def make_pack(entries):
    header = struct.pack("<4sIII68xI", b"GDPC", 1, 3, 7, len(entries))
    paths = [(b"res://" + path + b"\0") for path, _ in entries]
    paths = [path.ljust((len(path) + 3) & ~3, b"\0") for path in paths]
    start = len(header) + sum(len(path) + 36 for path in paths)
    index, payload = bytearray(header), bytearray()
    for path, (_, body) in zip(paths, entries, strict=True):
        index.extend(struct.pack("<I", len(path)) + path)
        index.extend(struct.pack("<QQ16x", start + len(payload), len(body)))
        payload.extend(body)
    return index + payload


def check_reader(work, pack):
    reader = work / "reader.exe"
    subprocess.run(["clang++", *HOST_FLAGS, "-Werror", "-I", ROOT, "-I", ROOT / "plugins/shared",
                    ROOT / "tests/brotato_pack.cpp", "-o", reader], check=True)
    script = struct.pack("<4sI16x", b"GDSC", 13)
    entries = [(b"project.binary", b"ECFG1234"), (b"pause.tscn", b"[gd_scene]"),
               (b"singletons/platforms/platform.gdc", script),
               (b"singletons/platforms/local.gdc", script)]
    valid = make_pack(entries)
    cases = {
        "valid": valid,
        "truncated": valid[:-1],
        "wrong version": valid.replace(b"GDSC\r", b"GDSC\x0c"),
        "missing local": make_pack(entries[:-1]),
        "duplicate": make_pack(entries + entries[:1]),
        "native": make_pack([*entries, (b"extra.so", b"elf")]),
        "traversal": make_pack([*entries, (b"../bad", b"x")]),
    }
    fixture = work / "Brotato.pck"
    for label, data in cases.items():
        fixture.write_bytes(data)
        if subprocess.run([reader, fixture], check=False).returncode != int(label != "valid"):
            raise AssertionError(f"Unexpected PCK result for {label}")
    if pack:
        subprocess.run([reader, pack], check=True)
    print("PASS PCK recognition and rejection cases")


def readelf(path, option):
    return subprocess.check_output([LLVM / "llvm-readelf.exe", "--wide", option, path],
                                   encoding="utf-8")


def symbols(path, imported):
    names = set()
    for line in readelf(path, "--dyn-syms").splitlines():
        fields = line.split()
        if len(fields) == 8 and fields[4] == "GLOBAL" and (fields[6] == "UND") == imported:
            names.add(fields[7])
    return names


def check_package(apk, work, require_ida):
    built = ROOT / "build/plugins/brotato.so"
    package = ROOT / "dist/engines/brotato.zip"
    verify_plugin("brotato", package, built)
    check_exports([built])
    engine = work / "libgodo3_android.so"
    shim = work / "libbrotato_deps.so"
    with ZipFile(package) as archive:
        if sum(item.file_size for item in archive.infolist()) > 32 << 20:
            raise ValueError("Package exceeds plugin installation size limit")
        for path in (engine, shim):
            path.write_bytes(archive.read(path.name))
            if path.read_bytes() != (ROOT / "build/brotato/lib/arm64-v8a" / path.name).read_bytes():
                raise ValueError(f"Stale plugin library {path.name}")
            if path.name in readelf(built, "--dynamic"):
                raise ValueError(f"Plugin would load {path.name} before start")
    if apk:
        with ZipFile(apk) as archive:
            if any("brotato" in p.lower() or "godo3" in p.lower() for p in archive.namelist()):
                raise ValueError("Game-specific libraries bundled in host")
            for p in archive.namelist():
                if p.endswith(".dex") and b"Ldev/ocha/Brotato" in archive.read(p):
                    raise ValueError("Game-specific activity bundled in host")
    dynamic = readelf(engine, "--dynamic")
    if f"[{shim.name}]" not in dynamic or "[$ORIGIN]" not in dynamic:
        raise ValueError("Brotato runtime missing shim dependency")
    if "brotato_event_v1" not in symbols(engine, False):
        raise ValueError("Missing native runtime entry point")
    for path, imported in ((engine, True), (shim, False)):
        missing = API - symbols(path, imported)
        if missing:
            raise ValueError(f"{path.name} missing {missing}")
    ida = b"IDA clock active" in shim.read_bytes()
    if require_ida and not ida:
        raise ValueError("Packaged shim was built without Hex-Rays exports")
    print("PASS standalone plugin ZIP, lazy ARM64 linkage and six entry points.", "IDA" if ida else "Portable")
    return shim


def run_smoke(shim):
    adb = SDK / "platform-tools/adb.exe"
    smoke = shim.parent / "smoke"
    subprocess.run([LLVM / "clang.exe", "--target=aarch64-linux-android34", "-std=c11",
                    "-Wall", "-Wextra", "-Werror", ROOT / "tests/brotato_deps.c", shim,
                    "-Wl,-rpath,$ORIGIN", "-o", smoke], check=True)
    remote = "/data/local/tmp/ocha-bt-" + uuid.uuid4().hex[:12]
    subprocess.run([adb, "shell", "mkdir", remote], check=True)
    try:
        subprocess.run([adb, "push", shim, smoke, remote + "/"], check=True)
        command = f"cd {remote} && chmod 700 smoke && LD_LIBRARY_PATH=. ./smoke {remote}/fixture.pck"
        subprocess.run([adb, "shell", command], check=True)
    finally:
        subprocess.run([adb, "shell", "rm", "-f", remote + "/smoke", remote + "/" + shim.name,
                        remote + "/fixture.pck"], check=True)
        subprocess.run([adb, "shell", "rmdir", remote], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", type=Path, help="Also check that the generic host contains no game runtime")
    parser.add_argument("--pack", type=Path, help="Additionally validate a local PC Brotato.pck")
    parser.add_argument("--require-ida", action="store_true")
    parser.add_argument("--device", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        check_reader(Path(temp), args.pack)
        library = check_package(args.apk, Path(temp), args.require_ida)
        if args.device:
            run_smoke(library)
