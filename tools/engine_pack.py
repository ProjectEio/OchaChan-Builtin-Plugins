"""Build one ABI 8 engine from each plugins/<id>/src/plugin.cpp and ocha.ini."""
import importlib
import os
import re
import shutil
import tomllib
import zipfile
from concurrent.futures import ThreadPoolExecutor
from functools import cache
from pathlib import Path

if __package__:
    from .android_env import wrap_compiler
    from .charsets import generate_cp932, generate_system4
    from .plugin_manifest import is_arm64_module, parse_manifest
else:
    from android_env import wrap_compiler
    from charsets import generate_cp932, generate_system4
    from plugin_manifest import is_arm64_module, parse_manifest

ROOT = Path(__file__).resolve().parents[1]
PLUGINS = ROOT / "plugins"
SHARED = PLUGINS / "shared"
# Discovery only. A selected build never generates or edits any plugin source.
ALL_ENGINES = tuple(sorted(p.parent.name for p in PLUGINS.glob("*/ocha.ini")))


@cache
def recipe(key):
    """Build-only metadata from the checkout. Never read from an installed ZIP."""
    file = PLUGINS / key / "build.toml"
    return tomllib.loads(file.read_text(encoding="utf8")) if file.is_file() else {}


def native_player(key):
    config = recipe(key)
    if "native" in config:
        if not isinstance(config["native"], bool):
            raise ValueError(f"Invalid native flag for {key}")
        return config["native"]
    return any(
        (PLUGINS / key / "src" / name).is_file() for name in ("script.hpp", "player.hpp"))


def platform_builder(key, android):
    platform = "android" if android else "windows"
    name = recipe(key).get(platform + "_builder")
    if name is not None and (not re.fullmatch("[a-z][a-z0-9_]*", name)
                             or not (ROOT / "tools" / (name + ".py")).is_file()):
        raise ValueError(f"Invalid {platform} builder for {key}")
    return name


CATALOG = tuple(key for key in ALL_ENGINES if recipe(key).get("matrix", True))


def runtime_files(key, android=True):
    section = "runtime_files" if android else "windows_runtime_files"
    files = recipe(key).get(section)
    if not files:
        return
    base = (ROOT / "build" / key).resolve()
    library = r"lib[\w-]+\.so" if android else r"[\w-]+\.dll"
    for name, source in files.items():
        if (not re.fullmatch(library + r"|assets/licenses/[\w.-]+\.txt", name) or
                name.casefold() == key + (".so" if android else ".dll")):
            raise ValueError(f"{key}: invalid runtime entry {name}")
        path = (base / source).resolve()
        if not path.is_relative_to(base):
            raise ValueError(f"{key}: invalid runtime path {source}")
        yield name, path


def verify_entries(key, archive):
    folder = PLUGINS / key
    names = archive.namelist()
    expected = {"ocha.ini", key + ".so"}
    for name, _ in runtime_files(key):
        expected.add(name)
        if name.endswith(".so"):
            with archive.open(name) as library:
                header = library.read(20)
            if not is_arm64_module(header):
                raise ValueError(f"{key}: invalid ARM64 runtime {name}")
    for asset in (folder / "assets").rglob("*"):
        if asset.is_file():
            rel = asset.relative_to(folder).as_posix()
            expected.add(rel)
            if archive.read(rel) != asset.read_bytes():
                raise ValueError(f"{key}: stale asset {rel}")
    if recipe(key).get("licenses"):
        licenses = {n for n in names if n.startswith("assets/licenses/") and
                    not any(p in ("", ".", "..") for p in n.split("/")) and
                    "\\" not in n and ":" not in n and
                    re.fullmatch(r"(license|copying|copyright)([.-][\w.-]+)?", n.split("/")[-1], re.I)}
        if not licenses:
            raise ValueError(f"{key}: missing third-party licenses")
        expected.update(licenses)
    if len(names) != len(expected) or set(names) != expected or archive.testzip():
        raise ValueError(f"Unexpected or damaged files in {archive.filename}")


def manifest_fields(key, text):
    fields = parse_manifest(text)
    if fields["id"] != key or fields["kind"] != "engine":
        raise ValueError(f"Expected an engine manifest for {key}")
    return fields


def read_manifest(key):
    folder = PLUGINS / key
    text = (folder / "ocha.ini").read_text(encoding="utf-8-sig")
    fields = manifest_fields(key, text)
    source = (folder / "src/plugin.cpp").read_text(encoding="utf-8-sig")
    registrations = re.findall(r'^\s*OCHA_MODULE\s*\(\s*([^,]+?)\s*,\s*OCHA_ENGINE\s*,',
                               source, re.MULTILINE)
    if registrations != [f'"{key}"']:
        raise ValueError(f'{folder}/src/plugin.cpp must declare OCHA_MODULE("{key}", OCHA_ENGINE, ...)')
    spec = re.search(r'\bModuleSpec\s+spec\s*\{\s*"([^"]+)"', source)
    if spec and spec.group(1) != key:
        raise ValueError(f'{folder}/src/plugin.cpp has a different ModuleSpec ID')
    return text, fields


