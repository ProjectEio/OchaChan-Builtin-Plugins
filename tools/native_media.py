"""Build local-file-only media libraries with per-plugin codec selections."""
import os
import shutil
import subprocess
from pathlib import Path

if __package__:
    from .system4.build_android import LLVM, MSYS, NDK, SOURCES, digest, unpack
else:
    from system4.build_android import LLVM, MSYS, NDK, SOURCES, digest, unpack

BASE = Path(__file__).resolve().parents[1]
DEST = BASE / "build/media"


def dependencies(platform="android", *, dest=DEST, codecs=(), jobs=8):
    recipe = (BASE / "tools/native_media.sh").read_bytes().replace(b"\r\n", b"\n")
    key = digest(platform.encode() + recipe + "\0".join(codecs).encode() +
                 SOURCES["ffmpeg"]["sha256"].encode() + (NDK / "source.properties").read_bytes())
    work = dest / key[:12]
    cache = BASE / "build/system4-native/downloads"
    if (dest / "ffmpeg.tgz").is_file() or not (cache / "ffmpeg.tgz").is_file():
        cache = dest
    cache.mkdir(parents=True, exist_ok=True)
    work.mkdir(parents=True, exist_ok=True)
    if not (work / "ready").is_file():
        unpack(cache, work, "ffmpeg")
        (work / "media.sh").write_bytes(recipe)
        env = dict(os.environ, ANDROID_NDK_HOME=NDK.as_posix())
        env.setdefault("HOST_CLANG", shutil.which("clang") or "clang")
        print("Building native media decoders in", work, flush=True)
        with (work / "configure.log").open("w") as log:
            subprocess.run([MSYS / "bash.exe", "media.sh", platform, str(jobs), *codecs],
                           cwd=work, env=env, check=True,
                           stderr=subprocess.STDOUT, stdout=log)
        (work / "ready").touch()
    return work


def build(platform="android", work=None, *, target=None, notice=None, builder="native_media.py", extra=()):
    work = work or dependencies(platform)
    android = platform == "android"
    stage = work / "stage"
    target = target or DEST / ("lib/arm64-v8a/libocha_media.so" if android else "windows/ocha_media.dll")
    target.parent.mkdir(parents=True, exist_ok=True)
    flags = ["-std=c++20", "-shared", "-O2", "-fno-exceptions", "-fno-rtti"]
    libs = ["-Wl,--start-group", "-lavformat", "-lavcodec", "-lswscale", "-lswresample",
            "-lavutil", "-Wl,--end-group", "-lm"]
    if android:
        compiler = LLVM / "clang++.exe"
        flags += ["--target=aarch64-linux-android34", "-fPIC", "-fvisibility=hidden",
                  "-static-libstdc++", "-Wl,-z,max-page-size=16384,-z,relro,-z,now,--exclude-libs,ALL",
                  "-Wl,--strip-all,--no-undefined,-soname," + target.name]
        libs += ["-lz", "-ldl", "-llog"]
    else:
        compiler = MSYS.parents[1] / "mingw64/bin/g++.exe"
        flags += ["-static", "-static-libgcc", "-static-libstdc++"]
        libs += ["-lws2_32", "-lbcrypt", "-lsecur32", "-luser32", "-lole32"]
    env = dict(os.environ, PATH=str(compiler.parent) + os.pathsep + os.environ["PATH"])
    subprocess.run([compiler, *flags, "-I", stage / "include", "-I", BASE / "plugins/shared",
                    BASE / "tools/media/decoder.cpp", *extra, "-L", stage / "lib", *libs, "-o", target],
                   env=env, check=True)
    if android or notice is not None:
        notice = notice or DEST / "assets/licenses/ocha-media"
        notice.parent.mkdir(parents=True, exist_ok=True)
        info = ("FFmpeg 7.1.6\n" + SOURCES["ffmpeg"]["url"] +
                f"\nBuild recipe and relinkable wrapper source: tools/{builder}, tools/native_media.sh"
                " and tools/media/decoder.cpp\n")
        notice.write_bytes(info.encode() + (work / "ffmpeg/COPYING.LGPLv2.1").read_bytes())
    return target


if __name__ == "__main__":
    print(build())
