"""Run the 70 GPL RLVM bytecode fixtures from the interpreter's upstream tests."""
import argparse
import hashlib
import struct
import subprocess
import tempfile
import urllib.request
import zlib
from pathlib import Path
from zipfile import ZipFile

from android_scenarios import BUILD, device, windows_check

REV = "1d043239c6850f9e640f560cd1d2553922234672"
DIGEST = "e27eb8cc8ffedef80b272f721add2e750310bc40a20bf86d27e6f1ae4510f129"
CACHE = BUILD / "reallive" / f"{REV}.zip"


def pattern(seed):
    # Synthetic asymmetric colour bars make movement visible without any game artwork.
    def chunk(key, data):
        return struct.pack(">I", len(data)) + key + data + struct.pack(">I", zlib.crc32(key + data))
    header = struct.pack(">IIBBBBB", 640, 480, 8, 2, 0, 0, 0)
    bars = b"".join(b"\0" + bytes((seed, 19, 201)) * (40 + y) +
                    bytes((13, seed, 47)) * (600 - y) for y in range(480))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(bars)) + chunk(b"IEND", b""))


def prepare(folder, offline):
    if not CACHE.exists() and not offline:
        with urllib.request.urlopen(f"https://codeload.github.com/Tooke258/rlvm-android/zip/{REV}",
                                    timeout=90) as response:
            data = response.read(16 << 20)
        if hashlib.sha256(data).hexdigest() != DIGEST:
            raise ValueError("Unexpected upstream release")
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        CACHE.write_bytes(data)
    if hashlib.sha256(CACHE.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("Invalid RLVM fixture cache")

    def create(case, scene, config, name="SEEN.TXT"):
        stage = folder / case
        game = stage / "data/Sample"
        game.mkdir(parents=True)
        (stage / "title.txt").write_text(case, encoding="utf8")
        (game / name).write_bytes(scene)
        (game / "GameEXE.ini").write_bytes(config)
        (stage / "index.tsv").write_text(
            f"{len(scene)}\tSample/{name}\n{len(config)}\tSample/GameEXE.ini\n",
            encoding="utf8", newline="\n")

    with ZipFile(CACHE) as z:
        prefix = f"rlvm-android-{REV}/rlvm-release-0.14/test/"
        # The upstream module tests use a mock system. Add the two game identifiers
        # required by the Android launcher, keeping every compiled script unchanged.
        config = z.read(prefix + "Gameexe_data/Gameexe.ini")
        config += b'\n#DISKMARK="OchaTest"\n#REGNAME="OchaTest"\n#FOLDNAME.G00="g00"\n'
        scenes = sorted(n for n in z.namelist() if n.startswith(prefix) and n.endswith(".TXT"))
        if len(scenes) != 70:
            raise ValueError("Unexpected fixture count")
        for i, name in enumerate(scenes):
            case = f"game{i:02}"
            create(case, z.read(name), config)
            if name.endswith(("/graphics.TXT", "/graphics2.TXT")):
                assets = folder / case / "data/Sample/g00"
                assets.mkdir()
                for ordinal, stem in enumerate(("BG053", "FGNY02A", "BG002", "BG003B", "CGAK10A")):
                    (assets / (stem + ".png")).write_bytes(pattern(50 + 40 * ordinal))
                    with (folder / case / "index.tsv").open("a", encoding="utf8", newline="\n") as out:
                        size = (assets / (stem + ".png")).stat().st_size
                        out.write(f"{size}\tSample/g00/{stem}.png\n")
            print(case, name.removeprefix(prefix))
        script = z.read(prefix + "Module_Jmp_SEEN/fibonacci.TXT")
        create("bad-empty", b"placeholder", config)
        create("bad-end", script[:-1], config)
        create("bad-overflow", script[:8] + b"\xff" * 8 + script[16:], config)
        create("bad-config", script, config.replace(b"#SEEN_START=1", b"#SEEN_START=9"))
        create("bad-header", script[:80000] + b"ABCD" + script[80004:], config)
        create("bad-voice", b"KOEPAC" + bytes(32), config, "voice.koe")


def check_android(tmp, folder, serial):
    sources = ["tests/android/RealLiveScenario.java", "plugins/reallive/android/java/dev/ocha/RealLiveFrame.java",
               BUILD / "reallive/java/org/rlvm/android/NativeBridge.java"]
    libs = ("librlvm.so", "libc++_shared.so")
    with device(tmp, folder, serial, "reallive", sources, libs) as (adb, work):
        # A fresh process for each game matches the application's isolation model.
        script = (f"cd {work} && export CLASSPATH={work}/runner.jar LD_LIBRARY_PATH={work} HOME={work} "
                  "&& for case in game??; do "
                  f"timeout 25 app_process {work} dev.ocha.RealLiveScenario {work} $case; "
                  'cat "$case/result" || echo "FAIL $case"; echo; done')
        output = subprocess.check_output([*adb, "shell", script], timeout=300).decode("utf8", "replace")
        print(output)
        passed = {row.split()[1] for row in output.splitlines() if row.startswith("PASS game")}
        if passed != {f"game{i:02}" for i in range(70)}:
            raise RuntimeError(f"Only {len(passed)}/70 scenarios returned a valid frame and save")
        print("PASS 69 RealLive scenarios to halt and 1 loop to stop, frame buffers and global saves")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--serial")
    opts = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as name:
        tmp = Path(name)
        folder = tmp / "games"
        prepare(folder, opts.offline)
        if opts.serial:
            check_android(tmp, folder, opts.serial)
        else:
            windows_check(tmp, folder, "reallive")


if __name__ == "__main__":
    main()
