"""Opt-in external scenario regression. Pinned scenario files run inside their respective plugins.

Run with python -B tests/reference_scenarios.py [--offline] [--serial DEVICE].
The downloaded sources and temporary scenes are not included in plugin ZIPs.
"""
import argparse
import hashlib
import json
import re
import shutil
import struct
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

from public_games import BUILD, check, check_android, prepare

# Pin both the repository revision and the exact file. The negative cases
# deliberately contain geometry and entity types outside the supported subset.
SAMPLES = {
    "chess": ("Goinza/SRPG-Chess",
        "3cb62e162e1ab5b5e5d48024794dba893d221b1b", "SRPG Chess.srpgs",
        "b83584d8a9d451763e951395f3ff8b59e15f4aa3e351a563b898f21e13b03096"),
    "Script/singleton/singleton-wrapper.js": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Script/singleton/singleton-wrapper.js",
        "567d71ec4d11e41b83098aa0463be28552ae38f58cde4a0868b1bf547d3341f3"),
    "Project1.srpgs": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Project1.srpgs",
        "b3a76cdef124dc91fa9c6e552d15805a5da684dbfeb8536da16e90b54242a3d7"),
    "Script/executive/executive-scriptcall.js": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Script/executive/executive-scriptcall.js",
        "5cfe054dcb5141fffa696b4280f28ebc4f622cb7a6bc215a3b5e8763aa11f8e3"),
    "Script/singleton/singleton-inputcontrol.js": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Script/singleton/singleton-inputcontrol.js",
        "b3a6cef75eaabe8f99c913563183abf192788798c6149c5f1f2585c71bdc4989"),
    "Script/singleton/singleton-rendercontrol.js": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Script/singleton/singleton-rendercontrol.js",
        "2c1158ee045c05169786d74bfb7b2f7d5652f8d2d5979ffbc164a4ee29078e69"),
    "Script/constants/constants-enumeratedtype.js": ("piketrcechillas/Scripts-for-SPRG-Studios",
        "4d052d8f36a8ec1454b87f0c781a7b99267091c0", "Minesweeper/Project1/Script/constants/constants-enumeratedtype.js",
        "a23f1f2431bff2a4b1b7e4935dd9899ce831ec9efa391a87d12493fc043a0c64"),
    "glib": ("ilynthn/MeguLit", "e06e61f9dc45058ce680cd7c38a86b837685e413",
             "validation/engine-s2-tanuki-name.test.cjs",
             "6746b987f6acd00307b9bbc1d383615a0c85cfc0e7ec93d314594fae03d5a81a"),
    "circus": ("xmoezzz/CrySirror", "b234056f3b9777c3437fcf8754c36b6d9270124f",
               "crates/crysirror-circus/src/dc1_story.rs",
               "fef59e5cf2aae7ad41741b99981d75a2d158001fa41b16a8956003747833268b"),
    "stack": ("starbutterfly65/DaysVita", "fbfc2accc4341b61fdb42e2e0a16a3471e8ad350",
              "crates/days-script/src/lib.rs",
              "ae5cc3f1d06da160cd3a6b94ad6358dd925a4d6a83ac098ffc86fb4a79476e04"),
    "cryengine": ("M1rceaDogaru/cryengine-flowgraph-vis", "c2974ec82ffb4b0fd9f70695be56af754af13ba5",
                  "mission_mission0.xml",
                  "3d588bf60cb53ce330a36a3bf793a372de0a038b954b6db9476eb73de2658b48"),
    "source": ("pySourceSDK/ValveBSP", "a4efe978a5605964662d9b77df77fdb3bd9e576d",
               "tests/data/testmap.bsp",
               "8a2a4349dc47a56830775eaceba22dd5376b9e98e55b21501645517fdae79518"),
}


