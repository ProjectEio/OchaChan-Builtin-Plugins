"""Compile Brotato's clock and file readers, then link an isolated Godot 3 runtime."""

import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .android_env import LLVM, NDK, ROOT, SDK, wrap_compiler
else:
    from android_env import LLVM, NDK, ROOT, SDK, wrap_compiler

OUT = ROOT / "build/brotato"
LIB = OUT / "lib/arm64-v8a"
REV = "a117d512b"
SRC = OUT / f"godot-{REV}"
NATIVE = ROOT / "plugins/brotato/native"
EXE_SHA = "75f0f7e163520fd7dacbf659881bc1defbdd9ac3ca4b5fe006ec78cc98d7ab5b"
EXPORTS = {
    "bt_ticks.c": "3971786003b9cc2497ca816921558eb756af83b6081478d34ac8e1224e9ec88d",
    "bt_delay.c": "a5220556275b0662fd004e0ce802baa60871486dcfb5ec9d898f0b68b5740e5c",
    "bt_get8.c": "4dc0623069d549276765b25c37d3f59dee937f8d4ab8b76a40b588ac1ca75fe0",
    "bt_read.c": "972fce8aacd624c3a8f3b17e9a0d1216603ff951ff25ed43b81865facb9f24da",
}


def put(path, data):
    if not path.is_file() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def fetch(name, url, digest):
    path = OUT / name
    if path.exists():
        data = path.read_bytes()
    else:
        if os.environ.get("OCHA_OFFLINE") == "1":
            raise FileNotFoundError(path)
        with urllib.request.urlopen(url, timeout=180) as response:
            data = response.read(100 << 20)
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected contents: {name}")
    put(path, data)
    return path


def export_modules(ida, exe):
    if hashlib.sha256(exe.read_bytes()).hexdigest() != EXE_SHA:
        raise ValueError("Unsupported Brotato.exe, recheck the clock and reader RVAs before exporting")
    with tempfile.TemporaryDirectory(dir=OUT) as temp:
        work = Path(temp)
        script = Path(__file__).with_name("brotato_ida.py")
        result = subprocess.run([ida, "-A", "-a", f"-L{OUT / 'ida.log'}", f"-o{work / 'timing.i64'}",
                                 f'-S"{script}"', exe.resolve()], check=False)
        if result.returncode:
            error = work / "export-error.txt"
            raise RuntimeError(error.read_text(encoding="utf8") if error.exists() else "See build/brotato/ida.log")
        translated_source(work)
        for name in EXPORTS:
            put(OUT / "exports" / name, (work / name).read_bytes())


def translated_source(folder):
    # Reject changes in register inference, field offsets or generated control flow.
    # Only the calling convention annotations and IDA's integer spelling need mapping.
    code = ""
    for name, digest in EXPORTS.items():
        body = (folder / name).read_text(encoding="utf8")
        if hashlib.sha256(body.encode()).hexdigest() != digest:
            raise ValueError(f"Unreviewed Hex-Rays output: {name}")
        body = body.replace("unsigned __int64", "uint64_t").replace("__usercall ", "")
        body = body.replace("unsigned __int8", "uint8_t")
        for reg in ("rax", "rcx", "edx", "rdx", "al", "r8"):
            body = body.replace(f"@<{reg}>", "")
        code += "static " + body
    return code.encode()


