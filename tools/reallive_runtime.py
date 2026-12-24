"""Stage the ARM64 RealLive interpreter, JNI declarations and license from a pinned release."""
import re
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .system4_runtime import fetch, put
else:
    from system4_runtime import fetch, put

ROOT = Path(__file__).resolve().parents[1] / "build/reallive"
REPO = "Tooke258/rlvm-android"
VERSION = "v0.3.2"
REV = "1d043239c6850f9e640f560cd1d2553922234672"
URL = f"https://raw.githubusercontent.com/{REPO}/{REV}/"
APK_HASH = "c186874b4222af0ab1f32d99c3b39d873d3b2a7f7a71eb64a45288788d0c7417"
BRIDGE_HASH = "61054be5d08be36f8470fb393cbb94ed97fd6ddfa7aaef25709466e30c9510ff"
LICENSE_HASH = "8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903"


def bindings(source):
    # JNI_OnLoad registers the entire upstream method table. Generate declarations
    # from its Kotlin object so signature changes fail at build time.
    methods = re.findall(r"external fun (\w+)\(([^)]*)\)(?:: ([\w.]+))?", source)
    if len(methods) != 18:
        raise ValueError("Unexpected RealLive JNI declarations")
    types = {"Int": "int", "Boolean": "boolean", "Float": "float", "String": "String",
             "java.nio.ByteBuffer": "java.nio.ByteBuffer", "SafFileSystem": "SafFileSystem", "": "void"}
    result = ["package org.rlvm.android;", "final class SafFileSystem {}",
              "public final class NativeBridge {"]
    for name, params, returns in methods:
        args = []
        for item in params.split(",") if params else ():
            param, kind = item.strip().split(": ")
            args.append(f"{types[kind]} {param}")
        result.append(f"    public native {types[returns]} {name}({', '.join(args)});")
    return "\n".join([*result, "}", ""]).encode("utf8")


def stage():
    package = fetch(f"rlvm-{VERSION}.apk", APK_HASH,
                    f"https://github.com/{REPO}/releases/download/{VERSION}/app-release.apk")
    with ZipFile(package) as apk:
        for name in ("libc++_shared.so", "librlvm.so"):
            path = "lib/arm64-v8a/" + name
            put(ROOT / path, apk.read(path))
    source = fetch(f"rlvm-{VERSION}.kt", BRIDGE_HASH,
                   URL + "app/src/main/java/org/rlvm/android/NativeBridge.kt")
    put(ROOT / "java/org/rlvm/android/NativeBridge.java", bindings(source.read_text(encoding="utf8")))
    put(ROOT / "assets/licenses/rlvm-android", fetch(
        f"rlvm-{VERSION}.license", LICENSE_HASH, URL + "LICENSE").read_bytes())
    put(ROOT / "assets/licenses/Ocha-RealLive.txt", (
        f"RLVM Android {VERSION}, GPL-3.0. Unmodified ARM64 libraries from the release.\n"
        f"Source and build instructions: https://github.com/{REPO}/tree/{REV}\n"
        f"Release: https://github.com/{REPO}/releases/tag/{VERSION}\n"
        "JNI declarations generated from NativeBridge.kt. No upstream app or launcher included.\n"
    ).encode())
    print(f"Staged RealLive runtime ({VERSION})")


if __name__ == "__main__":
    stage()
