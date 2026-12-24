"""Exercise native modules on pinned examples. No sample or game executable goes into the APK."""
import argparse
import hashlib
import subprocess
import sys
import tempfile
import urllib.request
import uuid
import zipfile
from pathlib import Path

from public_games import BASE, BUILD, prepare

sys.path.insert(0, str(BASE))
from tools.android_env import LLVM, SDK
from tools.native_ports import CACHE, stage
from tools.system4_runtime import put

SAMPLES = {
    "lutro-pong": ("love2d", "libretro/lutro-pong", "225ba3ca362ec2a6720025a4776c5c30107424e4",
        "9ea145624c46c4855b848eb8ca78d19eed3b9ce5f0a6a164da0b5fefcdf1720e"),
    "lutro-platformer": ("love2d", "libretro/lutro-platformer", "0575cfee039fba6646d3ab677864b19f35fe5e4c",
        "a2dfe5b867b82a0a4686cd05eed24ebfabd50b07a10718ee882455aa2453b4fa"),
    "lutro-tetris": ("love2d", "libretro/lutro-tetris", "eddf6df89a187b6eb87edaddf8f78fe93f39a408",
        "73f0c746f5e658dc29de665e22b898beb9b6e2c7e15e248f7a78f12c5d093bca"),
    "lutro-brawler": ("love2d", "humbertodias/lutro-brawler", "6f76fd908482106abc02241293b631e855b39dbf",
        "87564000040d276b8c44b77337f405af5b1b44a2870f873dee184fe7522323a4"),
    "pikoralli": ("pico8", "nothke/pikoralli", "e678a04f2fae4fd3f4f6f7ffa828b396bedfa995",
        "0afa909af844b3ffeb31753924e71fbeb698bad92fc19431748c7915d304d1d5"),
    "nibiruman": ("tic80", "tasogare66/nibiruman", "dc7ecaa9eaa7c33758d431ce4a4fcada5f238147",
        "ca8e4d9eb6999e64d47699a1d4e9bbc4c57e66b649d8cc9c15c250e861ce7fc0"),
    "testgame": ("rpgmaker", "EasyRPG/TestGame", "4bbedb73492c80b79d8290e0b06ea86875b0bdc8",
        "8586e9a612a196eb013cd54b4825797bc9c8b2e09e8bfdd48b33cbe84351a3a8"),
}
PORTS = {"rpgmaker": "easyrpg", "love2d": "lutro", "pico8": "retro8", "tic80": "tic80"}


def get(name, offline):
    _engine, repo, commit, sha = SAMPLES[name]
    archive = CACHE / (name + ".zip")
    if not archive.exists() and not offline:
        with urllib.request.urlopen(f"https://codeload.github.com/{repo}/zip/{commit}", timeout=120) as r:
            data = r.read((64 << 20) + 1)
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError(name)
        put(archive, data)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != sha:
        raise ValueError(archive)
    return zipfile.ZipFile(archive)


def samples(root, keys, offline):
    cases = []
    for name, (engine, *_) in SAMPLES.items():
        if engine not in keys:
            continue
        with get(name, offline) as z:
            for entry in z.infolist():
                rel = entry.filename.split("/", 1)[-1]
                if entry.is_dir() or not rel or Path(rel).anchor or ".." in Path(rel).parts:
                    continue
                if rel.lower().endswith((".exe", ".dll", ".so", ".bat", ".sh", ".cmd")):
                    continue
                case = name
                if name == "testgame":
                    if not rel.startswith(("TestGame-2000/", "TestGame-2003/")):
                        continue
                    case, rel = rel.split("/", 1)
                if engine == "pico8" and not rel.endswith(".p8"):
                    continue
                if engine == "tic80" and not rel.endswith(".tic"):
                    continue
                put(root / case / "data" / rel, z.read(entry))
                if (case, engine, "game") not in cases:
                    cases.append((case, engine, "game"))
    if "pico8" in keys:
        # Both a valid original cart and a complete web export. The cart must win.
        put(root / "hybrid/data/game.p8", (root / "pikoralli/data/pikoralli.p8").read_bytes())
        put(root / "hybrid/data/index.html",
            b'<!doctype html><!--pico8_gpio canvas--><script src="boot.js"></script>')
        put(root / "hybrid/data/boot.js", b"window.pico8_gpio = [];")
        cases.append(("hybrid", "pico8", "game"))
    if "love2d" in keys:
        src = root / "lutro-pong/data"
        dest = root / "packed/data/game.love"
        dest.parent.mkdir(parents=True)
        with zipfile.ZipFile(dest, "w", zipfile.ZIP_DEFLATED) as z:
            for f in src.rglob("*"):
                if f.is_file():
                    z.write(f, f.relative_to(src).as_posix())
        cases.append(("packed", "love2d", "game"))
    for engine, entry, data in [
        ("love2d", "game.love", b"PK\x03\x04invalid"),
        ("pico8", "demo.p8", b"pico-8 cartridge // missing script"),
        ("tic80", "demo.tic", b"\x05\xff\xff\x00truncated"),
        ("rpgmaker", "RPG_RT.ldb", b"\x0bLcfDataBase")]:
        if engine in keys:
            case = "bad-" + engine
            put(root / case / "data" / entry, data)
            if engine == "rpgmaker":
                put(root / case / "data/RPG_RT.lmt", b"\x0aLcfMapTree")
            cases.append((case, engine, "reject"))
    for engine, folder, file, sha in [
        ("bink", "bink", "AnivisionLogo.bik", "03e920117c2bf6ca0566eefb395f6a4c6fe6162e7cb345dbe6618f79eaf37ec8"),
        ("smacker", "smacker", "20130507_audio-distortion.smk", "73479ea91b7ee3a0cf8dfbff88572e4c30826d4069026957bf16622e7b2e4c02")]:
        if engine not in keys:
            continue
        source = CACHE / file
        if not source.exists() and not offline:
            with urllib.request.urlopen(f"https://samples.ffmpeg.org/game-formats/{folder}/{file}", timeout=90) as r:
                data = r.read(20 << 20)
            if hashlib.sha256(data).hexdigest() != sha:
                raise ValueError(file)
            put(source, data)
        data = source.read_bytes()
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError(file)
        put(root / engine / "data" / file, data)
        cases.append((engine, engine, "movie"))
        put(root / ("mixed-" + engine) / "data" / file, data)
        put(root / ("mixed-" + engine) / "data" / "game.ini", b"game")
        cases.append(("mixed-" + engine, engine, "reject"))
    if "criware" in keys:
        # One mono ADX stream, 1024 blocks of 32 samples.
        header = bytes.fromhex("80000020031204010000ac440000800001f4030000000000000000000000286329435249")
        block = bytes.fromhex("002407212121303121221211211201111010")
        put(root / "audio/data/tone.adx", header + block * 1024)
        cases.append(("audio", "criware", "audio"))
    return cases


