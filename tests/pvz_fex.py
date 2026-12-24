"""Build the PE-free x86 fixture. Optionally run the packaged plugin on Android."""
import argparse
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.android_env import LLVM, ROOT, SDK
from tools.pvz_fex import OUT
from tools.pvz_image import convert


def run(*args):
    subprocess.run(args, check=True, cwd=ROOT)


def rejects(blob):
    try:
        convert(blob)
    except ValueError:
        return
    raise AssertionError("malformed or unsupported image accepted")


def check(device):
    OUT.mkdir(exist_ok=True, parents=True)
    exe = OUT / "direct.exe"
    run("clang", "--target=i686-pc-windows-msvc", "-DOCHA_FEX_DIRECT", "-O2",
        "-fno-stack-protector", "-fuse-ld=lld", "-nostdlib", "tests/pvz_guest.c", "-o", exe,
        "-Wl,/entry:start,/subsystem:windows,/nodefaultlib", "-lkernel32", "-luser32", "-lddraw")
    data = exe.read_bytes()
    payload = convert(data)
    assert payload[:8] == b"OCHA386\x01" and not payload.startswith(b"MZ")
    rejects(data[:64])
    rejects(data[:len(data)//2])
    rejects(data.replace(b"GetACP\0", b"BadAPI\0"))
    rejects(data.replace(b"PE\0\0L\1", b"PE\0\0d\x86", 1))
    dist = ROOT / "dist/experimental"
    dist.mkdir(parents=True, exist_ok=True)
    with ZipFile(dist / "fex-test.zip", "w", ZIP_DEFLATED) as z:
        z.writestr("pvz.fex", payload)
        z.writestr("main.pak", b"fixture")
    with ZipFile(ROOT / "dist/engines/pvz.zip") as z:
        assert z.testzip() is None
        assert [n for n in z.namelist() if n.endswith(".so")] == ["pvz.so"]
        binary = z.read("pvz.so")
        assert binary[:6] == b"\x7fELF\x02\x01" and binary[18:20] == b"\xb7\x00"
    print("PASS image and plugin checks")
    if not device:
        return
    adb = SDK / "platform-tools/adb.exe"
    dest = "/data/local/tmp/ocha-pvzfex-" + uuid.uuid4().hex[:12]
    with tempfile.TemporaryDirectory(dir=OUT) as folder:
        tmp = Path(folder)
        (tmp / "pvz.so").write_bytes(binary)
        (tmp / "main.pak").write_bytes(bytes.fromhex("37bd374df7f7f7f7") + bytes(8192))
        (tmp / "PlantsVsZombies.exe").write_bytes(data)
        (tmp / "pvz.fex").write_bytes(payload)
        run(LLVM / "clang++.exe", "--target=aarch64-linux-android34", "-std=c++20", "-O2",
            "-static-libstdc++", "-I", "sdk/include", "tests/pvz_fex_device.cpp",
            "-o", tmp / "device", "-lmediandk", "-landroid", "-ldl")
        run(adb, "shell", "mkdir", dest)
        try:
            run(adb, "push", *tmp.iterdir(), dest + "/")
            run(adb, "shell", f"cd {dest} && chmod 700 device && timeout 20 ./device")
            report = subprocess.check_output([adb, "shell", "cat", dest + "/guest.txt"], text=True)
            print(report)
            for item in ("CP936", "PAK", "DRAW", "DLLS_AND_TEXT", "TLS", "KEY_A", "UNLOCK", "100000 CALLS",
                         "D3D7 READBACK", "MOUSE 513 400 300", "MOUSE 514 400 300", "CENTER"):
                assert report.count(item) == 2, item
            assert report.count("NEW") == report.count("RESUME") == 1
            log = subprocess.check_output([adb, "shell", "cat", dest + "/fex.log"], text=True)
            assert log.count("present_fences=1 readbacks=1 ") == 2, log
        finally:
            names = ("device", "pvz.so", "pvz.fex", "PlantsVsZombies.exe",
                     "main.pak", "guest.txt", "fixture.sav", "fex.log")
            run(adb, "shell", "rm", "-f", *(dest + "/" + n for n in names))
            run(adb, "shell", "rm", "-rf", dest + "/fex-cache")
            run(adb, "shell", "rmdir", dest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--device", action="store_true")
    check(parser.parse_args().device)