def sample(key, offline):
    repo, rev, path, digest = SAMPLES[key]
    dest = BUILD / "reference-data" / digest
    if dest.is_file():
        data = dest.read_bytes()
    elif not offline:
        url = f"https://raw.githubusercontent.com/{repo}/{rev}/{urllib.parse.quote(path)}"
        with urllib.request.urlopen(url, timeout=60) as response:
            data = response.read(16 << 20)
    else:
        raise FileNotFoundError(dest)
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Unexpected contents for " + path)
    if not dest.is_file():
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    return data


def advtxt(data):
    # Reconstruct the upstream program() test from its record declarations.
    block = data.decode().split("fn program() -> Arc<Program> {", 1)[1].split("Arc::new", 1)[0]
    records = re.findall(r'record\((\d+), &(?:text\("([^"]*)"\)|\[\])\)', block)
    if [int(k) for k, _ in records] != [26, 0, 4, 115]:
        raise ValueError("unexpected ADV_TXT records")
    result = bytearray(b"#ADV_TXT\0\0\0\0\n\r")
    for opcode, value in records:
        result.append(int(opcode))
        if value:
            raw = value.encode("cp932")
            if len(raw) % 2:
                raise ValueError("expected pairs of code units")
            for i in range(0, len(raw), 2):
                result.extend((raw[i+1], raw[i]))
            result.append(0)
        result.extend(b"\n\r")
    return bytes(result), records[1][1]


def ors(data):
    # Read the literal, including tabs, the semicolon and the Next timecode.
    block = data.decode().split("fn semicolon_inside_dialogue_is_literal()", 1)[1]
    literal = re.search(r'"\[PrintText\]=[^"]+"', block)[0]
    script = json.loads(re.sub(r'\\\r?\n\s*', '', literal))
    return script.encode(), script.split("\t")[2]


