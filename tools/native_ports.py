"""Stage verified native cores. No library or executable is loaded from game data."""
import argparse
import hashlib
import io
import subprocess
import tempfile
import urllib.request
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .android_env import wrap_compiler
    from .system4_runtime import put
else:
    from android_env import wrap_compiler
    from system4_runtime import put

CACHE = Path(__file__).resolve().parents[1] / "build/native-ports"
UPSTREAM = "https://buildbot.libretro.com/nightly/"
PLATFORMS = {"android": ("android/latest/arm64-v8a", "_libretro_android.so"),
             "windows": ("windows/x86_64/latest", "_libretro.dll")}
# Upstream source and license references are pinned separately from buildbot artifacts.
SOURCES = {
    "easyrpg": ("EasyRPG/Player", "63a773fa5ac5de9138e4d592c0267e8bc34ac8a4", "COPYING"),
    "retro8": ("libretro/retro8", "ddc06a142398ee9755894b3f0bb17c8dc428151d", "LICENSE"),
    "lutro": ("libretro/libretro-lutro", "7784e02033bf9d786ba55ea1fd33cb0c06fc66b4", "LICENSE"),
    "tic80": ("nesbox/TIC-80", "3f80fb39cdb07e1d4d71ec631edae0b6dc94dd21", "LICENSE"),
}
HASHES = {
    "retro8-source.zip": "867ec9d40c8fab8d8f404ba056d2fbaceafa8bed9edacea074dca40075694e16",
    "lutro-source.zip": "bb0c346dbac03ae6609b07c3871d1ac74a4082c7893c0a7b8fbaf48afdf2848c",
    "easyrpg.license": "8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903",
    "easyrpg_libretro_android.so": "f5862ec2c8dcce0fbaf82a515fd567f72c6782329ec887f5017cbbfd1b0fad36",
    "easyrpg_libretro.dll": "33bfe1a933f007ff4fdc439ffe3b58ddf1b1d43ff0507be6fa035acd55d04cdf",
    "lutro.license": "6a6eee7305242eb3ee6a82d1f9971c5e8a3bcc9d605e92efb28c36db672c3d16",
    "lutro_libretro.dll": "a80a25ef278698535b347c8daf842b4a7b8ae07cd65d1ddc7a609a6d34b8e209",
    "retro8.license": "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986",
    "tic80.license": "f78d627327e763b070de95b2da58c5f040343a5290961d7fc88c578ae4c59f33",
    "tic80_libretro_android.so": "0437cd9d05897999804d26f9f0f047f61c2a093ffe8458524c104bea6c0e8edb",
    "tic80_libretro.dll": "cdc64ac62cf9a9f6ee63f2d04d685a962b586dbb4bdf0e2a3f7c69f44a7505f2",
}
# The buildbot rotates "latest". Keep existing offline builds usable and
# accept only individually pinned replacements when warming the CI cache.
ANDROID_NIGHTLIES = {
    "easyrpg_libretro_android.so": {"ee49c7bf948fe9bc68848ca8dfd368e6c0187c2dc244a41b729e0f1d0900313d"},
}


def verified(name, url, offline=False, member=None):
    file = CACHE / name
    if file.is_file():
        data = file.read_bytes()
    elif offline:
        raise FileNotFoundError(file)
    else:
        with urllib.request.urlopen(url, timeout=120) as response:
            data = response.read((64 << 20) + 1)
        if member:
            with ZipFile(io.BytesIO(data)) as archive:
                if archive.getinfo(member).file_size > 64 << 20:
                    raise ValueError("Oversized core " + member)
                data = archive.read(member)
    digest = hashlib.sha256(data).hexdigest()
    if digest != HASHES[name] and digest not in ANDROID_NIGHTLIES.get(name, ()):
        raise ValueError(f"{name} differs from the reviewed build. Restore the pinned file in {CACHE}")
    put(file, data)
    return data


