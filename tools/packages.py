"""Build from this checkout, or verify signed GitHub assets against its manifests."""

import argparse
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import time
import urllib.request
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
HOST_REV = 'dfe3de9d51b32b0c34928ce21589f166e74f4642'
STORE = 'https://raw.githubusercontent.com/ProjectEio/OchanChan-Plugin/main/channel.json'


def build(host):
    """Stage a separate Android build without replacing the user's host source."""
    work = ROOT / 'build'
    work.mkdir(exist_ok=True)
    sdk = work / 'sdk.tar'
    subprocess.run(['git', '-C', host, 'archive', '-o', sdk, HOST_REV], check=True)
    stage = work / 'source'
    stage.mkdir()
    with tarfile.open(sdk) as archive:
        for item in archive:
            if item.name.split('/')[0] != 'plugins':
                archive.extract(item, stage, filter='data')
    shutil.copytree(ROOT / 'plugins', stage / 'plugins')
    subprocess.run([sys.executable, '-B', 'tools/build.py', '--plugin', 'all'], cwd=stage, check=True)
    return stage / 'build/plugins'


def verify_signed(sig, path, certificate, root, revoked):
    blob = path.read_bytes()
    info = sig.unpack(blob, root, revoked)
    offset = 12 + struct.unpack_from('<I', blob, 8)[0]
    if info['id'] != path.stem or json.loads(blob[12:offset])['certificate'] != certificate:
        raise ValueError(f'{path.name}: unexpected signer or plugin ID')
    with ZipFile(io.BytesIO(blob[offset:])) as archive:
        manifest = archive.read('ocha.ini').decode('utf-8-sig').replace('\r\n', '\n')
    source = ROOT / 'plugins' / path.stem / 'ocha.ini'
    if manifest != source.read_text(encoding='utf-8-sig'):
        raise ValueError(f'{path.name}: packaged manifest differs from source')


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('output', type=Path, help='Destination, or assets to verify')
    cli.add_argument('--host', type=Path, default=ROOT / 'host')
    cli.add_argument('--channel', type=Path, help='Local copy of current channel.json')
    source = cli.add_mutually_exclusive_group()
    source.add_argument('--build', action='store_true', help='Compile, sign, then verify locally')
    source.add_argument('--sign', type=Path, help='Sign prebuilt ZIPs from a local build')
    args = cli.parse_args()
    host = args.host.resolve()
    head = subprocess.check_output(['git', '-C', host, 'rev-parse', 'HEAD'], text=True).strip()
    if head != HOST_REV:
        cli.error('Use the pinned host checkout described in README.md')
    sys.path.insert(0, str(host / 'tools'))
    import signing as sig

    anchor = (host / 'sdk/root.pub').read_text().strip()
    certificate = json.loads((ROOT / 'official.cert').read_bytes())
    cert = sig.verify('certificate', certificate, anchor)
    if args.channel:
        raw = args.channel.read_bytes()
    else:
        with urllib.request.urlopen(STORE, timeout=30) as response:
            raw = response.read(2 << 20)
    policy = sig.verify('channel', json.loads(raw), anchor)
    if not policy['issued'] <= time.time() < policy['expires'] or cert['serial'] in policy['revoked']:
        raise ValueError('Stale channel or revoked certificate')

    ids = sorted(p.parent.name for p in (ROOT / 'plugins').glob('*/ocha.ini'))
    if not ids or not set(ids).issubset(cert['ids']):
        raise ValueError('Check certificate scope')
    packages = build(host) if args.build else args.sign
    if packages:
        key = sig.private(Path(os.environ['OCHA_SIGNING_DIR']) / 'official.key')
        args.output.mkdir(parents=True)
        for name in ids:
            blob = sig.pack((packages / (name + '.zip')).read_bytes(), key, certificate, anchor)
            (args.output / (name + '.ocha')).write_bytes(blob)
    assets = sorted(args.output.glob('*.ocha'))
    if [p.stem for p in assets] != ids:
        raise ValueError('Missing or extra packages')
    for asset in assets:
        verify_signed(sig, asset, certificate, anchor, policy['revoked'])
    print(f'Verified {len(assets)} signed packages against source and revocation list')


if __name__ == '__main__':
    main()
