"""Disc import regression tests; no game files or third-party packages needed."""
import contextlib
import hashlib
import io
import os
from pathlib import Path
import struct
import sys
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

    def test_movie_import_preserves_disc_and_reuses_cache(self):
        def entry(name, sector, data, folder=False):
            name = name.encode()
            return struct.pack("<HHIIBB", 0, 0, sector, len(data), 0x10 if folder else 0, len(name)) + name

        path = self.folder / "movies.xiso"
        movie = b"localized movie fixture"
        language = entry("GAMESTAR.XMV", 37, movie)
        video = entry("french", 36, language, folder=True)
        data_table = entry("vIDEO", 35, video, folder=True)
        root = entry("data", 34, data_table, folder=True)
        header = b"MICROSOFT*XBOX*MEDIA" + struct.pack("<II", 33, len(root))
        with path.open("wb") as image:
            image.seek(32 * launcher.SECTOR)
            for block in (header, root, data_table, video, language):
                image.write(block.ljust(launcher.SECTOR, b"\0"))
            image.write(movie)

        data = self.folder / "Data"
        english = data / "video" / "English"
        english.mkdir(parents=True)
        (english / "gamestar.xmv").write_bytes(b"USA English")
        (data / "other").write_bytes(b"disc asset")
        state = self.folder / "state"
        with contextlib.redirect_stdout(io.StringIO()):
            overlay = launcher.movie_data(data, path, state)
        self.assertEqual((overlay / "Video/french/GAMESTAR.XMV").read_bytes(), movie)
        self.assertEqual((overlay / "Video/English/gamestar.xmv").read_bytes(), b"USA English")
        self.assertEqual((overlay / "other").read_bytes(), b"disc asset")
        self.assertFalse((data / "video/french").exists())
        with patch.object(launcher, "XboxImage", side_effect=AssertionError("cache missed")):
            self.assertEqual(launcher.movie_data(data, path, state), overlay)

    def test_launcher_leaves_pad_default_to_game(self):
        disc = self.folder / "source"
        disc.mkdir()
        (disc / "Data").mkdir()
        for name, contents in self.payload.items():
            (disc / name).write_bytes(contents)
        args = ["run_linux.py", str(disc), "--executable", sys.executable,
                "--state-dir", str(self.folder / "state")]
        for environment in ({}, {"RECOMP_USB_PADS": "1"}):
            with (patch.dict(os.environ, environment, clear=True), patch.object(sys, "argv", args),
                  patch.object(os, "chdir"), patch.object(os, "execve") as execute,
                  contextlib.redirect_stdout(io.StringIO())):
                launcher.main()
            self.assertEqual(execute.call_args.args[2].get("RECOMP_USB_PADS"),
                             environment.get("RECOMP_USB_PADS"))


if __name__ == "__main__":
    unittest.main()
