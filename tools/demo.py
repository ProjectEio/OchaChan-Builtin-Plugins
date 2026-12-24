"""Collect only the verified Android demo outputs from tools/package.ps1."""

import shutil
from pathlib import Path
from zipfile import ZipFile

if __package__:
    from .artifacts import checksums, package_sdk
    from .engine_pack import ALL_ENGINES, ROOT
else:
    from artifacts import checksums, package_sdk
    from engine_pack import ALL_ENGINES, ROOT


def collect(root: Path, engines):
    dist = root / 'dist'
    folder = dist / 'engines'
    output = dist / 'demo'
    output.mkdir(parents=True, exist_ok=True)
    apk, sdk, plugins = (output / name for name in ('Ocha.apk', 'sdk.zip', 'plugins.zip'))
    shutil.copyfile(dist / apk.name, apk)
    package_sdk(root, sdk, signing=False)
    # Other ZIPs in dist/engines may belong to a previous checkout.
    files = [folder / (key + '.zip') for key in engines]
    files.extend((folder / 'plugins.csv', folder / 'remaining.csv'))
    with ZipFile(plugins, 'w') as archive:
        for file in files:
            archive.write(file, file.name)
        archive.writestr('SHA256SUMS.txt', checksums(files))
    (output / 'SHA256SUMS.txt').write_bytes(checksums([apk, sdk, plugins]))
    print(f'Collected demo with {len(engines)} engine packages in {output}')


if __name__ == '__main__':
    collect(ROOT, ALL_ENGINES)
