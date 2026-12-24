"""Build and run temporary ABI and Java integration tests against the release artifacts."""
import os
import subprocess
import sys
import uuid
from contextlib import contextmanager
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.android_env import LLVM, ROOT, SDK

BUILD = ROOT / "build"


def run(*cmd):
    subprocess.run(cmd, cwd=ROOT, check=True)


def compiler_flags(key):
    return ["-std=c++20", "-O2", "-I", "sdk/include", "-I", "native",
            f"tests/{key}_integration.cpp", "native/engine.cpp", "native/elf_loader.cpp"]


def windows_check(tmp, folder, key):
    run("clang++", "-D_CRT_SECURE_NO_WARNINGS", *compiler_flags(key), "-o", tmp / "check.exe")
    run(tmp / "check.exe", BUILD / "plugins" / (key + ".dll"), folder)


@contextmanager
def device(tmp, folder, serial, key, sources, libraries, assets=()):
    compiler = LLVM / "clang++.exe"
    run(compiler, "--target=aarch64-linux-android34", "-static-libstdc++", *compiler_flags(key),
        "-ldl", "-llog", "-landroid", "-o", folder / "check")
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    android = SDK / "platforms/android-36/android.jar"
    classes = tmp / "classes"
    run(java / "javac.exe", "-classpath", android, "-encoding", "utf8", "-d", classes, *sources)
    run(java / "jar.exe", "cf", tmp / "classes.jar", "-C", classes, ".")
    run(java / "java.exe", "-cp", SDK / "build-tools/35.0.0/lib/d8.jar", "com.android.tools.r8.D8",
        "--lib", android, "--min-api", "34", "--output", folder / "runner.jar", tmp / "classes.jar")
    with ZipFile(ROOT / "dist/Ocha.apk") as apk:
        for lib in libraries:
            (folder / lib).write_bytes(apk.read("lib/arm64-v8a/" + lib))
        for path in assets:
            (folder / Path(path).name).write_bytes(apk.read("assets/" + path))
    module = key + ".so"
    with ZipFile(ROOT / "dist/engines" / (key + ".zip")) as plugin:
        (folder / module).write_bytes(plugin.read(module))
    remote = "/data/local/tmp/ocha-scenario-" + uuid.uuid4().hex
    adb = [SDK / "platform-tools/adb.exe", "-s", serial]
    run(*adb, "shell", "mkdir", remote)
    try:
        run(*adb, "push", folder, remote + "/")
        work = remote + "/" + folder.name
        run(*adb, "shell", "chmod", "700", work + "/check")
        run(*adb, "shell", "chmod", "400", work + "/runner.jar")
        run(*adb, "shell", work + "/check", work + "/" + module, work)
        yield adb, work
    finally:
        run(*adb, "shell", "rm", "-r", remote)