def package_module(key, dest, android, *, licenses=()):
    manifest, fields = read_manifest(key)
    binary = key + (".so" if android else ".dll")
    if not android:
        fields["entry"] = binary
        manifest = "".join(f"{name}={value}\n" for name, value in fields.items())
    folder = PLUGINS / key
    zip_name = key + (".zip" if android else "-win.zip")
    with zipfile.ZipFile(dest / zip_name, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("ocha.ini", manifest)
        z.write(dest / binary, binary)
        for name, path in runtime_files(key, android):
            z.write(path, name)
        for asset in sorted((folder / "assets").rglob("*")):
            if asset.is_file():
                z.write(asset, asset.relative_to(folder).as_posix())
        for name, data in licenses:
            z.writestr("assets/licenses/" + name, data)


def _android_link_flags(key, binary):
    flags = ["-Wl,-z,max-page-size=16384", "-Wl,-z,relro,-z,now",
             "-Wl,-soname," + binary, "-Wl,--exclude-libs,ALL,--gc-sections",
             "-Wl,--no-undefined", "-Wl,--strip-all"]
    src = PLUGINS / key / "src"
    if native_player(key):
        flags.extend(["-static-libstdc++", "-lEGL", "-lGLESv3", "-laaudio", "-landroid", "-ljnigraphics"])
    elif (src / "web.hpp").is_file() or (src / "package.hpp").is_file():
        flags.append("-static-libstdc++")
    else:
        flags.append("-nostdlib++")
    return [*flags, *recipe(key).get("android_ldflags", [])]


def _stage_runtime(tool, key, dest, android):
    if android:
        tool.stage(6)
        return
    tool.stage(6, "windows")
    for name, source in runtime_files(key, android=False):
        if name.endswith(".dll"):
            shutil.copy2(source, dest / name)


def build_modules(tmp, dest, toolchain, run, android, keys):
    selected = tuple(keys)
    # Stable path so ccache direct mode hits across runs instead of missing on random tmp dirs.
    headers = ROOT / "build/generated-headers"
    headers.mkdir(parents=True, exist_ok=True)
    generate_cp932(headers)
    # Match the generated include set used by CMake.
    generate_system4(headers)
    dest.mkdir(parents=True, exist_ok=True)
    cxx = toolchain / "clang++.exe" if android else "clang++"
    cxx_cmd = wrap_compiler(cxx)
    platform = (["--target=aarch64-linux-android34", "-fPIC", "-fvisibility=hidden",
                 "-ffunction-sections", "-fdata-sections"]
                if android else ["-D_CRT_SECURE_NO_WARNINGS"])
    common = [*platform, "-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra"]
    if android:
        common.append("-fvisibility-inlines-hidden")
    for folder in (SHARED, headers, ROOT / "sdk/include", ROOT / "third_party/vorbis", ROOT / "third_party/lzma"):
        common.extend(["-I", folder])
    formats = tmp / "formats.o"
    run(*cxx_cmd, *common, "-c", SHARED / "formats.cpp", "-o", formats)
    cc = toolchain / "clang.exe" if android else "clang"
    cc_cmd = wrap_compiler(cc)
    # The linker pulls only referenced objects, as it does for ocha_shared in CMake.
    puff = tmp / "puff.o"
    run(*cc_cmd, *platform, "-O2", "-c", SHARED / "puff/puff.c", "-o", puff)
    shared = tmp / "libocha_shared.a"
    run(toolchain / "llvm-ar.exe" if android else "llvm-ar", "rcs", shared, formats, puff)

    def build(key):
        folder = PLUGINS / key
        if builder := platform_builder(key, android):
            tool = importlib.import_module(f"{__package__}.{builder}" if __package__ else builder)
            if android and not recipe(key).get("runtime_files"):
                tool.build(os.environ.get("OCHA_OFFLINE") == "1", 6, dest)
                return
            _stage_runtime(tool, key, dest, android)
        binary = key + (".so" if android else ".dll")
        link = _android_link_flags(key, binary) if android else []
        extra = []
        for unit in sorted((folder / "src").glob("*.c")):
            obj = tmp / f"{key}-{unit.stem}.o"
            run(*cc_cmd, *platform, "-std=c11", "-O2", "-I", ROOT / "sdk/include",
                "-I", folder / "include", "-c", unit, "-o", obj)
            extra.append(obj)
        objects = []
        for unit in sorted((folder / "src").glob("*.cpp")):
            obj = tmp / f"{key}-{unit.stem}.o"
            run(*cxx_cmd, *common, "-I", folder / "include", "-c", unit, "-o", obj)
            objects.append(obj)
        run(cxx, *platform, "-shared", *objects, *extra, shared, *link, "-o", dest / binary)
        package_module(key, dest, android)

    # Each interpreter is compiled in its own module.
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(build, selected))
    print(f"Packaged {len(selected)} independent {'ARM64' if android else 'Windows'} plugins")


def distribute(src, dest, keys):
    dest.mkdir(parents=True, exist_ok=True)
    for key in keys:
        shutil.copyfile(src / (key + ".zip"), dest / (key + ".zip"))
