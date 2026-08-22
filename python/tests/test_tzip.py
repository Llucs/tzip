"""
tzip Python binding — functional test suite.

Covers the roundtrip contract for all presets, buffer and file APIs,
error reporting, archive pack/unpack (including v1.8 filters and the
optional SHA-256 checksum), memoryview/bytes input handling, and the
error-translation contract against the C layer.
"""

import os
import pathlib
import shutil
import tempfile
import unittest

sys_path_parent = pathlib.Path(__file__).resolve().parent.parent.parent
import sys

sys.path.insert(0, str(sys_path_parent / "python"))

import tzip  # noqa: E402


def _repeat(block: bytes, count: int) -> bytes:
    return block * count


class VersionTests(unittest.TestCase):
    def test_version_format(self) -> None:
        version = tzip.version()
        self.assertRegex(version, r"^\d+\.\d+\.\d+$")
        self.assertEqual(version, "1.11.2")

    def test_error_message_ok(self) -> None:
        self.assertEqual(tzip.error_message(0), "ok")
        msg = tzip.error_message(tzip.TzipError.__mro__[0] and 5)
        self.assertIn("corrupt", msg.lower())


class BufferRoundtripTests(unittest.TestCase):
    def setUp(self) -> None:
        self.data = _repeat(b"the quick brown fox jumps over the lazy dog. ", 4000)
        self.binary = bytes(range(256)) * 300

    def _roundtrip(self, data: bytes, preset: tzip.Preset, **kwargs) -> None:
        compressed = tzip.compress(data, preset, **kwargs)
        self.assertIsInstance(compressed, tzip.Output)
        self.assertGreater(len(compressed.data), 0)
        decompressed = tzip.decompress(compressed.data)
        self.assertEqual(decompressed.data, data)

    def test_all_presets_roundtrip(self) -> None:
        for preset in tzip.Preset:
            with self.subTest(preset=preset):
                self._roundtrip(self.data, preset)

    def test_binary_data(self) -> None:
        self._roundtrip(self.binary, tzip.Preset.NORMAL)

    def test_empty_buffer(self) -> None:
        out = tzip.compress(b"", tzip.Preset.NORMAL)
        self.assertEqual(tzip.decompress(out.data).data, b"")

    def test_memoryview_input(self) -> None:
        view = memoryview(self.data)
        compressed = tzip.compress(view, tzip.Preset.FAST)
        self.assertEqual(tzip.decompress(compressed.data).data, self.data)

    def test_bytearray_input(self) -> None:
        compressed = tzip.compress(bytearray(self.data), tzip.Preset.FASTEST)
        self.assertEqual(tzip.decompress(compressed.data).data, self.data)

    def test_large_repeatable_payload(self) -> None:
        payload = b"x" * (10 * 1024 * 1024)
        compressed = tzip.compress(payload, tzip.Preset.NORMAL)
        self.assertLess(len(compressed.data), len(payload) // 100)
        self.assertEqual(tzip.decompress(compressed.data).data, payload)


class CorruptDataTests(unittest.TestCase):
    def test_garbage_rejected(self) -> None:
        with self.assertRaises(tzip.TzipError) as ctx:
            tzip.decompress(b"\x00" * 40)
        self.assertGreater(ctx.exception.args[0].find("tzip error"), -1)

    def test_truncated_stream_rejected(self) -> None:
        data = b"truncated payload that will never decompress " * 1000
        compressed = tzip.compress(data, tzip.Preset.FASTEST).data
        with self.assertRaises(tzip.TzipError):
            tzip.decompress(compressed[: len(compressed) // 2])

    def test_tampered_payload_rejected(self) -> None:
        data = _repeat(b"integrity ", 2000)
        compressed = bytearray(tzip.compress(data).data)
        compressed[len(compressed) // 2] ^= 0x80
        with self.assertRaises(tzip.TzipError) as ctx:
            tzip.decompress(bytes(compressed))
        message = str(ctx.exception).lower()
        self.assertTrue("checksum" in message or "corrupt" in message,
                        "tampered payload must fail integrity verification")


class OutputTests(unittest.TestCase):
    def test_output_equality(self) -> None:
        out = tzip.Output(b"abc")
        self.assertEqual(out, tzip.Output(b"abc"))
        self.assertEqual(out, b"abc")
        self.assertNotEqual(out, b"def")

    def test_output_len(self) -> None:
        self.assertEqual(len(tzip.Output(b"abc")), 3)


class FileApiTests(unittest.TestCase):
    def setUp(self) -> None:
        self.dir = tempfile.mkdtemp(prefix="tzip_py_")
        self.src = os.path.join(self.dir, "src.bin")
        self.cmp = os.path.join(self.dir, "src.tzc")
        self.out = os.path.join(self.dir, "out.bin")
        with open(self.src, "wb") as fh:
            fh.write(_repeat(b"file api payload ", 8000))

    def tearDown(self) -> None:
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_compress_file_roundtrip(self) -> None:
        tzip.compress_file(self.src, self.cmp, tzip.Preset.NORMAL)
        tzip.decompress_file(self.cmp, self.out)
        with open(self.src, "rb") as a, open(self.out, "rb") as b:
            self.assertEqual(a.read(), b.read())

    def test_missing_input_raises(self) -> None:
        with self.assertRaises(tzip.TzipError):
            tzip.compress_file("/nonexistent/path", self.cmp)


class ArchiveTests(unittest.TestCase):
    def setUp(self) -> None:
        self.dir = tempfile.mkdtemp(prefix="tzip_py_")
        self.tree = os.path.join(self.dir, "tree")
        os.makedirs(os.path.join(self.tree, "sub"))
        for name, payload in (
            ("file.txt", b"hello archive\n"),
            ("sub/deep.bin", bytes(range(128)) * 64),
            ("empty.txt", b""),
        ):
            path = os.path.join(self.tree, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as fh:
                fh.write(payload)
        self.arc = os.path.join(self.dir, "out.tzip")
        self.extracted = os.path.join(self.dir, "extracted")

    def tearDown(self) -> None:
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_pack_unpack_roundtrip(self) -> None:
        tzip.pack(self.arc, self.tree)
        entries = tzip.unpack(self.arc, self.extracted)
        self.assertGreaterEqual(entries, 3)
        base = pathlib.Path(self.extracted)
        self.assertEqual(
            (base / "tree" / "file.txt").read_bytes(), b"hello archive\n")
        self.assertEqual(
            (base / "tree" / "sub" / "deep.bin").read_bytes(),
            bytes(range(128)) * 64)

    def test_pack_missing_source_raises(self) -> None:
        with self.assertRaises(tzip.TzipError):
            tzip.pack(self.arc, "/nonexistent/tree")

    def test_unpack_bad_archive_raises(self) -> None:
        with open(self.arc, "wb") as fh:
            fh.write(b"not a tzip archive at all")
        with self.assertRaises(tzip.TzipError):
            tzip.unpack(self.arc, self.extracted)

    def test_pack_with_x86_filter_and_sha256(self) -> None:
        with open(os.path.join(self.tree, "file.txt"), "wb") as fh:
            fh.write(bytes([0x90, 0xEB, 0x03, 0x48, 0x8B]) * 6000)
        tzip.pack(self.arc, self.tree, preset=tzip.Preset.MAX,
                  filter=tzip.Filter.X86, checksum=tzip.Checksum.SHA256)
        extracted = os.path.join(self.dir, "extracted_sha")
        entries = tzip.unpack(self.arc, extracted)
        self.assertGreaterEqual(entries, 3)
        base = pathlib.Path(extracted)
        self.assertEqual((base / "tree" / "file.txt").read_bytes(),
                         bytes([0x90, 0xEB, 0x03, 0x48, 0x8B]) * 6000)


class SettingsTests(unittest.TestCase):
    def test_settings_default_fields_zero(self) -> None:
        native = tzip.Settings()._native()
        self.assertEqual(native.preset, 2)
        self.assertEqual(native.filter, 0)
        self.assertEqual(native.checksum, 0)

    def test_settings_v18_fields(self) -> None:
        native = tzip.Settings(filter=tzip.Filter.DELTA,
                               checksum=tzip.Checksum.SHA256)._native()
        self.assertEqual(native.filter, 1)
        self.assertEqual(native.checksum, 1)

    def test_roundtrip_with_settings(self) -> None:
        data = _repeat(b"settings ", 3000)
        settings = tzip.Settings(preset=tzip.Preset.FAST,
                                 filter=tzip.Filter.DELTA)
        compressed = tzip.compress(data, settings=settings)
        self.assertEqual(tzip.decompress(compressed.data).data, data)


class EnumTests(unittest.TestCase):
    def test_enum_values(self) -> None:
        self.assertEqual(int(tzip.Preset.NORMAL), 2)
        self.assertEqual(int(tzip.Filter.X86), 2)
        self.assertEqual(int(tzip.Checksum.SHA256), 1)
        self.assertEqual(int(tzip.Filter.NONE), 0)


if __name__ == "__main__":
    unittest.main()
