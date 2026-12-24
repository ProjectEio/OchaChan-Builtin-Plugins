"""Release preparation must never re-sign the legacy plugin catalog or clear revocations."""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools import release, signing


class ReleaseTests(unittest.TestCase):
    def test_host_update_preserves_verified_policy_and_legacy_assets(self):
        root = signing.Ed25519PrivateKey.generate()
        serial = 'ab' * 16
        old = {'issued': 1, 'tag': 'v1.0.0', 'app': {'build': 10000},
               'plugins': [{'id': 'demo'}], 'revoked': [serial]}
        with tempfile.TemporaryDirectory() as tmp:
            project = Path(tmp)
            output = project / 'dist/stable'
            (project / 'dist').mkdir()
            (project / 'dist/Ocha.apk').write_bytes(b'APK')
            (project / 'lib/core').mkdir(parents=True)
            (project / 'lib/core/models.dart').write_text(
                "const appVersion = '1.0.1';\nconst appBuild = 10001;\n")
            (project / 'pubspec.yaml').write_text('version: 1.0.1+10001\n')
            for file in ('sdk/root.pub', 'tools/signing.py', 'tools/plugin_manifest.py'):
                path = project / file
                path.parent.mkdir(exist_ok=True)
                path.write_text(file)
            with patch.object(release, 'ROOT', project), patch.object(release, 'check_apk') as check:
                release.prepare(None, root, old, output)
                check.assert_called_once_with(None, '1.0.1', '10001')
                signed = json.loads((output / 'channel.json').read_bytes())
                updated = signing.verify('channel', signed, signing.public(root))
                self.assertEqual(updated['app']['build'], 10001)
                self.assertEqual(updated['app']['sha256'], signing.digest(b'APK'))
                for name in ('revoked', 'plugins', 'tag'):
                    self.assertEqual(updated[name], old[name])
                self.assertFalse((output / 'plugins').exists())
                self.assertTrue((output / 'app/sdk.zip').exists())
                with self.assertRaisesRegex(ValueError, 'increase'):
                    release.prepare(None, root, updated, output)
