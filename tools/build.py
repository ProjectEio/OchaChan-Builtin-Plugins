"""Build Ocha's minimal native FFI host, standalone liblzma.so, and C++20 plugins."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

if __package__:
    from .android_env import LLVM, ROOT, wrap_compiler
    from .engine_pack import ALL_ENGINES, CATALOG, build_modules, distribute, recipe
else:
    from android_env import LLVM, ROOT, wrap_compiler
    from engine_pack import ALL_ENGINES, CATALOG, build_modules, distribute, recipe

OUT = ROOT / "build"


def run(*args):
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True)


def build_library(dest, name, source, *, android, exports, link=()):
    source_folder = ROOT / "third_party" / name
    dest.mkdir(parents=True, exist_ok=True)
    if android:
        out = dest / f"lib{name}.so"
        compiler = LLVM / "clang.exe"
        compile_flags = ["--target=aarch64-linux-android34", "-fPIC"]
        link_flags = ["--target=aarch64-linux-android34", "-fPIC", "-Wl,-z,max-page-size=16384",
                      "-Wl,-z,relro,-z,now", f"-Wl,-soname,{out.name}"]
    else:
        out = dest / f"{name}.dll"
        compiler = "clang"
        compile_flags = ["-D_CRT_SECURE_NO_WARNINGS"]
        link_flags = [*(f"-Wl,/EXPORT:{symbol}" for symbol in exports)]
    # Keep intermediate objects in a disposable directory. The compile step is
    # cacheable while the final link remains outside ccache.
    with tempfile.TemporaryDirectory(prefix=f".{name}-", dir=dest) as folder:
        obj = Path(folder) / f"{name}.o"
        run(*wrap_compiler(compiler), "-O2", *compile_flags, "-I", source_folder,
            "-c", source_folder / source, "-o", obj)
        run(compiler, "-shared", *link_flags, obj, *link, "-o", out)
    return out


def build_lzma(dest, android=True):
    return build_library(dest, "lzma", "LzmaDec.c", android=android, exports=["LzmaDecode"])


def build_vorbis(dest, android=True):
    exports = ["open_memory", "close", "get_info", "seek_start", "get_samples_float_interleaved"]
    return build_library(
        dest, "vorbis", "fsb_vorbis.c", android=android,
        exports=[f"stb_vorbis_{fn}" for fn in exports], link=["-lm"] if android else [],
    )


HOST_FLAGS = (
    "-std=c++20", "-O2", "-Wall", "-Wextra", "-D_CRT_SECURE_NO_WARNINGS",
    "-I", ROOT / "sdk/include", "-I", ROOT / "native",
    "-I", ROOT / "build/generated-headers",
)
HOST_UNITS = ("engine", "elf_loader", "bridge")


def build_host(tmp, android=True):
    if android:
        cxx = LLVM / "clang++.exe"
        sources = [ROOT / f"native/{unit}.cpp" for unit in (*HOST_UNITS, "surface_android")]
        compile_flags = ["--target=aarch64-linux-android34", "-fPIC",
                         "-fvisibility=hidden", "-fvisibility-inlines-hidden",
                         "-ffunction-sections", "-fdata-sections"]
        link_flags = ["--target=aarch64-linux-android34", "-fPIC", "-shared",
                      "-Wl,--exclude-libs,ALL,--gc-sections",
                      "-Wl,-z,max-page-size=16384",
                      "-Wl,-z,relro,-z,now",
                      "-Wl,--no-undefined",
                      "-static-libstdc++",
                      "-landroid",
                      "-ldl",
                      "-lm"]
        objects = []
        for source in sources:
            obj = tmp / f"{source.stem}.o"
            run(*wrap_compiler(cxx), *HOST_FLAGS, *compile_flags, "-c", source, "-o", obj)
            objects.append(obj)
        out = tmp / "libocha.so"
        run(cxx, *objects, *link_flags, "-Wl,-soname,libocha.so", "-o", out)
        return out
    out = OUT / "ocha.dll"
    # Windows tests link the same objects as the Flutter host.
    objects = []
    for unit in HOST_UNITS:
        obj = tmp / f"{unit}.obj"
        run(*wrap_compiler("clang++"), *HOST_FLAGS, "-c", ROOT / f"native/{unit}.cpp", "-o", obj)
        objects.append(obj)
    run("clang++", *objects, "-shared", "-o", out)
    return out


def stage_android(tmp):
    stale_assets = OUT / "host_assets"
    if stale_assets.exists():
        shutil.rmtree(stale_assets)
    dest = OUT / "host_libs/arm64-v8a"
    dest.mkdir(parents=True, exist_ok=True)
    stale_tcc = dest / "libtcc.so"
    if stale_tcc.exists():
        stale_tcc.unlink()
    build_lzma(dest, android=True)
    build_vorbis(dest, android=True)
    extract = tmp / "extract.o"
    run(*wrap_compiler(LLVM / "clang++.exe"), "--target=aarch64-linux-android34", "-std=c++20",
        "-O3", "-fPIC", "-fvisibility=hidden", ROOT / "native/extract.cpp", "-c", "-o", extract)
    run(LLVM / "clang++.exe", "--target=aarch64-linux-android34", "-shared", "-static-libstdc++",
        "-Wl,-z,max-page-size=16384", "-Wl,-z,relro,-z,now", "-Wl,--no-undefined",
        extract, "-lz", "-o", dest / "libocha_import.so")
    so = build_host(tmp, android=True)
    so.replace(dest / "libocha.so")
    key = OUT / "debug.p12"
    if not key.exists():
        java = os.getenv("OCHA_JDK") or os.getenv("JAVA_HOME")
        run(
            Path(java) / "bin/keytool" if java else "keytool",
            "-genkeypair",
            "-keystore", key,
            "-storepass", "android",
            "-alias", "debug",
            "-dname", "CN=Ocha Development",
            "-keyalg", "RSA",
            "-validity", "3650",
        )
    print("Android minimal native host staged (libocha.so + liblzma.so + libvorbis.so + libocha_import.so)")


def stage_majiro_fixture(tmp, fixture):
    # Only test copies/hard links are exposed to the host. All saves go to tmp.
    container = tmp / "majiro-fixture"
    folder = container / "data/nested"
    folder.mkdir(parents=True)

    def destination(path):
        if not path.name or ":" in path.name or "\\" in path.name:
            return None
        ext = path.suffix.lower()
        if ext in (".arc", ".ttf"):
            return folder / path.name
        if ext in (".avi", ".wmv", ".asf", ".mpg", ".mpeg"):
            (folder / "movie").mkdir(exist_ok=True)
            return folder / "movie" / path.name
        return None

    if fixture.is_dir():
        for source in fixture.rglob("*"):
            if source.is_file() and (target := destination(source)):
                if target.exists():
                    raise ValueError(f"Duplicate resource: {source.name}")
                try:
                    os.link(source, target)
                except OSError:
                    shutil.copyfile(source, target)
    else:
        with zipfile.ZipFile(fixture) as z:
            for member in z.infolist():
                file = Path(member.filename)
                if not member.is_dir() and (out := destination(file)):
                    with z.open(member) as source, out.open("xb") as target:
                        shutil.copyfileobj(source, target, 1024 * 1024)
    index = "".join(f"{p.stat().st_size}\tnested/{p.relative_to(folder).as_posix()}\n"
                    for p in sorted(folder.rglob("*")) if p.is_file())
    (container / "index.tsv").write_text(index, encoding="utf-8")
    (container / "title.txt").write_text(fixture.stem, encoding="utf-8")
    return container


def export_import_samples(matrix):
    # Exercise the same independently authored cases through ZIP import in Flutter.
    target = OUT / "engine-fixtures"
    target.mkdir(exist_ok=True)
    for key in CATALOG:
        for kind in ("valid", "negative"):
            data = matrix / key / kind / "data"
            with zipfile.ZipFile(target / f"{key}-{kind}.zip", "w", zipfile.ZIP_DEFLATED) as z:
                for path in sorted(data.rglob("*")):
                    if path.is_file():
                        z.write(path, path.relative_to(data).as_posix())
    (target / "plugins.txt").write_text("\n".join(CATALOG), encoding="utf-8")
    # Keep the byte-for-byte inputs that the native tests actually opened.
    # The index excludes prior runs' files and runtime-generated saves.
    scenarios = []
    for line in (matrix / "playable.tsv").read_text(encoding="utf-8").splitlines():
        key, relative = line.split("\t")
        case = matrix / relative
        name = f"play-{key}-{case.name}.zip"
        with zipfile.ZipFile(target / name, "w", zipfile.ZIP_DEFLATED) as z:
            for entry in (case / "index.tsv").read_text(encoding="utf-8").splitlines():
                size, member = entry.split("\t")
                path = case / "data" / member
                if path.stat().st_size != int(size):
                    raise ValueError(f"Fixture changed after running {key}: {member}")
                z.write(path, member)
        scenarios.append(f"{key}\t{name}\n")
    (target / "playable.tsv").write_text("".join(scenarios), encoding="utf-8")


def run_tests(tmp, fixture, majiro_fixture, mages_fixture=None):
    run("clang", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", ROOT / "sdk/include",
        ROOT / "tests/sdk.c", "-o", tmp / "sdk-test.exe")
    run(tmp / "sdk-test.exe")
    run("clang++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
        "-I", ROOT / "sdk/include", "-I", ROOT / "native", ROOT / "tests/detection.cpp",
        "-o", tmp / "detection-test.exe")
    run(tmp / "detection-test.exe", tmp / "detectors")
    gb = ROOT / "plugins/gbstudio/src"
    run("clang", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        "-c", gb / "core.c", "-o", tmp / "gb-core.o")
    run("clang++", "-std=c++20", "-O2", "-I", gb, ROOT / "tests/gameboy.cpp",
        tmp / "gb-core.o", "-o", tmp / "gb-test.exe")
    run(tmp / "gb-test.exe")
    build_host(tmp, android=False)
    vorbis_path = build_vorbis(OUT, android=False)
    test_plugins = OUT / "plugins"
    lzma_path = build_lzma(OUT, android=False)
    build_modules(tmp, test_plugins, LLVM, run, False, ALL_ENGINES)

    def compile_test(name, *extra):
        exe = tmp / f"{name}.exe"
        run("clang++", *HOST_FLAGS, ROOT / f"tests/{name}.cpp", *extra, "-o", exe)
        return exe

    engine = (tmp / "engine.obj", tmp / "elf_loader.obj")
    run("clang", "-std=c11", "-Wall", "-Wextra", "-Werror", "-shared",
        "-I", ROOT / "sdk/include", ROOT / "tests/player_request.c", "-o", tmp / "test_player.dll")
    # The WebView fixture needs the Android selection policy on Windows.
    launch = compile_test("player_launch", "-DOCHA_WEB_HOST_TEST",
                          ROOT / "native/engine.cpp", tmp / "elf_loader.obj")
    run(launch, test_plugins, tmp / "launch-tests", tmp / "test_player.dll")
    # Only scan this build's modules. Other DLLs in the developer's output
    # directory can belong to external engines or earlier experiments.
    selected = tmp / "families"
    selected.mkdir()
    for name in CATALOG:
        shutil.copy2(test_plugins / (name + ".dll"), selected)
    run(compile_test("engines", *engine), selected, tmp / "family-tests", len(CATALOG))
    run(compile_test("engine_matrix", *engine), selected, tmp / "matrix-tests", len(CATALOG))
    export_import_samples(tmp / "matrix-tests")
    run(sys.executable, "-B", ROOT / "tests/public_games.py", "--synthetic-only")

    shared = (
        "-I",
        ROOT / "plugins/shared",
        "-I",
        ROOT / "build/generated-headers",
        "-I",
        tmp,
        tmp / "libocha_shared.a",
    )
    run(compile_test("plugin_archives", *shared), tmp / "sample.arc")
    run(compile_test("archive_readers", "-I", ROOT, *shared), tmp / "reader-tests")
    run(compile_test("playable_archives", *engine), test_plugins, tmp / "playable-archive-tests")
    run(compile_test("motion", "-I", ROOT / "third_party/vorbis", *shared))

    run("clang", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-shared",
        "-I", ROOT / "sdk/include", ROOT / "tests/pipeline.c", "-o", tmp / "pipeline.dll")
    run(compile_test("frame_transport", *engine, tmp / "bridge.obj"), tmp / "pipeline.dll", tmp / "frame-test")

    shutil.copy2(vorbis_path, tmp / vorbis_path.name)
    mages = compile_test("mages", "-I", tmp, "-I", ROOT / "build/generated-headers",
                         "-I", ROOT / "plugins/shared",
                         "-I", ROOT / "plugins/mages/src", "-I", ROOT / "third_party/vorbis",
                         ROOT / "plugins/mages/src/images.cpp")
    run(mages, tmp / "mages-tests", *([mages_fixture] if mages_fixture else []))
    majiro = compile_test("majiro_test", "-I", tmp, "-I", ROOT / "build/generated-headers",
                          "-I", ROOT / "plugins/majiro/include",
                          "-I", ROOT / "third_party/vorbis", *engine)
    args = [test_plugins / "majiro.dll", tmp]
    if majiro_fixture:
        args.append(stage_majiro_fixture(tmp, majiro_fixture))
    run(majiro, *args)

    shutil.copy2(lzma_path, tmp / lzma_path.name)
    args = [test_plugins / "unity.dll", tmp]
    if fixture:
        args.append(fixture)
    run(compile_test("native_test", *engine), *args)
    if fixture and fixture.is_dir():
        bundle = min(fixture.rglob("*.scenarios.asset"), key=lambda p: len(str(p)))
        routes = compile_test("routes", "-I", ROOT / "plugins/unity/include", "-I", ROOT / "third_party/lzma")
        with bundle.open("rb") as stream:
            subprocess.run([routes, lzma_path], cwd=ROOT, stdin=stream, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--test", action="store_true")
    parser.add_argument("--fixture", type=Path, help="Optional local regression dataset for --test")
    parser.add_argument("--majiro-fixture", type=Path, help="Optional SUMIRE ZIP or directory for --test")
    parser.add_argument("--mages-fixture", type=Path, help="Optional STEINS;GATE USRDIR for --test")
    parser.add_argument("--plugin", nargs="?", const="all", choices=("all", "engines", *ALL_ENGINES))
    parser.add_argument("--distribute-engines", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    if args.distribute_engines:
        distribute(OUT / "plugins", ROOT / "dist/engines", ALL_ENGINES)
        raise SystemExit(0)
    if LLVM is None and (args.plugin or not args.test):
        parser.error("Set ANDROID_HOME, sdk.dir in android/local.properties, or ANDROID_NDK_HOME")
    with tempfile.TemporaryDirectory(dir=OUT) as d:
        tmp = Path(d)
        if args.plugin:
            keys = {"all": ALL_ENGINES, "engines": CATALOG}.get(args.plugin, (args.plugin,))
            if any(recipe(key).get("lzma") for key in keys):
                build_lzma(OUT / "host_libs/arm64-v8a")
            build_modules(tmp, OUT / "plugins", LLVM, run, True, keys)
            if args.plugin not in ("all", "engines"):
                distribute(OUT / "plugins", ROOT / "dist/engines", [args.plugin])
                print(f"Install {ROOT / 'dist/engines' / (args.plugin + '.zip')}")
            raise SystemExit(0)
        if args.test:
            run_tests(tmp, args.fixture, args.majiro_fixture, args.mages_fixture)
        else:
            stage_android(tmp)
