"""Build an isolated Bink 2 runtime for the MAGES plugin."""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

if __package__:
    from .android_env import ccache_path, wrap_compiler
    from .system4.build_android import LLVM, MSYS, NDK, SOURCES, digest, unpack
else:
    from android_env import ccache_path, wrap_compiler
    from system4.build_android import LLVM, MSYS, NDK, SOURCES, digest, unpack

BASE = Path(__file__).resolve().parents[1]
DEST = BASE / "build/mages"
SOURCE = {
    "url": "https://codeload.github.com/librempeg/librempeg/tar.gz/20caceee55e5eec77edcd7e710696479c76e8130",
    "sha256": "7ea8f46a570d0cba6eda3309c44b46a14c4698b4598ba2956b308a6ad6ef1937",
}


def stage(jobs):
    recipe = Path(__file__).with_suffix(".sh").read_bytes().replace(b"\r\n", b"\n")
    key = digest(recipe + SOURCE["sha256"].encode() + (NDK / "source.properties").read_bytes())
    work = DEST / key[:12]
    work.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, ANDROID_NDK_HOME=NDK.as_posix())
    env.setdefault("HOST_CLANG", shutil.which("clang") or "clang")
    if cache := ccache_path():
        env["OCHA_CCACHE"] = cache
    if not (work / "ready").is_file():
        SOURCES["librempeg"] = SOURCE
        unpack(DEST, work, "librempeg")
        (work / "media.sh").write_bytes(recipe)
        print("Building Bink 2 decoder in", work, flush=True)
        log = work / "configure.log"
        with log.open("w") as output:
            subprocess.run([MSYS / "bash.exe", "media.sh", str(jobs)], cwd=work, env=env,
                           stdout=output, stderr=subprocess.STDOUT, check=True)
        (work / "ready").touch()
    lib = DEST / "libmages_media.so"
    with tempfile.TemporaryDirectory(prefix=".mages-media-", dir=lib.parent) as temp:
        obj = Path(temp) / "decoder.o"
        compile_flags = ["--target=aarch64-linux-android34", "-std=c++20", "-O2", "-DOCHA_BINK2",
                         "-fno-exceptions", "-fno-rtti", "-fPIC", "-fvisibility=hidden",
                         "-I", work / "stage/include", "-I", BASE / "plugins/shared"]
        subprocess.run([*wrap_compiler(LLVM / "clang++.exe"), *compile_flags, "-c",
                        BASE / "tools/media/decoder.cpp", "-o", obj], check=True)
        subprocess.run([LLVM / "clang++.exe", "--target=aarch64-linux-android34", "-shared",
                        "-static-libstdc++", "-Wl,-z,max-page-size=16384,-z,relro,-z,now,--exclude-libs,ALL",
                        "-Wl,--strip-all,--no-undefined,-soname," + lib.name, obj,
                        "-L", work / "stage/lib", "-Wl,--start-group", "-lavformat", "-lavcodec",
                        "-lswscale", "-lavfilter", "-lavutil", "-Wl,--end-group", "-lm", "-lz",
                        "-ldl", "-llog", "-o", lib], check=True)
    notice = "Librempeg\n" + SOURCE["url"] + "\nBuild: tools/mages_media.{py,sh}, tools/media/decoder.cpp\n"
    (DEST / "license.txt").write_bytes(notice.encode() + (work / "librempeg/COPYING.GPLv3").read_bytes())


if __name__ == "__main__":
    stage(10)