def build_deps(use_ida):
    LIB.mkdir(parents=True, exist_ok=True)
    flags = []
    if use_ida:
        put(OUT / "bt_modules.inc", translated_source(OUT / "exports"))
        flags = ["-DBROTATO_IDA", "-I", OUT]
    print("Brotato clock and memory readers:", "Hex-Rays x64 -> C -> ARM64" if use_ida else "portable Android")
    name = "libbrotato_deps.so"
    with tempfile.TemporaryDirectory(prefix=".deps-", dir=LIB) as temp:
        obj = Path(temp) / "deps.o"
        subprocess.run([*wrap_compiler(LLVM / "clang.exe"), "--target=aarch64-linux-android34", "-std=c11", "-O2",
                        "-Wall", "-Wextra", "-Werror", "-fPIC", *flags, "-c", NATIVE / "deps.c", "-o", obj], check=True)
        subprocess.run([LLVM / "clang.exe", "--target=aarch64-linux-android34", "-shared", "-fPIC",
                        "-Wl,--no-undefined", "-Wl,--strip-all",
                        "-Wl,-z,max-page-size=16384,-z,relro,-z,now,-soname," + name,
                        obj, "-llog", "-o", LIB / name], check=True)


def configure_engine():
    source = fetch("source.zip", f"https://codeload.github.com/godotengine/godot/zip/{REV}",
                   "4c45c6ed5cb81e03c65fd26c4561a2d3ba18c3ce23352f37e5fc3166a0e37625")
    with ZipFile(source) as archive:
        if not (SRC / ".ocha-source").exists():
            archive.extractall(OUT)
            put(SRC / ".ocha-source", REV.encode())

        def original(path):
            return archive.read(f"{SRC.name}/{path}")

        # Link Godot to the native Ocha event loop. No Java classes or JNI adapter.
        platform = SRC / "platform/android"
        put(platform / "ocha_runtime.cpp", (NATIVE / "runtime.cpp").read_bytes())
        put(platform / "ocha_abi.h", (ROOT / "sdk/include/ocha/abi.h").read_bytes())
        put(platform / "api/api.cpp", b"void register_android_api() {}\nvoid unregister_android_api() {}\n")
        script = original("platform/android/SCsub")
        start = script.index(b"android_files = [")
        end = script.index(b"env_android = ", start)
        put(platform / "SCsub", script[:start] + b'android_files = ["ocha_runtime.cpp"]\n' + script[end:])
        detect = original("platform/android/detect.py").replace(b"libgodot_android.so", b"libgodo3_android.so")
        detect = detect.replace(b"28.1.13356709", NDK.name.encode())
        detect = detect.replace(b'env.Append(LIBS=["OpenSLES"',
                                b'env.Append(LIBPATH=["#../lib/arm64-v8a"])\n    env.Append(LIBS=["brotato_deps", "aaudio"')
        detect += b'\n    env.Append(LINKFLAGS=["-Wl,-z,max-page-size=16384", "-Wl,-rpath,$$ORIGIN"])\n'
        put(platform / "detect.py", detect)
        # This Android build has no Steam singleton. Advertise only supported
        # features so the original platform selector can choose LocalPlatform.
        settings = original("core/project_settings.cpp").replace(
            b"custom_features.insert(custom_feature_array[i]);",
            b'if (custom_feature_array[i] != "steam") custom_features.insert(custom_feature_array[i]);')
        put(SRC / "core/project_settings.cpp", settings)
        script_path = "modules/gdscript/gdscript.cpp"
        script = original(script_path)
        finish = b"void GDScriptLanguage::finish() {\n"
        if script.count(finish) != 1:
            raise ValueError("Missing GDScript shutdown hook")
        put(SRC / script_path, script.replace(finish, finish + (NATIVE / "script_finish.inc").read_bytes()))
        put(SRC / "main/input_default.cpp", original("main/input_default.cpp"))
        main = original("main/main.cpp")
        # The PC log writers expect user://logs to exist before the first scene.
        main = main.replace(b'GLOBAL_DEF("logging/file_logging/enable_file_logging", false);',
                            b'GLOBAL_DEF("logging/file_logging/enable_file_logging", true);')
        main = main.replace(b'GLOBAL_DEF("logging/file_logging/max_log_files", 5);',
                            b'GLOBAL_DEF("logging/file_logging/max_log_files", 2);')
        put(SRC / "main/main.cpp", b'extern "C" void brotato_mount_pack(const char *);\n' + main.replace(
            b"if (globals->setup(project_path, main_pack,",
            b"brotato_mount_pack(main_pack.utf8().get_data());\n\tif (globals->setup(project_path, main_pack,"))
        pack = original("core/io/file_access_pack.cpp")
        pack = pack.replace(b'#include "file_access_pack.h"',
                            b'#include "file_access_pack.h"\n' + (NATIVE / "pack.inc").read_bytes())
        for path in (b"p_path", b"pf.pack"):
            pack = pack.replace(b"FileAccess::open(" + path + b", FileAccess::READ)",
                                b"open_brotato_pack(" + path + b")")
        put(SRC / "core/io/file_access_pack.cpp", pack)
        memory = original("core/io/file_access_memory.cpp")
        start = memory.index(b"uint8_t FileAccessMemory::get_8() const")
        end = memory.index(b"Error FileAccessMemory::get_error()", start)
        put(SRC / "core/io/file_access_memory.cpp", memory[:start] + b'''extern "C" uint8_t brotato_get8(uint8_t *, uint64_t, uint64_t *);
extern "C" uint64_t brotato_read(uint8_t *, uint64_t, uint64_t *, uint8_t *, uint64_t);
uint8_t FileAccessMemory::get_8() const { return brotato_get8(data, length, &pos); }
uint64_t FileAccessMemory::get_buffer(uint8_t *dst, uint64_t count) const {
    return brotato_read(data, length, &pos, dst, count);
}

''' + memory[end:])
        unix = original("drivers/unix/os_unix.cpp")
        start = unix.index(b"void OS_Unix::delay_usec(")
        end = unix.index(b"Error OS_Unix::execute(", start)
        put(SRC / "drivers/unix/os_unix.cpp", unix[:start] + b'''extern "C" uint64_t brotato_ticks_usec();
extern "C" void brotato_delay_usec(uint32_t);
void OS_Unix::delay_usec(uint32_t us) const { brotato_delay_usec(us); }
uint64_t OS_Unix::get_ticks_usec() const { return brotato_ticks_usec(); }

''' + unix[end:])
        for name in ("LICENSE.txt", "COPYRIGHT.txt"):
            put(OUT / "assets/licenses" / ("godot3-" + name), original(name))


