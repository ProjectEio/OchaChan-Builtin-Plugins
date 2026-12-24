"""Ocha v1 detached Ed25519 envelopes and .ocha containers. Requires cryptography>=41."""

import argparse
import base64
import hashlib
import io
import json
import re
import secrets
import struct
import time
from pathlib import Path
from zipfile import ZipFile

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey

if __package__:
    from .plugin_manifest import ABI, is_arm64_module, parse_manifest, valid_plugin_id
else:
    from plugin_manifest import ABI, is_arm64_module, parse_manifest, valid_plugin_id

MAGIC = b'OCHA\x01\r\n\x1a'
DAY = 86400


def encode(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(',', ':'), sort_keys=True).encode()


def b64(data):
    return base64.b64encode(data).decode('ascii')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def private(path):
    return Ed25519PrivateKey.from_private_bytes(path.read_bytes())


def public(key):
    return b64(key.public_key().public_bytes_raw())


def message(role, data):
    return b'OchaChan/v1/' + role.encode('ascii') + b'\0' + data


def seal(role, obj, key):
    data = encode(obj)
    return {'data': b64(data), 'signature': b64(key.sign(message(role, data)))}


def verify(role, envelope, key):
    data = base64.b64decode(envelope['data'], validate=True)
    verifier = Ed25519PublicKey.from_public_bytes(base64.b64decode(key, validate=True))
    verifier.verify(base64.b64decode(envelope['signature'], validate=True), message(role, data))
    return json.loads(data)


def issue(root, developer, name, ids, kinds, days):
    if not 1 <= days <= 1825 or not name.strip() or not ids or not kinds:
        raise ValueError('Developer name, scope and validity are required')
    Ed25519PublicKey.from_public_bytes(base64.b64decode(developer, validate=True))
    if not all(map(valid_plugin_id, ids)):
        raise ValueError('Invalid plugin ID')
    if not set(kinds) <= {'engine', 'plugin'} or developer == public(root):
        raise ValueError('Invalid scope or developer key')
    now = int(time.time())
    return seal('certificate', {
        'serial': secrets.token_hex(16), 'developer': name, 'key': developer,
        'ids': sorted(set(ids)), 'kinds': sorted(set(kinds)),
        'notBefore': now - 300, 'expires': now + days * DAY,
    }, root)


def manifest(data):
    if len(data) > 16384:
        raise ValueError('Plugin manifest too large')
    return parse_manifest(data.decode('utf-8-sig'))


def validate_entry(entry, seen):
    name = entry.filename
    if len(name.encode()) > 1024 or any(part in ('', '.', '..') for part in name.split('/')):
        raise ValueError(f'Invalid plugin path: {name}')
    if name.lower() in seen or re.search(r'[:\\\x00-\x1f]', name):
        raise ValueError(f'Invalid or duplicate file name: {name}')
    if entry.compress_type not in (0, 8) or entry.flag_bits & 1 or (entry.external_attr >> 16) & 0xf000 == 0xa000:
        raise ValueError(f'Invalid plugin entry: {name}')
    if name != 'ocha.ini' and not name.startswith('assets/') and not name.endswith('.so'):
        raise ValueError(f'Unsupported plugin file: {name}')
    seen.add(name.lower())


def describe(payload):
    if len(payload) > 40 << 20:
        raise ValueError('Plugin ZIP is too large')
    with ZipFile(io.BytesIO(payload)) as archive:
        entries = archive.infolist()
        if len(entries) > 512 or sum(e.file_size for e in entries) > 32 << 20:
            raise ValueError('Expanded plugin is too large')
        files = {}
        seen = set()
        for entry in entries:
            if entry.is_dir():
                continue
            validate_entry(entry, seen)
            files[entry.filename] = digest(archive.read(entry))
        fields = manifest(archive.read('ocha.ini'))
        with archive.open(fields['entry']) as binary:
            if not is_arm64_module(binary.read(20)):
                raise ValueError('Expected Android ARM64 shared object')
    return {
        'id': fields['id'], 'kind': fields['kind'], 'version': fields['version'], 'abi': ABI,
        'size': len(payload), 'sha256': digest(payload), 'files': files,
    }


def authorize(cert, info, revoked):
    if not cert['notBefore'] <= time.time() < cert['expires'] or cert['serial'] in revoked:
        raise ValueError('Expired or revoked certificate')
    if info['id'] not in cert['ids'] or info['kind'] not in cert['kinds']:
        raise ValueError('Plugin is outside certificate scope')