def run(root, cases, args):
    prepare(root, cases)
    keys = sorted({engine for _, engine, _ in cases})
    libs = [PORTS[k] for k in keys if k in PORTS]
    android = bool(args.serial)
    if libs:
        stage("android" if android else "windows", root, args.offline, libs)
    if set(keys) & {"bink", "smacker", "criware"}:
        from tools.native_media import build
        media = build("android" if android else "windows")
        put(root / media.name, media.read_bytes())
    if "godot" in keys:
        if not android:
            raise ValueError("The Godot Android player handoff needs --serial")
        with zipfile.ZipFile(BUILD / "godot/godot.aar") as z:
            put(root / "libgodot_android.so", z.read("jni/arm64-v8a/libgodot_android.so"))
    ext = ".so" if android else ".dll"
    for k in keys:
        put(root / (k + ext), (BUILD / "plugins" / (k + ext)).read_bytes())
    common = ["-DOCHA_WEB_HOST_TEST", "-std=c++20", "-O2", "-I", "sdk/include", "-I", "native", "tests/native_ports.cpp",
              "native/engine.cpp", "native/elf_loader.cpp"]
    if android:
        clang = LLVM / "clang++.exe"
        adb = [SDK / "platform-tools/adb.exe", "-s", args.serial]
        remote = "/data/local/tmp/ocha-ports-" + uuid.uuid4().hex
        subprocess.run([clang, "--target=aarch64-linux-android34", "-static-libstdc++", *common,
                        "-landroid", "-llog", "-ldl", "-lmediandk", "-o", root / "check"], cwd=BASE, check=True)
        subprocess.run([*adb, "shell", "mkdir", remote], check=True)
    else:
        subprocess.run(["clang++", "-D_CRT_SECURE_NO_WARNINGS", *common, "-o", root / "check.exe"],
                       cwd=BASE, check=True)
    errors = []
    try:
        if android:
            subprocess.run([*adb, "push", str(root) + "/.", remote + "/"], check=True, stdout=subprocess.DEVNULL)
            subprocess.run([*adb, "shell", "chmod", "700", remote + "/check"], check=True)
        for case, engine, mode in cases:
            if android:
                cmd = [*adb, "shell", remote + "/check", remote + "/" + engine + ext, remote + "/" + case]
            else:
                cmd = [root / "check.exe", root / (engine + ext), root / case]
            result = subprocess.run([*cmd, engine, mode], check=False, timeout=90)
            if result.returncode:
                errors.append((case, result.returncode))
    finally:
        if android:
            subprocess.run([*adb, "shell", "rm", "-r", remote], check=True)
    if errors:
        raise RuntimeError(errors)
    print("PASS", len(cases), "native cases")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--godot-pack", type=Path, help="Check a real Godot 4.x PCK player handoff")
    parser.add_argument("keys", nargs="*", default=[*PORTS, "bink", "smacker", "criware"])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        root = Path(folder)
        cases = samples(root, args.keys, args.offline)
        if args.godot_pack:
            data = args.godot_pack.read_bytes()
            put(root / "godot/data/inner/game.pck", data)
            put(root / "truncated/data/inner/game.pck", data[:104])
            cases.extend([("godot", "godot", "platform"), ("truncated", "godot", "reject")])
        if not cases:
            raise ValueError("No test cases selected")
        run(root, cases, args)
