"""Offline checks for manifest validation and incremental native builds."""

import os
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
from zipfile import ZipFile

from tools import android_env, charsets, check_pack, engine_pack, plugin_manifest


class BuildToolsTest(unittest.TestCase):
    def test_arm64_module_requires_a_shared_object(self):
        header = b"\x7fELF\x02\x01" + bytes(10) + b"\x03\x00\xb7\x00"
        self.assertTrue(plugin_manifest.is_arm64_module(header))
        for invalid in (
            header[:-1],
            header[:4] + b"\x01" + header[5:],
            header[:5] + b"\x02" + header[6:],
            header[:16] + b"\x02" + header[17:],
            header[:18] + b"\x3e\x00",
        ):
            with self.subTest(invalid=invalid):
                self.assertFalse(plugin_manifest.is_arm64_module(invalid))

    @patch("tools.check_pack.LLVM", Path("mock-ndk/bin"))
    @patch("tools.check_pack.subprocess.check_output")
    def test_export_tables_ignore_imports_and_reject_extra_exports(self, readelf):
        table = (
            "  1: 0000 0 FUNC GLOBAL DEFAULT UND ocha_import\n"
            "  2: 0010 8 FUNC GLOBAL DEFAULT  12 ocha_module_register\n"
        )
        readelf.return_value = table
        check_pack.check_exports(["one.so"])
        readelf.return_value = f"\nFile: one.so\n{table}\nFile: two.so\n{table}"
        check_pack.check_exports(["one.so", "two.so"])
        readelf.return_value += "  3: 0040 8 FUNC GLOBAL DEFAULT  12 ocha_extra\n"
        with self.assertRaisesRegex(ValueError, "two.so"):
            check_pack.check_exports(["one.so", "two.so"])

    def test_all_source_manifests_match_registration(self):
        self.assertTrue(engine_pack.ALL_ENGINES)
        for key in engine_pack.ALL_ENGINES:
            with self.subTest(key=key):
                _, fields = engine_pack.read_manifest(key)
                self.assertEqual(fields["id"], key)

    def test_pvz_uses_the_standard_single_module_package(self):
        with TemporaryDirectory() as tmp:
            dest = Path(tmp)
            (dest / "pvz.so").write_bytes(b"module")
            engine_pack.package_module("pvz", dest, android=True, licenses=[("FEXCore/LICENSE", b"notice")])
            with ZipFile(dest / "pvz.zip") as package:
                engine_pack.verify_entries("pvz", package)
                manifest = engine_pack.manifest_fields("pvz", package.read("ocha.ini").decode())
                self.assertEqual(package.read(manifest["entry"]), b"module")
                self.assertEqual(package.read("assets/licenses/FEXCore/LICENSE"), b"notice")

    def test_native_flag_overrides_source_layout(self):
        with patch.object(engine_pack, "recipe", return_value={"native": False}):
            self.assertFalse(engine_pack.native_player("bitsy"))
        with (
            patch.object(engine_pack, "recipe", return_value={"native": "false"}),
            self.assertRaises(ValueError),
        ):
            engine_pack.native_player("bitsy")

    def test_manifest_values_and_duplicate_fields(self):
        text = "id=book\nname=A=B\nversion=1\nabi=8\nkind=engine\nentry=book.so\n"
        self.assertEqual(engine_pack.manifest_fields("book", text)["name"], "A=B")
        for bad in (
            text + "abi=8",
            text + "broken",
            text + "path=module.so",
            text + " entry=module.so",
            text + "description =text",
            text.replace("book.so", "other.so"),
            text.replace("A=B", "  "),
            text.replace("engine", "plugin"),
        ):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                engine_pack.manifest_fields("book", bad)
        for key in ("direct", "auto", "A", "1", "a" * 61, "../book"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                engine_pack.manifest_fields(key, text.replace("book", key))
        plugin = plugin_manifest.parse_manifest(text.replace("engine", "plugin"))
        self.assertEqual(plugin["kind"], "plugin")

    def test_windows_package_only_changes_the_entry_field(self):
        text = "id=book\nname=A=B\nversion=1\nabi=8\nkind=engine\nentry=book.so\ndescription=entry=book.so\n"
        fields = engine_pack.manifest_fields("book", text)
        with (
            TemporaryDirectory() as tmp,
            patch.object(engine_pack, "read_manifest", return_value=(text, fields)),
        ):
            dest = Path(tmp)
            (dest / "book.dll").write_bytes(b"module")
            engine_pack.package_module("book", dest, android=False)
            with ZipFile(dest / "book-win.zip") as package:
                self.assertEqual(
                    package.read("ocha.ini").decode(), text.replace("\nentry=book.so", "\nentry=book.dll")
                )

    def test_environment_precedes_android_local_properties(self):
        with TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=True):
            root = Path(tmp)
            (root / "android").mkdir()
            (root / "android/local.properties").write_text(
                "sdk.dir=E\\:\\\\Android SDK\\\\Sdk\n", encoding="utf-8"
            )
            with patch.object(android_env, "ROOT", root):
                self.assertEqual(android_env.android_sdk(), Path(r"E:\Android SDK\Sdk"))
                os.environ["ANDROID_HOME"] = "primary"
                self.assertEqual(android_env.android_sdk(), Path("primary"))

    def test_unconfigured_sdk_is_not_guessed(self):
        with (
            TemporaryDirectory() as tmp,
            patch.dict(os.environ, {"ANDROID_SDK_ROOT": "old"}, clear=True),
            patch.object(android_env, "ROOT", Path(tmp)),
        ):
            self.assertIsNone(android_env.android_sdk())

    def test_gbk_maps_only_valid_pairs(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            charsets.generate_gbk(root)
            data = (root / "pvz_gbk.inc").read_text(encoding="ascii")
            table = [int(s) for s in data.replace("\n", "").split(",") if s]
            self.assertEqual(len(table), 126 * 191)
            for lead in range(0x81, 0xff):
                for trail in range(0x40, 0xff):
                    pair = bytes((lead, trail))
                    try:
                        expected = ord(pair.decode("gbk"))
                    except UnicodeDecodeError:
                        expected = 0
                    self.assertEqual(table[(lead - 129) * 191 + trail - 64], expected, pair)

    def test_repeated_generation_preserves_unchanged_headers(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            for generate, name in (
                (charsets.generate_cp932, "cp932.inc"),
                (charsets.generate_gbk, "pvz_gbk.inc"),
                (charsets.generate_system4, "system4_charset.inc"),
            ):
                path = root / name
                generate(root)
                expected = path.read_bytes()
                self.assertTrue(expected)
                os.utime(path, (1_000_000_000, 1_000_000_000))
                timestamp = path.stat().st_mtime_ns
                generate(root)
                self.assertEqual(path.stat().st_mtime_ns, timestamp)
                path.write_text("stale", encoding="ascii")
                generate(root)
                self.assertEqual(path.read_bytes(), expected)
