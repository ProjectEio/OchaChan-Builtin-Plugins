"""Stage the official Godot Android library for self-contained game packs."""
import hashlib
import io
import urllib.request
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

if __package__:
    from .system4_runtime import put
else:
    from system4_runtime import put

OUT = Path(__file__).resolve().parents[1] / "build/godot"
CACHE = OUT.parent / "native-ports/godot"
VERSION = "4.5.1.stable"
REPO = "https://repo.maven.apache.org/maven2/org/godotengine/godot"
SOURCE = "https://raw.githubusercontent.com/godotengine/godot/4.5.1-stable"


def fetch(name, url, digest):
    path = CACHE / name
    if path.is_file():
        data = path.read_bytes()
    else:
        with urllib.request.urlopen(url, timeout=180) as response:
            data = response.read(120 << 20)
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected contents: {name}")
    put(path, data)
    return data


def stage():
    data = fetch("godot.aar", f"{REPO}/{VERSION}/godot-{VERSION}.aar",
                 "84b292c05930ceb601b691b606d350f8ddd041783b514246e95e47ee6efabab6")
    # The app already packages one shared C++ runtime from the pinned NDK.
    # Keep the library classes, resources, manifest and ARM64 engine.
    result = io.BytesIO()
    with ZipFile(io.BytesIO(data)) as src, ZipFile(result, "w", ZIP_DEFLATED) as dest:
        for member in src.infolist():
            if member.filename.startswith("jni/") and member.filename != "jni/arm64-v8a/libgodot_android.so":
                continue
            dest.writestr(member, src.read(member))
    put(OUT / "godot.aar", result.getvalue())
    for name, sha in [
        ("LICENSE.txt", "b0435e3b3e4e55238f05f4b306f30524a1b2e20147810d436eaa554fa6855c80"),
        ("COPYRIGHT.txt", "2039020f520ebd55592070ede2ef38dfbc28a6550140008da004143872789e5d"),
    ]:
        put(OUT / "assets/licenses" / ("godot-" + name), fetch(name, SOURCE + "/" + name, sha))


if __name__ == "__main__":
    stage()
