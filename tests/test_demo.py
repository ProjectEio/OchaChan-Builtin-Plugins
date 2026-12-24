import hashlib
import subprocess
import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from tools import artifacts, demo


class DemoTest(unittest.TestCase):
    def test_release_sdk_runs_outside_the_checkout(self):
        with TemporaryDirectory() as temp:
            output = Path(temp) / 'sdk.zip'
            artifacts.package_sdk(demo.ROOT, output, signing=True)
            with ZipFile(output) as sdk:
                self.assertIn('sdk/include/ocha.h', sdk.namelist())
                self.assertIn('sdk/root.pub', sdk.namelist())
                sdk.extractall(temp)
            subprocess.run([sys.executable, '-B', 'tools/signing.py', '--help'],
                           cwd=temp, check=True, stdout=subprocess.DEVNULL)

    def test_release_contents_and_checksums(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            files = (
                'dist/Ocha.apk', 'dist/engines/ink.zip', 'dist/engines/obsolete.zip',
                'dist/engines/plugins.csv', 'dist/engines/remaining.csv',
                'sdk/include/ocha.h', 'sdk/include/ocha/abi.h',
                'sdk/include/local.tmp', 'build/debug.p12',
            )
            for name in files:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(name.encode())
            demo.collect(root, ['ink'])
            output = root / 'dist/demo'
            with ZipFile(output / 'sdk.zip') as sdk:
                self.assertEqual(set(sdk.namelist()), {
                    'sdk/include/ocha.h', 'sdk/include/ocha/abi.h',
                })
            with ZipFile(output / 'plugins.zip') as bundle:
                names = ['ink.zip', 'plugins.csv', 'remaining.csv']
                self.assertEqual(set(bundle.namelist()), {*names, 'SHA256SUMS.txt'})
                self.assertEqual(bundle.read('SHA256SUMS.txt').decode(), ''.join(
                    f'{hashlib.sha256(bundle.read(name)).hexdigest()}  {name}\n' for name in names
                ))
            self.assertEqual((output / 'SHA256SUMS.txt').read_text(), ''.join(
                f'{hashlib.sha256((output / name).read_bytes()).hexdigest()}  {name}\n'
                for name in ('Ocha.apk', 'sdk.zip', 'plugins.zip')
            ))
            with self.assertRaises(FileNotFoundError):
                demo.collect(root, ['missing'])
