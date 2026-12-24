"""Shared Windows Android build paths. Importing this module requires no installed SDK."""

import os
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def ccache_path():
    if os.getenv("OCHA_NO_CCACHE") == "1":
        return None
    return shutil.which("ccache")


def wrap_compiler(compiler):
    cache = ccache_path()
    return (cache, compiler) if cache else (compiler,)


def android_sdk():
    configured = os.getenv("ANDROID_HOME")
    if configured:
        return Path(configured)
    properties = ROOT / "android/local.properties"
    if properties.is_file():
        for line in properties.read_text(encoding="utf-8-sig").splitlines():
            key, _, value = line.partition("=")
            if key.strip() == "sdk.dir" and value.strip():
                return Path(value.strip().replace("\\\\", "\\").replace("\\:", ":"))
    return None


SDK = android_sdk()
NDK = Path(ndk) if (ndk := os.getenv("ANDROID_NDK_HOME")) else SDK and SDK / "ndk/28.2.13676358"
LLVM = NDK and NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin"