def glib(data):
    # Rebuild the upstream test's typed GMS table directly from its rows.
    # Both speakers say the same line. The second frame must change speaker.
    raw = data.decode().split("const names=table(", 1)[1].split(");", 1)[0]
    rows = json.loads(raw.replace("'", '"'))
    if len(rows) != 3 or rows[0] != ["%name", "%text"] or rows[1][1] != rows[2][1]:
        raise ValueError("unexpected BCS table")

    def literals(buf):
        return b"".join(b"\xff" + buf[i:i+8] for i in range(0, len(buf), 8))

    descriptors, cells, pool = bytearray(), bytearray(), bytearray()
    for row in rows:
        descriptors += struct.pack("<II", len(row), len(cells) // 8)
        for field in row:
            cells += struct.pack("<II", 3, len(pool))
            pool += field.encode("cp932") + b"\0"
    group = b"GMS" + bytes(7) + struct.pack("<I", len(pool)) + bytes(2)
    group += literals(bytes(255 - b for b in pool))
    table = descriptors + cells + group
    header = struct.pack("<4s5I", b"BCS\0", len(table), len(rows), 0, len(cells) // 8, len(group))
    return header + literals(table), rows[1][0] + "\n" + rows[2][0]


# Opt-in full startup gate. Keep original plugins and version backups intact.
# Hash the relative paths as well as the contents so a missing script cannot
# turn an unsupported public game into a passing minimal title.
PROJECTS = {
    "Minesweeper": "3022d41ad3a59b19d41a13e8a8f19ccd27b5c9700d7deb252304393d7e1ac362",
    "Reversi": "6483aa9b7ec0f38e184551845f5299114d3e590e3983dc88c5f168dda2ddb2b6",
}


def stage_projects(checkout, root, rows):
    for name, expected in PROJECTS.items():
        source = checkout / name / "Project1"
        dest = root / name / "data" / "Book"
        digest = hashlib.sha256()
        files = (p for p in source.rglob("*")
                 if p.is_file() and p.suffix.lower() in (".js", ".ini", ".srpgs", ".png", ".jpg", ".jpeg", ".bmp", ".txt"))
        for path in sorted(files, key=lambda p: p.relative_to(source).as_posix()):
            rel = path.relative_to(source)
            data = path.read_bytes()
            digest.update(rel.as_posix().encode() + b"\0")
            digest.update(hashlib.sha256(data).digest())
            (dest / rel).parent.mkdir(parents=True, exist_ok=True)
            (dest / rel).write_bytes(data)
        if digest.hexdigest() != expected:
            raise ValueError(f"{name} requires Scripts-for-SPRG-Studios at 4d052d8f36a8")
        rows.append((name, "srpgstudio", "Project1.srpgs"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--srpg-projects", type=Path, metavar="CHECKOUT",
                        help="exercise map input in the original Minesweeper and Reversi projects")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD, prefix="refs-") as folder:
        root = Path(folder)
        rows = []

        def stage(case, key, filename, data, expected=None):
            dst = root / case / "data" / "Book" / filename
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            if expected:
                (root / case / "expected.txt").write_bytes(expected.encode())
            rows.append((case, key if expected else "-", filename))

        stage("advtxt-reference", "circus", "scene.mes", *advtxt(sample("circus", args.offline)))
        stage("ors-reference", "stack", "scene.ors", *ors(sample("stack", args.offline)))
        stage("bcs-reference", "glib", "a.bcs", *glib(sample("glib", args.offline)))
        stage("vbsp-complex", "source", "testmap.bsp", sample("source", args.offline))
        stage("mission-complex", "cryengine", "mission_mission0.xml", sample("cryengine", args.offline))
        # Keep the upstream project, dispatcher, constants, input, and text renderer intact.
        # A standalone test scene supplies just the managers for the title cycle.
        stage("srpg-reference", "srpgstudio", "Project1.srpgs",
              sample("Project1.srpgs", args.offline), "Turn 1 / 99999 / 3")
        book = root / "srpg-reference/data/Book"
        for path in SAMPLES:
            if path.startswith("Script/"):
                dest = book / path
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(sample(path, args.offline))
        (book / "Plugin").mkdir()
        (book / "Plugin/cycle.js").write_text("""
            var MouseType = {LEFT: 1};
            var MouseControl = {moveAutoMouse: function() {}};
            SetupControl.setup = function() {
                DataConfig.initSingleton();
                if (DataConfig._criticalFactor !== 300 || DataConfig._effectiveFactor !== 200 ||
                    DataConfig._supportRange !== 3 || !DataConfig.isMapEdgePassable() ||
                    DataConfig._maxParameterArray[0] !== 60 ||
                    root.getConfigInfo().getGameTitle() !== "Sample SRPG") throw Error("bad config");
                SceneManager.turn = 0;
            };
            var MapLayer = {drawMapLayer: function() { root.getGraphicsManager().fill(0); }};
            var SceneManager = {
                enterSceneManagerCycle: function(scene) {
                    return scene === SceneType.TITLE && EnterResult.OK;
                },
                moveSceneManagerCycle: function() {
                    if (InputControl.isSelectAction()) this.turn++;
                    return MoveResult.CONTINUE;
                },
                drawSceneManagerCycle: function() {
                    var line = "Turn " + this.turn + " / " + DataConfig._maxValueArray[0] +
                               " / " + root.getConfigInfo().getResolutionIndex();
                    TextRenderer.drawText(5, 5, line, -1, 0xffffff, null);
                }
            };
        """, encoding="utf8")
        stage("srpg-chess-reference", "srpgstudio", "SRPG Chess.srpgs",
              sample("chess", args.offline), "Turn 1 / 999999 / 0")
        for subdir in ("Script", "Plugin"):
            shutil.copytree(book / subdir, root / "srpg-chess-reference/data/Book" / subdir)
        if args.srpg_projects:
            stage_projects(args.srpg_projects, root, rows)
        prepare(root, rows)
        if args.serial:
            check_android(root, args.serial)
        else:
            check(root)


if __name__ == "__main__":
    main()
