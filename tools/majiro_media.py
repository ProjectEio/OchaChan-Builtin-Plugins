"""Build a private local-file decoder for Majiro movie commands."""

from pathlib import Path

if __package__:
    from .android_env import ccache_path
    from .native_media import build, dependencies
else:
    from android_env import ccache_path
    from native_media import build, dependencies


DEST = Path(__file__).resolve().parents[1] / "build/majiro"
CODECS = (
    "avi,asf,mpegps,mpegvideo,mp3",
    "mpegvideo,mpegaudio,vc1,mpeg4video,h264",
    (
        "cinepak,msvideo1,mpeg1video,mpeg2video,mpeg4,msmpeg4v3,h264,wmv1,wmv2,wmv3,vc1,"
        "wmav1,wmav2,wmapro,mp2,mp3,pcm_s16le,pcm_u8,adpcm_ms,adpcm_ima_wav"
    ),
)



def typeface(work, platform, jobs):
    import os
    import subprocess
    if __package__:
        from .system4.build_android import MSYS, NDK, SDK, SOURCES, digest, unpack
    else:
        from system4.build_android import MSYS, NDK, SDK, SOURCES, digest, unpack

    key = digest(Path(__file__).read_bytes() + SOURCES["freetype"]["sha256"].encode())
    folder = work / ("type-" + key[:12])
    cmake = SDK / "cmake/3.22.1/bin"
    target = folder / "build/libfreetype.a"
    if not target.is_file():
        folder.mkdir(parents=True, exist_ok=True)
        cache = DEST.parent / "system4-native/downloads"
        if (DEST / "freetype.tgz").exists() or not (cache / "freetype.tgz").exists():
            cache = DEST
        unpack(cache, folder, "freetype")
        options = {
            "CMAKE_BUILD_TYPE": "Release", "CMAKE_POSITION_INDEPENDENT_CODE": "ON",
            "BUILD_SHARED_LIBS": "OFF", "FT_DISABLE_ZLIB": "ON", "FT_DISABLE_PNG": "ON",
            "FT_DISABLE_BROTLI": "ON", "FT_DISABLE_HARFBUZZ": "ON", "FT_DISABLE_BZIP2": "ON",
        }
        paths = [str(cmake)]
        if platform == "android":
            options.update(CMAKE_TOOLCHAIN_FILE=(NDK / "build/cmake/android.toolchain.cmake").as_posix(),
                           ANDROID_ABI="arm64-v8a", ANDROID_PLATFORM="android-34",
                           ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES="ON")
        else:
            toolchain = MSYS.parents[1] / "mingw64/bin"
            paths.append(str(toolchain))
            options.update(CMAKE_C_COMPILER=(toolchain / "gcc.exe").as_posix(),
                           CMAKE_RC_COMPILER=(toolchain / "windres.exe").as_posix())
        if cache := ccache_path():
            launcher = Path(cache).as_posix()
            options["CMAKE_C_COMPILER_LAUNCHER"] = launcher
            options["CMAKE_CXX_COMPILER_LAUNCHER"] = launcher
        env = dict(os.environ, PATH=os.pathsep.join([*paths, os.environ["PATH"]]))
        with (folder / "compile.log").open("w") as log:
            for args in (["-S", "freetype", "-B", "build", "-G", "Ninja",
                          *(f"-D{k}={v}" for k, v in options.items())],
                         ["--build", "build", "--parallel", str(jobs)]):
                subprocess.run([cmake / "cmake.exe", *args], cwd=folder, env=env,
                               stdout=log, stderr=subprocess.STDOUT, check=True)
    return [Path(__file__).with_name("majiro_glyphs.cpp"), "-I", folder / "build/include",
            "-I", folder / "freetype/include", target], folder / "freetype/docs/FTL.TXT"


def stage(jobs, platform="android"):
    work = dependencies(platform, dest=DEST, codecs=CODECS, jobs=jobs)
    config = (work / "out-ffmpeg/config_components.h").read_text()
    for names, kind in zip(CODECS, ("DEMUXER", "PARSER", "DECODER"), strict=True):
        for name in names.split(","):
            if f"#define CONFIG_{name.upper()}_{kind} 1\n" not in config:
                raise RuntimeError(f"Missing FFmpeg {kind.lower()}: {name}")
    name = "libmajiro_media.so" if platform == "android" else "majiro_media.dll"
    notice = "license.txt" if platform == "android" else "license-win.txt"
    files, license_path = typeface(work, platform, jobs)
    result = build(platform, work, target=DEST / name, notice=DEST / notice,
                   builder=Path(__file__).name, extra=files)
    with (DEST / notice).open("ab") as stream:
        stream.write(b"\nPortions of this software are copyright (c) 2024 The FreeType Project "
                     b"(www.freetype.org). All rights reserved. FreeType 2.13.3.\n")
        stream.write(license_path.read_bytes())
    return result


if __name__ == "__main__":
    print(stage(6))
