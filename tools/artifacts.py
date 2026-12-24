"""Files shared by the demo and stable release archives."""

import hashlib
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


def file_sha256(path: Path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def checksums(files):
    return ''.join(f'{file_sha256(file)}  {file.name}\n' for file in files).encode('ascii')


def package_sdk(root: Path, output: Path, *, signing: bool):
    with ZipFile(output, 'w', ZIP_DEFLATED) as archive:
        if signing:
            for name in ('sdk/root.pub', 'tools/signing.py', 'tools/plugin_manifest.py'):
                archive.write(root / name, name)
        for header in sorted((root / 'sdk/include').rglob('*.h')):
            archive.write(header, header.relative_to(root).as_posix())
