"""Install an isolated permission-free test application, then remove only this test run."""
import argparse
import os
import subprocess
import tempfile
import time
import uuid
import zipfile
from pathlib import Path

from android_scenarios import SDK
from public_games import BASE, BUILD, public_cases


def test(work, serial, offline):
    tools = SDK / 'build-tools/35.0.0'
    android = SDK / 'platforms/android-35/android.jar'
    java = Path(os.environ['JAVA_HOME']) / 'bin'
    adb = [SDK / 'platform-tools/adb.exe', '-s', serial]
    package = 'dev.ocha.test' + uuid.uuid4().hex[:10]
    activity = 'dev.ocha.WebSmoke'

    def run(*args):
        print(Path(args[0]).stem, flush=True)
        subprocess.run(args, cwd=work, check=True)

    rows = public_cases(work, offline)
    sample = work / 'g-0/data'
    sample.mkdir(parents=True)
    (sample / 'check.js').write_text(
        "fetch('payload.json').then(r=>r.json()).then(data=>{"
        "localStorage.n=String(Number(localStorage.n||0)+data.step);window.check=Number(localStorage.n)})")
    (sample / 'payload.json').write_text('{"step": 1}')
    (sample / 'index.html').write_text('<script src="check.js"></script>')
    rows = [('g-0', 'storage', 'index.html')] + [
        row for row in rows if row[1] in ('twine', 'bitsy', 'monogatari', 'ink') and row[2].endswith('.html')]
    assets = work / 'assets'
    assets.mkdir()
    for name, _engine, _entry in rows:
        data = work / name / 'data'
        with zipfile.ZipFile(assets / (name + '.zip'), 'w', zipfile.ZIP_STORED) as z:
            for file in data.rglob('*'):
                if file.is_file():
                    z.write(file, file.relative_to(data).as_posix())
    (assets / 'entries').write_text(''.join('\t'.join(row) + '\n' for row in rows), encoding='utf8')
    (work / 'AndroidManifest.xml').write_text(f"""<manifest xmlns:android="http://schemas.android.com/apk/res/android"
      package="{package}"><uses-sdk android:minSdkVersion="34" android:targetSdkVersion="35"/>
      <application android:debuggable="true" android:testOnly="true" android:allowBackup="false">
      <activity android:name="{activity}" android:exported="true" android:screenOrientation="landscape"/>
      </application></manifest>""")
    run(tools / 'aapt2.exe', 'link', '-I', android, '--manifest', 'AndroidManifest.xml',
        '-A', assets, '-0', 'zip', '-o', 'unsigned.apk')
    run(java / 'javac.exe', '--release', '17', '-encoding', 'UTF-8', '-cp', android, '-d', 'classes',
        BASE / 'android/app/src/main/java/dev/ocha/GameFiles.java',
        BASE / 'android/app/src/main/java/dev/ocha/WebFile.java',
        BASE / 'android/app/src/main/java/dev/ocha/LocalGameBrowser.java', BASE / 'tests/android/WebSmoke.java')
    run(java / 'jar.exe', 'cf', 'classes.jar', '-C', 'classes', '.')
    run(java / 'java.exe', '-cp', tools / 'lib/d8.jar', 'com.android.tools.r8.D8', '--lib', android,
        '--min-api', '34', '--output', work, 'classes.jar')
    with zipfile.ZipFile(work / 'unsigned.apk', 'a') as out:
        out.write(work / 'classes.dex', 'classes.dex')
    run(java / 'java.exe', '-jar', tools / 'lib/apksigner.jar', 'sign', '--ks', BUILD / 'debug.p12',
        '--ks-pass', 'pass:android', '--ks-key-alias', 'debug', 'unsigned.apk')
    run(*adb, 'install', '-t', 'unsigned.apk')
    try:
        run(*adb, 'shell', 'am', 'start', '-W', '-n', package + '/' + activity)
        last = ''
        for _ in range(145):
            time.sleep(1)
            result = subprocess.run([*adb, 'shell', 'run-as', package, 'cat', 'files/checks'],
                                    check=False, capture_output=True, encoding='utf8')
            if result.returncode:
                continue
            log = result.stdout
            if log != last:
                print(log[len(last):], end='', flush=True)
                last = log
            if 'DONE' in log:
                if log.count('PASS') != len(rows) or 'ERROR' in log or 'FAIL' in log:
                    raise RuntimeError('Web game check failed')
                return
        raise TimeoutError('No final result')
    finally:
        run(*adb, 'uninstall', package)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--serial', required=True)
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        test(Path(tmp), args.serial, args.offline)