def sign_zip(payload, key, certificate, anchor):
    cert = verify('certificate', certificate, anchor)
    if public(key) != cert['key']:
        raise ValueError('Certificate does not match private key')
    info = describe(payload)
    authorize(cert, info, set())
    info['serial'] = cert['serial']
    return encode({'certificate': certificate, 'package': seal('package', info, key)})


def container(header, payload):
    if len(header) > 256 << 10:
        raise ValueError('Header is too large')
    return MAGIC + struct.pack('<I', len(header)) + header + payload


def pack(payload, key, certificate, anchor):
    return container(sign_zip(payload, key, certificate, anchor), payload)


def unpack(blob, anchor, revoked=()):
    if blob[:8] != MAGIC or len(blob) < 12:
        raise ValueError('Invalid OCHA magic')
    length, = struct.unpack_from('<I', blob, 8)
    if not 0 < length <= 256 << 10 or length + 12 >= len(blob):
        raise ValueError('Invalid header length')
    header = json.loads(blob[12:12 + length])
    cert = verify('certificate', header['certificate'], anchor)
    info = verify('package', header['package'], cert['key'])
    authorize(cert, info, revoked)
    if info != dict(describe(blob[12 + length:]), serial=cert['serial']):
        raise ValueError('Wrong ZIP contents or certificate')
    return info


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    commands = cli.add_subparsers(required=True, dest='command')
    gen = commands.add_parser('keygen')
    gen.add_argument('directory', type=Path)
    issue_cli = commands.add_parser('issue')
    issue_cli.add_argument('--root', type=Path, required=True)
    issue_cli.add_argument('--public', type=Path, required=True)
    issue_cli.add_argument('--name', required=True)
    issue_cli.add_argument('--id', action='append', required=True)
    issue_cli.add_argument('--kind', action='append', choices=['engine', 'plugin'], required=True)
    issue_cli.add_argument('--days', type=int, default=365)
    issue_cli.add_argument('output', type=Path)
    sign = commands.add_parser('sign')
    sign.add_argument('--key', type=Path, required=True)
    sign.add_argument('--cert', type=Path, required=True)
    sign.add_argument('--anchor', type=Path, required=True)
    sign.add_argument('input', type=Path)
    sign.add_argument('--detached', action='store_true', help='Write <input>.zip.sig for the store')
    sign.add_argument('output', type=Path, nargs='?')
    check = commands.add_parser('verify')
    check.add_argument('--anchor', type=Path, required=True)
    check.add_argument('--channel', type=Path, required=True)
    check.add_argument('input', type=Path)
    args = cli.parse_args()
    if args.command == 'keygen':
        args.directory.mkdir(mode=0o700, parents=True)
        key = Ed25519PrivateKey.generate()
        (args.directory / 'developer.key').write_bytes(key.private_bytes_raw())
        (args.directory / 'developer.pub').write_text(public(key), encoding='ascii')
    elif args.command == 'issue':
        cert = issue(private(args.root), args.public.read_text().strip(), args.name,
                     args.id, args.kind, args.days)
        with args.output.open('xb') as out:
            out.write(encode(cert))
    elif args.command == 'sign':
        if args.input.suffix != '.zip':
            cli.error('Sign a .zip file')
        if args.detached and args.output:
            cli.error('Detached signatures use the <input>.zip.sig path')
        if not args.detached and (not args.output or args.output.suffix != '.ocha'):
            cli.error('Provide an .ocha output or use --detached')
        payload = args.input.read_bytes()
        header = sign_zip(payload, private(args.key), json.loads(args.cert.read_bytes()),
                          args.anchor.read_text().strip())
        output = args.output or args.input.with_suffix('.zip.sig')
        with output.open('xb') as out:
            out.write(header if args.detached else container(header, payload))
    else:
        anchor = args.anchor.read_text().strip()
        policy = verify('channel', json.loads(args.channel.read_bytes()), anchor)
        if not policy['issued'] <= time.time() < policy['expires']:
            raise ValueError('Stale revocation list')
        blob = args.input.read_bytes()
        if args.input.suffix == '.zip':
            blob = container(args.input.with_suffix('.zip.sig').read_bytes(), blob)
        print(unpack(blob, anchor, policy['revoked'])['id'])


if __name__ == '__main__':
    main()
