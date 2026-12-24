"""Build synthetic PC ZIPs for tests/pvz_device.dart without game assets."""
import subprocess
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/pvz/fixtures"


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    exe = OUT / "guest.exe"
    subprocess.run(["clang", "--target=i686-pc-windows-msvc", "-O2", "-fno-stack-protector",
                    "-fuse-ld=lld", "-nostdlib", ROOT / "tests/pvz_guest.c", "-o", exe,
                    "-Wl,/entry:start,/subsystem:windows,/nodefaultlib",
                    "-lkernel32", "-luser32", "-lddraw"], check=True)
    with ZipFile(OUT / "original.zip", "w", ZIP_DEFLATED) as z:
        z.write(exe, "Sample/PlantsVsZombies.exe")
        z.writestr("Sample/main.pak", bytes.fromhex("37bd374df7f7f7f7") + bytes(8192))
    with ZipFile(OUT / "mod.zip", "w", ZIP_DEFLATED) as z:
        z.write(exe, "Sample/植物大战僵尸屑版.exe")
        z.writestr("Sample/Properties/LawnStrings.txt", "[HELLO]")
        z.writestr("Sample/Properties/Resources.xml", "<ResourceManifest/>")
    print(f"Created original.zip and mod.zip in {OUT}")


if __name__ == "__main__":
    build()
