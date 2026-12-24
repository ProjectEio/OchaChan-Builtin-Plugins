"""Stage the pinned SDL Android bindings and AliceSoft interpreters.

No upstream app classes, activities, permissions or launchers are imported.
The build cache is reusable offline. All inputs are digest checked on each run.
"""
import hashlib
import tempfile
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .system4.build_android import build
else:
    from system4.build_android import build

ROOT = Path(__file__).resolve().parents[1] / "build/system4"
REPO = "TomorrowX6/AliceHub"
REV = "e42737695ce818ec5787e55a52dd5aba42164556"
TAG = REV[:7]
APK = f"AliceHub-{TAG}-arm64-v8a.apk"
SHA = "c8d13e8ee17cffc9baed520df394207d85747dabe91cb9117aa302c52c8762a2"
BINDINGS = {
    "HIDDevice.java": "e9d8b4edbf3821e366836c30c3f4746d915a5a765938181edae854b12cd975e9",
    "HIDDeviceBLESteamController.java": "c2f8c339802d71b1b7f3a3dc9796e4e4cc1ca085eadb90ce93f324d1d6ea07e4",
    "HIDDeviceManager.java": "fb37b7547799627d4239ef2f0d28ccccb64fc5107dbec22c743c51d4b6c149df",
    "HIDDeviceUSB.java": "1c2cdd25da7592c5a66f67701af909e0cb2ec65ff10f38c2e5193959bcf5b7de",
    "SDL.java": "4a5172717ed6613439e241341324554a4af399f54188ded7567584bc0e30d9cb",
    "SDLActivity.java": "e7ac4b2606200fbeea60205a61e81028ab07038a5b80b19a320f0fb2156947c9",
    "SDLAudioManager.java": "4f10c5ee205ef7d5f47bad56cbaa3897bafdcafb2256a736431c3de3e22f0c0e",
    "SDLControllerManager.java": "5f86e8a667797fb365a1bb5ac19f7c4fd5057b46277d7b6cfd545c6c6be11248",
    "SDLSurface.java": "f13cb60f54fca662a5320357b544da79d3a29840dae486bafae2fb907f913954",
}


def put(path, data):
    if path.is_file() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    Path(tmp.name).replace(path)


def fetch(name, digest, url):
    path = ROOT / "cache" / name
    if path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest:
        return path
    with urllib.request.urlopen(url, timeout=180) as response:
        data = response.read()
    if name.endswith(".java"):
        data = data.replace(b"\r\n", b"\n")
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Bad SHA-256 for {name}")
    put(path, data)
    return path


def binding(name):
    subdir = "project/app/src/main/java/org/libsdl/app"
    url = f"https://raw.githubusercontent.com/{REPO}/{REV}/{subdir}/{name}"
    put(ROOT / "java/org/libsdl/app" / name, fetch(name, BINDINGS[name], url).read_bytes())


def stage():
    url = f"https://github.com/{REPO}/releases/download/{TAG}/{APK}"
    with ZipFile(fetch(APK, SHA, url)) as apk:
        for lib in ("SDL2", "system3", "xsystem35"):
            path = f"lib/arm64-v8a/lib{lib}.so"
            put(ROOT / path, apk.read(path))
        for name in apk.namelist():
            if name in ("assets/shaders/reign.v.glsl", "assets/shaders/reign.f.glsl"):
                continue
            if (name.startswith(("assets/fonts/", "assets/shaders/", "assets/licenses/", "assets/mda/"))
                    and not name.endswith("/") and ".." not in Path(name).parts):
                put(ROOT / name, apk.read(name))
    lib_dir = ROOT / "lib/arm64-v8a"
    engine, shaders = build(ROOT.parent / "system4-native", lib_dir / "libSDL2.so")
    put(lib_dir / "libxsystem4.so", engine.read_bytes())
    for shader in shaders:
        put(ROOT / "assets/shaders" / shader.name, shader.read_bytes())
    put(ROOT / "assets/licenses/Ocha-System4.txt", (
        "Ocha modifies xsystem4 for Tapir scene snapshots, rendering and audio focus.\n"
        "Changes and build scripts: tools/system4/ in the accompanying Ocha sources.\n"
        f"SDL2, system3-sdl2, xsystem35 and xsystem4 from AliceHub {REV}\n"
        f"Source and build instructions: https://github.com/{REPO}/tree/{REV}\n"
        f"Release: https://github.com/{REPO}/releases/tag/{TAG}\n"
        "See AliceHub, xsystem4, SDL, libsys4 and the component notices in this directory.\n"
    ).encode())
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(binding, BINDINGS))
    print(f"Staged System 1–4 runtimes ({TAG})")


if __name__ == "__main__":
    stage()
