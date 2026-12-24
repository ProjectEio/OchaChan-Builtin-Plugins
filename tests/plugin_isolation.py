"""Prove a single ARM64 plugin can build with every sibling engine removed."""
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.android_env import ROOT, SDK
from tools.engine_pack import manifest_fields, platform_builder, recipe, verify_entries
from tools.plugin_manifest import is_arm64_module


def build_one(key):
    with tempfile.TemporaryDirectory(prefix="ocha-single-") as path:
        work = Path(path)
        (work / "tools").mkdir()
        for name in ("android_env.py", "build.py", "engine_pack.py", "charsets.py", "plugin_manifest.py"):
            shutil.copyfile(ROOT / "tools" / name, work / "tools" / name)
        if builder := platform_builder(key, android=True):
            script = Path("tools") / (builder + ".py")
            shutil.copyfile(ROOT / script, work / script)
            for filename in recipe(key).get("builder_files", []):
                file = Path(filename)
                if file.is_absolute() or ".." in file.parts:
                    raise ValueError(f"Invalid tool source {filename}")
                target = work / "tools" / file
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / "tools" / file, target)
            for pattern in recipe(key).get("cache", []):
                for archive in (ROOT / "build" / key).glob(pattern):
                    target = work / archive.relative_to(ROOT)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(archive, target)
        for folder in ("sdk/include", "plugins/shared", "plugins/" + key, "third_party/lzma"):
            shutil.copytree(ROOT / folder, work / folder)
        for name in recipe(key).get("sources", []):
            if name not in ("lua54", "stb", "pl_mpeg", "minimp3"):
                raise ValueError(f"Unknown dependency {name}")
            shutil.copytree(ROOT / "third_party" / name, work / "third_party" / name)
        vorbis = Path("third_party/vorbis/stb_vorbis.c")
        (work / vorbis.parent).mkdir(parents=True)
        shutil.copyfile(ROOT / vorbis, work / vorbis)
        plugin = work / "plugins" / key
        originals = {p: p.read_bytes() for p in plugin.rglob("*") if p.is_file()}
        cmd = [sys.executable, "-B", "tools/build.py", "--plugin", key]
        subprocess.run(cmd, cwd=work, env={**os.environ, "ANDROID_HOME": str(SDK)},
                       check=True, stdout=subprocess.DEVNULL)
        if originals != {p: p.read_bytes() for p in plugin.rglob("*") if p.is_file()}:
            raise ValueError(f"{key} build modified plugin sources")
        folder = work / "dist/engines"
        if list(folder.glob("*.zip")) != [folder / (key + ".zip")]:
            raise ValueError(f"{key} did not produce exactly one ZIP")
        with ZipFile(folder / (key + ".zip")) as z:
            verify_entries(key, z)
            fields = manifest_fields(key, z.read("ocha.ini").decode("utf-8-sig"))
            with z.open(fields["entry"]) as binary:
                if not is_arm64_module(binary.read(20)):
                    raise ValueError(f"Invalid ARM64 ELF for {key}")
        print(f"PASS isolated {key}", flush=True)


if __name__ == "__main__":
    available = {f.parent.name for f in (ROOT / "plugins").glob("*/ocha.ini")}
    keys = sys.argv[1:] or sorted(available)
    if not keys or set(keys) - available:
        raise SystemExit("Specify a plugin ID with a manifest under plugins/<id>/")
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(build_one, keys))
    print(f"PASS {len(keys)} isolated Android builds")
