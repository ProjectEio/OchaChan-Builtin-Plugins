"""Prepare a private Android test host. Never stage Unity in a distributable plugin."""

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/pvzfusion/fex'

sys.path.insert(0, str(ROOT / "tools"))
from pvzfusion_android import read_player  # noqa: E402


def build_host(installer):
    # Use the production Ocha host and native libraries, with a disposable
    # Flutter entry point and Java test channel. Keep the production APK intact.
    BUILD.mkdir(parents=True, exist_ok=True)
    # Keep Windows Gradle transform paths below the legacy path length limit.
    with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='fu-') as tmp:
        host = Path(tmp)
        skip = shutil.ignore_patterns('.gradle', '.git', '.dart_tool', 'build', '.kotlin', 'key.properties')
        for part in ('lib', 'assets', 'third_party/file_selector_android', 'android', 'build/host_libs'):
            shutil.copytree(ROOT / part, host / part, ignore=skip)
        for part in (
            'pubspec.yaml',
            'pubspec.lock',
            'tools/android_players.py',
            'build/debug.p12',
            'tests/pvzfusion_device.dart',
        ):
            (host / part).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / part, host / part)
        android = host / 'android/app'
        for name, data in read_player(installer):
            if name == "unity default resources":
                continue
            where = (
                android / 'unity-player.jar'
                if name == 'classes.jar'
                else host / 'build/host_libs/arm64-v8a' / name
            )
            where.write_bytes(data)
        java = android / 'src/main/java'
        package = java / 'com/unity3d/player'
        package.mkdir(parents=True)
        shutil.copy2(ROOT / 'tests/android/FusionUnityProbe.java', package)
        for path, anchor, insert in [
            (
                java / 'dev/ocha/MainActivity.java',
                'super.configureFlutterEngine(engine);',
                'com.unity3d.player.FusionUnityProbe.register(this, engine);',
            ),
            (android / 'build.gradle.kts', 'dependencies {', 'implementation(files("unity-player.jar"))'),
        ]:
            source = path.read_text(encoding='utf8')
            if source.count(anchor) != 1:
                raise ValueError(f'Host test anchor changed in {path}')
            path.write_text(source.replace(anchor, anchor + '\n        ' + insert), encoding='utf8')
        flutter = shutil.which('flutter')
        if not flutter:
            raise FileNotFoundError('Flutter SDK not found')
        subprocess.run([flutter, 'pub', 'get', '--offline'], cwd=host, check=True)
        subprocess.run(
            [
                flutter,
                'build',
                'apk',
                '--debug',
                '--no-pub',
                '--target-platform',
                'android-arm64',
                '--dart-define=PVZFUSION_TEST_FEX=true',
                '--dart-define=PVZFUSION_TEST_UNITY=true',
                '-t',
                'tests/pvzfusion_device.dart',
            ],
            cwd=host,
            check=True,
        )
        output = BUILD / 'ocha-local-test.apk'
        shutil.copyfile(host / 'build/app/outputs/flutter-apk/app-debug.apk', output)
        print(output)
        subprocess.run([flutter, 'clean'], cwd=host, check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('installer', type=Path)
    build_host(parser.parse_args().installer)