def stage(jobs, portable=False):
    build_deps(not portable and (OUT / "exports").exists())
    configure_engine()
    env = dict(os.environ, ANDROID_SDK_ROOT=SDK.as_posix())
    if (OUT / "vendor/SCons").is_dir():
        env["PYTHONPATH"] = str(OUT / "vendor")
    disabled = ("bullet", "gdnative", "webm", "theora", "visual_script", "websocket",
                "webrtc", "upnp", "enet", "mobile_vr", "vhacd")
    subprocess.run([sys.executable, "-m", "SCons", "platform=android", "android_arch=arm64v8",
                    "target=release", "tools=no", "optimize=size", "ndk_platform=android-34",
                    "disable_3d=yes", *(f"module_{name}_enabled=no" for name in disabled), f"-j{jobs}"],
                   cwd=SRC, env=env, check=True)
    binary = SRC / "platform/android/java/lib/libs/release/arm64-v8a/libgodot_android.so"
    subprocess.run([LLVM / "llvm-strip.exe", "-o", LIB / "libgodo3_android.so", binary], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--ida", type=Path, help="IDA Pro idat.exe with Hex-Rays x64")
    parser.add_argument("--exe", type=Path, help="Local Windows Brotato.exe")
    parser.add_argument("--portable", action="store_true", help="Ignore cached IDA output")
    parser.add_argument("-j", type=int, default=min(12, os.cpu_count() or 4))
    args = parser.parse_args()
    if bool(args.ida) != bool(args.exe) or (args.ida and args.portable):
        parser.error("Pass both --ida and --exe, or neither")
    OUT.mkdir(parents=True, exist_ok=True)
    if args.ida:
        export_modules(args.ida, args.exe)
    stage(args.j, args.portable)