def compile_core(name, platform, offline):
    if __package__:
        from .system4.build_android import NDK
    else:
        from system4.build_android import NDK
    repo, rev, _ = SOURCES[name]
    data = verified(name + "-source.zip", f"https://codeload.github.com/{repo}/zip/{rev}", offline)
    target = CACHE / name / platform / rev[:12]
    out = target / ("libs/arm64-v8a/libretro.so" if platform == "android" else "retro8.dll")
    stamp = target / "stamp"
    key = hashlib.sha256(Path(__file__).read_bytes() + (NDK / "source.properties").read_bytes()).hexdigest()
    if out.is_file() and stamp.is_file() and stamp.read_text() == key:
        return out.read_bytes()
    with ZipFile(io.BytesIO(data)) as z:
        for item in z.infolist():
            if item.is_dir():
                continue
            rel = item.filename.split("/", 1)[1]
            put(target / rel, z.read(item))

    def replace(name, old, new):
        path = target / name
        text = path.read_text(encoding="utf-8")
        if old not in text:
            raise ValueError(name)
        put(path, text.replace(old, new).encode())

    files = "$(SOURCES_C) $(VORBIS_SOURCES_C)" if name == "lutro" else "$(SOURCES_CXX) $(SOURCES_C)"
    replace("jni/Android.mk", "LOCAL_SRC_FILES := " + files,
            "LOCAL_SRC_FILES := $(patsubst jni/%,%," + files + ")")
    replace("jni/Android.mk", "$(shell git rev-parse --short HEAD || echo unknown)", rev[:8])
    if name == "retro8":
        # PICO-8 returns black outside the 128x128 sheet and clips sprite writes.
        replace("src/vm/lua_bridge.cpp", "  lua_pushnumber(L, machine->memory().spriteSheet(x, y)->get(x));",
                "  lua_pushnumber(L, unsigned(x) < 128 && unsigned(y) < 128 ? "
                "machine->memory().spriteSheet(x, y)->get(x) : 0);")
        replace("src/vm/lua_bridge.cpp", "  machine->memory().spriteSheet(x, y)->set(x, c);",
                "  if (unsigned(x) < 128 && unsigned(y) < 128) machine->memory().spriteSheet(x, y)->set(x, c);")
    else:
        # The embedded Lua stores strings after a union. Use the actual Lua string
        # length for the weak-table flags rather than a C string bound on the union.
        replace("deps/lua/src/lgc.c", """    weakkey = (strchr(svalue(mode), 'k') != NULL);
    weakvalue = (strchr(svalue(mode), 'v') != NULL);""", """    for (size_t j = 0; j < tsvalue(mode)->len && svalue(mode)[j]; ++j) {
      weakkey |= svalue(mode)[j] == 'k';
      weakvalue |= svalue(mode)[j] == 'v';
    }""")
        # Leave require() with only built-in modules and the project loader.
        replace("lutro.c", 'luaL_dostring(L, "love = lutro");', '''luaL_dostring(L, "love = lutro; "
          "for i = #package.loaders, 3, -1 do package.loaders[i] = nil end; "
          "package.loadlib=nil; dofile=nil; loadfile=nil; "
          "io=nil; debug={traceback=debug.traceback}; package.loaded.io=nil; package.loaded.debug=nil; "
          "os.execute=nil; os.remove=nil; os.rename=nil; os.exit=nil; os.tmpname=nil");''')
    if platform == "android":
        subprocess.run([NDK / "ndk-build.cmd", "-j8", "APP_ABI=arm64-v8a", "APP_PLATFORM=android-34",
                        "APP_SUPPORT_FLEXIBLE_PAGE_SIZES=true", "NDK_DEBUG=0"], cwd=target, check=True)
    else:
        flags = ["-O2", "-D__LIBRETRO__", "-DNOGDB", "-D_CRT_SECURE_NO_WARNINGS"]
        dirs = [Path("src") / part for part in ("io", "libretro", "vm")]
        flags += ["-Isrc", "-Isrc/lua"] + ["-I" + str(folder) for folder in dirs]
        sources = [file.relative_to(target) for file in (target / "src/lua").glob("*.c")]
        cpp = [file.relative_to(target) for part in dirs for file in (target / part).glob("*.cpp")]
        with tempfile.TemporaryDirectory(prefix=".objects-", dir=target) as temp:
            temp = Path(temp)
            objects = []
            for index, source in enumerate(sources):
                obj = temp / f"{index}-{source.stem}.o"
                subprocess.run([*wrap_compiler("clang"), *flags, "-c", source, "-o", obj],
                               cwd=target, check=True)
                objects.append(obj)
            for index, source in enumerate(cpp, len(objects)):
                obj = temp / f"{index}-{source.stem}.o"
                subprocess.run([*wrap_compiler("clang++"), *flags, "-std=c++17", "-Dssize_t=ptrdiff_t",
                                "-c", source, "-o", obj], cwd=target, check=True)
                objects.append(obj)
            subprocess.run(["clang++", "-shared", *objects, "-o", out], cwd=target, check=True)
    put(stamp, key.encode())
    return out.read_bytes()


def prebuilt(name, platform, offline):
    folder, suffix = PLATFORMS[platform]
    member = name + suffix
    url = f"{UPSTREAM}{folder}/{member}.zip"
    return verified(member, url, offline, member), url


def stage(platform, dest, offline=False, keys=None):
    for name in keys or SOURCES:
        repo, commit, license_file = SOURCES[name]
        source = f"https://github.com/{repo}"
        compile_source = name == "retro8" or (name == "lutro" and platform == "android")
        if compile_source:
            library = compile_core(name, platform, offline)
            url = f"{source}/tree/{commit} (Android build with tools/native_ports.py)"
        else:
            library, url = prebuilt(name, platform, offline)
        filename = f"libocha_{name}.so" if platform == "android" else f"ocha_{name}.dll"
        put(dest / filename, library)
        if platform == "android":
            license_url = f"https://raw.githubusercontent.com/{repo}/{commit}/{license_file}"
            license_data = verified(name + ".license", license_url, offline)
            notice = f"{name}\n{source}\n{url}\nSHA256 {hashlib.sha256(library).hexdigest()}\n{license_url}\n\n"
            put(CACHE / "assets/licenses" / name, notice.encode() + license_data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--cache-prebuilt", action="store_true", help="Verify and cache Android buildbot inputs")
    args = parser.parse_args()
    if args.cache_prebuilt:
        for core in ("easyrpg", "tic80"):
            prebuilt(core, "android", args.offline)
    else:
        stage("android", CACHE / "lib/arm64-v8a", args.offline)
