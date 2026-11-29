"""Disc import regression tests; no game files or third-party packages needed."""
import contextlib
import hashlib
import io
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import run_linux as launcher


class DiscImportTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.payload = {name: (name + " fixture").encode() for name in launcher.NAMES[:-1]}

    def image(self, base=0):
        path = self.folder / "disc.iso"
        table = bytearray(launcher.SECTOR)
        offset = 0
        with path.open("wb") as image:
            for index, name in enumerate(launcher.NAMES):
                encoded = name.encode()
                next_offset = (offset + 14 + len(encoded) + 3) & ~3
                directory = name == "Data"
                payload = b"" if directory else self.payload[name]
                sector = 40 + index
                struct.pack_into("<HHIIBB", table, offset, 0,
                                 next_offset // 4 if index + 1 < len(launcher.NAMES) else 0,
                                 sector, len(payload), 0x10 if directory else 0, len(encoded))
                table[offset + 14:offset + 14 + len(encoded)] = encoded
                image.seek(base + sector * launcher.SECTOR)
                image.write(payload)
                offset = next_offset
            image.seek(base + 32 * launcher.SECTOR)
            image.write(b"MICROSOFT*XBOX*MEDIA" + struct.pack("<II", 33, offset))
            image.seek(base + 33 * launcher.SECTOR)
            image.write(table)
        return path

    def test_all_supported_layouts(self):
        for base in launcher.IMAGE_BASES:
            with self.subTest(base=hex(base)):
                image = launcher.XboxImage(self.image(base))
                try:
                    self.assertEqual(image.base, base)
                    self.assertEqual({entry[0] for entry in image.entries(*image.root)},
                                     set(launcher.NAMES))
                finally:
                    image.close()

    def test_import_and_cached_reuse(self):
        path = self.image()
        digest = hashlib.sha1(self.payload["default.xbe"]).hexdigest()
        with patch.object(launcher, "USA_XBE_SHA1", digest), contextlib.redirect_stdout(io.StringIO()):
            target = launcher.import_image(path, self.folder / "state")
            for name, contents in self.payload.items():
                self.assertEqual((target / name).read_bytes(), contents)
            self.assertTrue((target / "Data").is_dir())
            with patch.object(launcher, "XboxImage", side_effect=AssertionError("cache missed")):
                self.assertEqual(launcher.import_image(path, self.folder / "state"), target)

    def test_wrong_release_does_not_extract(self):
        path = self.image()
        state = self.folder / "state"
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaisesRegex(launcher.ImageError, "USA release"):
            launcher.import_image(path, state)
        self.assertFalse(state.exists())

    def test_invalid_image_has_clear_error(self):
        path = self.folder / "invalid.iso"
        path.write_bytes(b"incomplete")
        with self.assertRaisesRegex(launcher.ImageError, "no XDVDFS volume"):
            launcher.XboxImage(path)


if __name__ == "__main__":
    unittest.main()
