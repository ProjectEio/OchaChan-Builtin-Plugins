"""Test System 1–3.x import and optionally run the APK's VMs on Android with dummy SDL drivers."""
import argparse
import hashlib
import re
import subprocess
import tempfile
import urllib.request
from pathlib import Path

from android_scenarios import BUILD, device, windows_check

CACHE = BUILD / "system3-tests"
SDL = BUILD / "system4/java/org/libsdl/app"
# AliceHub backported this change after 1.8.0. The 1.8.0 scenarios still expect
# division by zero to produce 0 instead of the original engine's 65535.
LEGACY = "kichikuou/system3-sdl2/ede04391cbf036d9602d4dcab60c587fec31808e/test/scenario/"
MODERN = "TomorrowX6/AliceHub/e42737695ce818ec5787e55a52dd5aba42164556/xsystem35/test/"
SAMPLES = {
    "system1/ADISK.DAT": "22e0f081b68e981aa723ab7625c74fdbfcc683d2b2d642df0f38fca54331d991",
    "system2/ADISK.DAT": "d2cd63499ebf6b0134d4e7380eddc12f3ceb8de9ad1f98caadab16d3e561d26f",
    "system3/ADISK.DAT": "e2c107ac02cac4db4e2c864202e461ee260026beea725dd4b50340b2a4c6c561",
    "gakuen_king/ADISK.DAT": "f521ec219b231db8ca32768d913fa43099cad2fbd294b3b57b7fe52bf54753b1",
    "gakuen_king/AMAP.DAT": "f8a9fa823143737618f5e6f4bac5256bde82e6ade8f1667864b65b9b51a69f03",
    "system39/testSA.ALD": "120193eabc3b0aba0b8951c2d51ec2cedf705e09717eb1d34df5314684f8e384",
    "system39/System39.ain": "175be28b3c11eec4808c430a8fcb21f080f872d63b3a52ec25f809580c87a651",
}


def sample(key, offline):
    dest = CACHE / key
    if not dest.exists() and not offline:
        ref = MODERN + dest.name if key.startswith("system39/") else LEGACY + key
        with urllib.request.urlopen("https://raw.githubusercontent.com/" + ref, timeout=40) as response:
            data = response.read(1 << 20)
    else:
        data = dest.read_bytes()
    if hashlib.sha256(data).hexdigest() != SAMPLES[key]:
        raise ValueError("Unexpected upstream scenario " + key)
    if not dest.exists():
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    return data


def prepare(folder, offline):
    def add(case, name, data):
        path = folder / case / "data/nested" / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(data)
        (folder / case / "title.txt").write_text(case, encoding="utf8")
        with (folder / case / "index.tsv").open("a", encoding="utf8", newline="\n") as out:
            out.write(f"{len(data)}\tnested/{name}\n")

    data = {k: sample(k, offline) for k in SAMPLES}
    for key, content in data.items():
        add(*key.split("/"), content)
    scene = data["system39/testSA.ALD"]
    disk = data["system3/ADISK.DAT"]
    add("translated", "testsa_CHS.ald", scene)
    add("mixed", "invalidSA.ALD", bytes(len(scene)))
    add("mixed", "testSA.ALD", scene)
    add("broken", "ADISK.DAT", b"\x03\x00\x01\x00" + disk[4:])
    add("link", "ADISK.DAT", disk[:257] + b"\xff" + disk[258:])
    add("image", "testGA.ALD", scene)
    add("short", "testSA.ALD", scene[:-32])
    add("notcode", "testSA.ALD", scene.replace(b"S380", b"JUNK"))
    add("resources", "ADISK.ALD", b"x")
    add("resources", "AGAME.ALD", b"x")


def android_check(tmp, folder, serial):
    # Test-only SDL binding. Register the standard callback but don't enumerate
    # hardware or access preferences in a headless process with no Activity.
    hid = tmp / "HIDDeviceManager.java"
    source = (SDL / hid.name).read_text(encoding="utf8")
    for marker, code in [("        HIDDeviceRegisterCallback();", "if (context == null) return;"),
                         ("boolean initialize(boolean usb, boolean bluetooth) {",
                          "if (mContext == null) return false;")]:
        if source.count(marker) != 1:
            raise RuntimeError("Update SDL headless fixture for new Java bindings")
        source = source.replace(marker, marker + "\n        " + code)
    hid.write_text(source, encoding="utf8")
    sources = ["tests/android/AliceScenario.java", "plugins/system4/android/java/dev/ocha/AliceRuntime.java",
               hid, *(f for f in SDL.glob("*.java") if f.name != hid.name)]
    libraries = ("libsystem3.so", "libxsystem35.so", "libSDL2.so")
    with device(tmp, folder, serial, "system3", sources, libraries, ["fonts/MTLc3m.ttf"]) as (adb, work):
        for case in ("system1", "system2", "system3", "gakuen_king", "system39"):
            result = subprocess.run([*adb, "shell", (f"cd {work} && CLASSPATH={work}/runner.jar "
                                     f"LD_LIBRARY_PATH={work} HOME={work} timeout 20 app_process "
                                     f"{work} dev.ocha.AliceScenario {work} {case}")],
                                    check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
            output = result.stdout.decode("utf8", "replace")
            print(case, output.strip(), flush=True)
            if (result.returncode or "[FAIL]" in output or not re.search(r"(?<!\d)0 tests failed", output)
                    or (case == "system39" and "261 tests passed" not in output)):
                raise RuntimeError("ARM64 scenario failed " + case)


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--offline", action="store_true")
    args.add_argument("--serial")
    opts = args.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as name:
        tmp = Path(name)
        folder = tmp / "games"
        prepare(folder, opts.offline)
        if opts.serial:
            android_check(tmp, folder, opts.serial)
        else:
            windows_check(tmp, folder, "system3")


if __name__ == "__main__":
    main()
