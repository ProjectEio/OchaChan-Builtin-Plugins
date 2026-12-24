import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from zipfile import ZipFile

from cryptography.exceptions import InvalidSignature

from tools import signing as s


class SignedPackageTest(unittest.TestCase):
    def setUp(self):
        self.root = s.Ed25519PrivateKey.generate()
        self.anchor = s.public(self.root)
        self.key = s.Ed25519PrivateKey.generate()
        self.cert = s.issue(self.root, s.public(self.key), 'Example', ['demo'], ['plugin'], 1)

    @staticmethod
    def archive(kind='plugin', extra=''):
        stream = io.BytesIO()
        with ZipFile(stream, 'w') as archive:
            archive.writestr('ocha.ini', f'id=demo\nkind={kind}\nname=Demo\nversion=1\nabi=8\nentry=demo.so\n{extra}')
            archive.writestr('demo.so', b'\x7fELF\x02\x01' + bytes(10) + b'\x03\x00\xb7\x00')
        return stream.getvalue()

    def test_feature_certificate_is_scoped_and_cannot_sign_updates(self):
        data = self.archive()
        package = s.pack(data, self.key, self.cert, self.anchor)
        info = s.unpack(package, self.anchor)
        self.assertEqual(info['kind'], 'plugin')
        self.assertEqual(info['sha256'], s.digest(data))
        with self.assertRaises(ValueError):
            s.pack(self.archive('engine'), self.key, self.cert, self.anchor)
        with self.assertRaises(InvalidSignature):
            s.verify('channel', self.cert, self.anchor)
        with self.assertRaises(InvalidSignature):
            s.verify('channel', s.seal('channel', {}, self.key), self.anchor)
        with self.assertRaises(ValueError):
            s.pack(self.archive(extra='path=/tmp/demo.so'), self.key, self.cert, self.anchor)

    def test_detached_zip_is_the_same_signed_payload(self):
        data = self.archive()
        header = s.sign_zip(data, self.key, self.cert, self.anchor)
        blob = s.container(header, data)
        self.assertEqual(blob, s.pack(data, self.key, self.cert, self.anchor))
        self.assertEqual(s.unpack(blob, self.anchor)['id'], 'demo')
        with self.assertRaises(ValueError):
            s.unpack(s.container(header, self.archive(extra='description=altered')), self.anchor)
        with self.assertRaises(ValueError):
            s.container(bytes((256 << 10) + 1), data)

    def test_cli_sign_and_verify_both_containers(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            source = folder / 'demo.zip'
            source.write_bytes(self.archive())
            (folder / 'developer.key').write_bytes(self.key.private_bytes_raw())
            (folder / 'developer.cert').write_bytes(s.encode(self.cert))
            (folder / 'root.pub').write_text(self.anchor)
            channel = {'issued': 0, 'expires': int(s.time.time()) + 60, 'revoked': []}
            (folder / 'channel.json').write_bytes(s.encode(s.seal('channel', channel, self.root)))

            def run(*args):
                with patch.object(sys, 'argv', ['signing.py', *map(str, args)]):
                    s.main()

            sign = ('sign', '--key', folder / 'developer.key', '--cert', folder / 'developer.cert',
                    '--anchor', folder / 'root.pub')
            verify = ('verify', '--channel', folder / 'channel.json', '--anchor', folder / 'root.pub')
            run(*sign, '--detached', source)
            run(*verify, source)
            run(*sign, source, folder / 'demo.ocha')
            run(*verify, folder / 'demo.ocha')
            source.write_bytes(source.read_bytes() + b'changed')
            with self.assertRaises(ValueError):
                run(*verify, source)

    def test_manifest_fields_match_client_requirements(self):
        for extra in (' name=space', 'name=duplicate', 'path=external.so', 'bad line', 'extra=' + 'x' * 16384):
            with self.subTest(extra=extra[:32]), self.assertRaises(ValueError):
                s.describe(self.archive(extra=extra))

    def test_expiration_revocation_and_mutation(self):
        data = s.pack(self.archive(), self.key, self.cert, self.anchor)
        cert = s.verify('certificate', self.cert, self.anchor)
        with self.assertRaises(ValueError):
            s.unpack(data, self.anchor, [cert['serial']])
        with patch.object(s.time, 'time', return_value=cert['expires']), self.assertRaises(ValueError):
            s.unpack(data, self.anchor)
        with self.assertRaises(ValueError):
            s.unpack(data + b'x', self.anchor)
        with self.assertRaises(ValueError):
            s.unpack(b'?' + data[1:], self.anchor)
        size = int.from_bytes(data[8:12], 'little')
        header = json.loads(data[12:12 + size])
        header['package']['signature'] = s.b64(bytes(64))
        with self.assertRaises(InvalidSignature):
            s.unpack(data[:12] + s.encode(header) + data[12 + size:], self.anchor)
