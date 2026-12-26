"""Build Ocha's modified xsystem4 from pinned archives on Windows (ARM64, API 26)."""
import hashlib
import json
import os
import re
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

if __package__ == "tools.system4":
    from ..android_env import LLVM, NDK, SDK, ccache_path, wrap_compiler
else:
    from android_env import LLVM, NDK, SDK, ccache_path, wrap_compiler

HERE = Path(__file__).resolve().parent
MSYS_ROOT = os.getenv("MSYS2_ROOT") or (SDK.parent / "msys2" if SDK else "msys2")
MSYS = Path(MSYS_ROOT) / "usr/bin"
SOURCES = json.loads((HERE / "sources.json").read_text())
TARGET = "--target=aarch64-linux-android26"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def unpack(cache, work, name):
    source = SOURCES[name]
    path = cache / (name + ".tgz")
    if not path.is_file() or digest(path.read_bytes()) != source["sha256"]:
        print("Downloading", name, flush=True)
        with urllib.request.urlopen(source["url"], timeout=180) as response:
            data = response.read()
        if digest(data) != source["sha256"]:
            raise ValueError(f"Bad SHA-256 for {name}")
        with tempfile.NamedTemporaryFile(dir=cache, delete=False) as tmp:
            tmp.write(data)
        Path(tmp.name).replace(path)
    dest = work / name
    if (dest / ".extracted").exists():
        return
    with tarfile.open(path) as archive:
        for member in archive:
            if not member.isfile():
                continue
            relative = member.name.partition("/")[2]
            if not relative:
                continue
            if name == "AliceHub" and not relative.startswith(("xsystem4/", "cmake/", "CMakeLists.txt")):
                continue
            member.name = relative
            archive.extract(member, dest, filter="data")
    (dest / ".extracted").touch()


def configure(work, env, name):
    done = work / (name + ".done")
    if done.exists():
        return
    print("Building", name, flush=True)
    log = work / (name + ".log")
    with log.open("w") as output:
        def run(*cmd):
            try:
                subprocess.run(cmd, cwd=work, env=env, stdout=output, stderr=subprocess.STDOUT, check=True)
            except subprocess.CalledProcessError as error:
                raise RuntimeError(f"Failed to build {name}, see {log}") from error

        if name in ("ffi", "ffmpeg"):
            run(MSYS / "bash.exe", "media.sh", name)
        else:
            src = work / name
            build = work / ("out-" + name)
            stage = (work / "stage").as_posix()
            opts = {
                "CMAKE_TOOLCHAIN_FILE": (NDK / "build/cmake/android.toolchain.cmake").as_posix(),
                "ANDROID_ABI": "arm64-v8a", "ANDROID_PLATFORM": "android-26",
                "ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES": "ON", "CMAKE_BUILD_TYPE": "Release",
                "BUILD_SHARED_LIBS": "OFF", "CMAKE_POSITION_INDEPENDENT_CODE": "ON",
                "CMAKE_FIND_ROOT_PATH": stage, "CMAKE_INSTALL_PREFIX": stage, "CMAKE_PREFIX_PATH": stage,
                "CMAKE_INSTALL_LIBDIR": "lib", "CMAKE_POLICY_DEFAULT_CMP0057": "NEW",
                "CMAKE_C_FLAGS": "-fvisibility=hidden -ffunction-sections -fdata-sections",
            }
            if cache := ccache_path():
                launcher = Path(cache).as_posix()
                opts["CMAKE_C_COMPILER_LAUNCHER"] = launcher
                opts["CMAKE_CXX_COMPILER_LAUNCHER"] = launcher
            if name == "freetype":
                opts.update(FT_DISABLE_PNG="ON", FT_DISABLE_HARFBUZZ="ON",
                            FT_DISABLE_BROTLI="ON", FT_DISABLE_BZIP2="ON")
            else:
                cmake = (work / "AliceHub/CMakeLists.txt").read_text()
                project = cmake.split(f"ExternalProject_Add(\n  {name}\n", 1)[1].split("\n)", 1)[0]
                opts.update(re.findall(r"-D(\w+)=(\w+)", project))
            if name == "libjpeg-turbo":
                opts["WITH_SIMD"] = "OFF"
            if name == "libwebp":
                opts.update(WEBP_BUILD_LIBWEBPMUX="OFF", WEBP_BUILD_LIBWEBPDEMUX="OFF")
            if name == "libpng":
                opts.update(PNG_STATIC="ON", PNG_TESTS="OFF", PNG_TOOLS="OFF")
            if name == "libvorbis":
                opts.update(OGG_INCLUDE_DIR=stage + "/include", OGG_LIBRARY=stage + "/lib/libogg.a")
            if name == "libsndfile":
                run("cmake", "-DSOURCE_DIR=" + src.as_posix(), "-P", "AliceHub/cmake/patch-libsndfile-opus.cmake")
            run("cmake", "-S", src, "-B", build, "-GNinja", *(f"-D{k}={v}" for k, v in opts.items()))
            run("cmake", "--build", build, "--target", "install", "--parallel", "5")
    done.touch()


