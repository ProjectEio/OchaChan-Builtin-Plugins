"""Run the Majiro ZIP, script tests and offscreen pixel assertions on an ARM64 target."""

import argparse
import shutil
import sys
import tempfile
import uuid
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.android_env import LLVM, ROOT, SDK
from tools.build import build_lzma, build_vorbis, run, stage_majiro_fixture
from tools.charsets import generate_cp932
from tools.engine_pack import manifest_fields, verify_entries


def build_tests(tmp, out, pixels_only):
    generate_cp932(tmp)
    target = "--target=aarch64-linux-android34"
    run(LLVM / "clang.exe", target, "-O2", "-c", "plugins/shared/puff/puff.c", "-o", tmp / "puff.o")
    flags = [
        target, "-O2", "-std=c++20", "-static-libstdc++", "-I", "sdk/include", "-I", "native",
        "-I", "plugins/shared", "-I", "plugins/majiro/include", "-I", "third_party/vorbis",
        "-I", "tests", "-I", tmp, "native/engine.cpp", "native/elf_loader.cpp", tmp / "puff.o",
        "-landroid", "-lmediandk", "-lEGL", "-lGLESv3", "-laaudio", "-ldl", "-llog", "-ljnigraphics",
    ]
    for name in (["majiro_pixels"] if pixels_only else ["majiro_pixels", "majiro_test"]):
        run(LLVM / "clang++.exe", "tests/" + name + ".cpp", *flags, "-o", out / name)


def stage_plugin(bundle, out):
    with zipfile.ZipFile(bundle) as z:
        verify_entries("majiro", z)
        manifest = manifest_fields("majiro", z.read("ocha.ini").decode("utf-8-sig"))
        if manifest["entry"] != "majiro.so":
            raise ValueError("Unexpected Majiro entry")
        # Only the two fixed names are executable test inputs.
        for name in ("majiro.so", "libmajiro_media.so"):
            with z.open(name) as src, (out / name).open("xb") as dest:
                shutil.copyfileobj(src, dest)
    build_vorbis(out)
    build_lzma(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--bundle", type=Path, default=ROOT / "dist/engines/majiro.zip")
    parser.add_argument("--fixture", type=Path, help="Optional SUMIRE ZIP or game folder")
    parser.add_argument("--pixels-only", action="store_true")
    args = parser.parse_args()
    adb = [SDK / "platform-tools/adb.exe", "-s", args.serial]
    with tempfile.TemporaryDirectory(prefix="ocha-majiro-") as tmp:
        work = Path(tmp)
        folder = work / "package"
        folder.mkdir()
        stage_plugin(args.bundle, folder)
        build_tests(work, folder, args.pixels_only)
        if args.fixture:
            stage_majiro_fixture(work, args.fixture.resolve())
        remote = "/data/local/tmp/ocha-majiro-" + uuid.uuid4().hex
        run(*adb, "shell", "mkdir", remote)
        try:
            lib = remote + "/package"
            run(*adb, "push", folder, remote + "/")
            if args.fixture:
                run(*adb, "push", work / "majiro-fixture", remote + "/")
            root = remote + "/majiro-fixture"
            for test in (["majiro_pixels"] if args.pixels_only else ["majiro_pixels", "majiro_test"]):
                exe = lib + "/" + test
                run(*adb, "shell", "chmod", "700", exe)
                if test == "majiro_pixels":
                    options = [lib, root + "/data"] if args.fixture else []
                else:
                    options = [lib + "/majiro.so", remote + "/cases"]
                    if args.fixture:
                        options.append(root)
                run(*adb, "shell", exe, *options)
        finally:
            run(*adb, "shell", "rm", "-r", remote)


if __name__ == "__main__":
    main()