def dependencies(root):
    recipe = b"".join((HERE / file).read_bytes() for file in ("media.sh", "sources.json"))
    recipe += (NDK / "source.properties").read_bytes()
    recipe += Path(__file__).read_bytes().split(b"\ndef build_engine(")[0]
    work = root / digest(recipe)[:12]
    cache = root / "downloads"
    cache.mkdir(parents=True, exist_ok=True)
    work.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["ANDROID_NDK_HOME"] = NDK.as_posix()
    env.setdefault("HOST_CLANG", shutil.which("clang") or "clang")
    if cache := ccache_path():
        env["OCHA_CCACHE"] = Path(cache).as_posix()
    env["PATH"] = os.pathsep.join((str(SDK / "cmake/3.22.1/bin"), str(MSYS), env["PATH"]))
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(lambda name: unpack(cache, work, name), SOURCES))
    (work / "media.sh").write_bytes((HERE / "media.sh").read_bytes().replace(b"\r\n", b"\n"))
    with ThreadPoolExecutor(4) as pool:
        pending = {name: pool.submit(configure, work, env, name) for name in (
            "ffmpeg", "libogg", "libopus", "ffi", "libjpeg-turbo", "libpng", "libwebp",
            "libdeflate", "freetype")}
        pending["libogg"].result()
        configure(work, env, "libvorbis")
        pending["libopus"].result()
        configure(work, env, "libsndfile")
        for job in pending.values():
            job.result()
    return work, env

def build_engine(work, env, sdl):
    # A patch change needs a fresh source tree, but the static libraries can be reused.
    inputs = [HERE / name for name in ("build_android.py", "tapir_save.inc", "light_scattering.h", "xsystem4.patch")]
    key = digest(sdl.read_bytes() + b"".join(path.read_bytes() for path in inputs))
    out = work / ("engine-" + key[:12])
    xs = out / "xsystem4"
    shaders = (xs / "shaders/reign.v.glsl", xs / "shaders/reign.f.glsl")
    lib = out / "libxsystem4.so"
    stamp = out / "built.sha256"

    def output_digest():
        return digest(lib.read_bytes() + b"".join(path.read_bytes() for path in shaders))

    if (stamp.is_file() and lib.is_file() and all(path.is_file() for path in shaders)
            and stamp.read_text() == output_digest()):
        return lib, shaders

    print("Compiling Ocha xsystem4", flush=True)
    shutil.copytree(work / "AliceHub/xsystem4", xs, dirs_exist_ok=True)
    shutil.copytree(work / "AliceHub/cmake/android", out / "cmake/android", dirs_exist_ok=True)
    patch = (HERE / "xsystem4.patch").read_text(encoding="utf-8")
    for line in patch.splitlines():
        if not line.startswith("--- a/"):
            continue
        path = out / line.removeprefix("--- a/")
        path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n"))
    subprocess.run(["git", "apply", "--no-index", "--whitespace=nowarn", "-"],
                   input=patch.encode(), cwd=out, check=True,
                   env=dict(env, GIT_CEILING_DIRECTORIES=str(work)))
    shutil.copyfile(HERE / "tapir_save.inc", xs / "src/tapir_save.inc")
    shutil.copyfile(HERE / "light_scattering.h", xs / "include/light_scattering.h")
    sys4 = xs / "subprojects/libsys4"
    for name in ("ini_lexer.l", "ini_parser.y"):
        shutil.copyfile(sys4 / "src" / name, out / name)
    subprocess.run([MSYS / "bash.exe", "-c",
                    ("export PATH=/usr/bin; bison -d -o ini_parser.tab.c ini_parser.y && "
                    "flex -o ini_lexer.yy.c ini_lexer.l")], cwd=out, env=env, check=True)
    (out / "version.h").write_text('#define XSYSTEM4_VERSION "e427376-ocha"\n')
    stage = work / "stage"
    includes = [stage / "include", stage / "include/freetype2", work / "SDL2/include",
                work / "cglm/include", xs / "include", sys4 / "include", sys4 / "src", out]
    cc = LLVM / "clang.exe"
    flags = [TARGET, "-std=gnu11", "-O2", "-fPIC", "-fvisibility=hidden", "-D_DEFAULT_SOURCE",
             "-DUSE_GLES", "-DHAVE_LIBDEFLATE", "-DHAVE_FFMPEG_ASF", "-DNDEBUG",
             "-ffunction-sections", "-fdata-sections", f"-ffile-prefix-map={out}=.",
             *["-I" + p.as_posix() for p in includes]]
    sources = []
    for src in (xs, sys4):
        cmake = (src / "CMakeLists.txt").read_text()
        sources.extend(src / file for file in re.findall(r"^  (src/\S+\.c)$", cmake, re.MULTILINE))
    sources.extend([xs / "src/render_test.c", xs / "src/movie_ffmpeg.c",
                    out / "ini_parser.tab.c", out / "ini_lexer.yy.c"])

    def compile_source(item):
        index, path = item
        obj = out / f"{index}-{path.stem}.o"
        subprocess.run([*wrap_compiler(cc), *flags, "-c", path, "-o", obj], check=True)
        return obj

    with ThreadPoolExecutor(12) as pool:
        objects = list(pool.map(compile_source, enumerate(sources)))
    libs = ["ffi", "freetype", "sndfile", "vorbisenc", "vorbisfile", "vorbis", "ogg", "opus", "deflate", "turbojpeg", "webp", "sharpyuv", "png16", "cpufeatures-webp", "avformat", "avcodec", "swscale", "avutil"]
    (out / "ld.rsp").write_text("\n".join(f'"{obj.as_posix()}"' for obj in objects), encoding="utf-8")
    subprocess.run([cc, TARGET, "-shared",
                    "-Wl,--no-undefined,--gc-sections,-soname,libxsystem4.so,-z,max-page-size=16384,--exclude-libs,ALL",
                    "@ld.rsp", sdl, "-Wl,--start-group", *[stage / "lib" / f"lib{x}.a" for x in libs],
                    "-Wl,--end-group", "-lm", "-lz", "-llog", "-lGLESv3", "-ldl", "-landroid", "-o", lib],
                   cwd=out, check=True)
    subprocess.run([LLVM / "llvm-strip.exe", "--strip-unneeded", lib], check=True)
    stamp.write_text(output_digest())
    return lib, shaders


def build(root, sdl):
    work, env = dependencies(root)
    return build_engine(work, env, sdl)
