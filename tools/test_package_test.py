# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from build_game import CAPSTONE
from package_test import PYTHON_SKIP, WHEELS, bundle, small_icon


def ico(*images):
    """An .ico of (size, data) images; size 256 is stored as 0."""
    header, body, offset = bytearray(b"\0\0\1\0" + len(images).to_bytes(2, "little")), b"", 6 + 16 * len(images)
    for size, data in images:
        header += bytes([size % 256, size % 256, 0, 0, 1, 0, 32, 0]) + len(data).to_bytes(4, "little")
        header += (offset + len(body)).to_bytes(4, "little")
        body += data
    return bytes(header) + body


class SmallIconTests(unittest.TestCase):
    def test_keeps_only_the_small_images(self):
        source = ico((16, b"a" * 5), (48, b"b" * 7), (128, b"c" * 9), (256, b"d" * 11))
        self.assertEqual(small_icon(source), ico((16, b"a" * 5), (48, b"b" * 7)))

    def test_refuses_an_icon_with_only_large_images(self):
        with self.assertRaises(SystemExit):
            small_icon(ico((256, b"d")))

    def test_drops_an_image_that_is_small_in_only_one_direction(self):
        tall = bytearray(ico((48, b"t"), (16, b"s")))
        tall[6 + 1] = 128  # the first image becomes 48 wide and 128 high
        self.assertEqual(small_icon(bytes(tall)), ico((16, b"s")))


class PythonSkipTests(unittest.TestCase):
    def test_bundle_leaves_out_pip_but_keeps_the_rest(self):
        names = ["tools/python.exe", "tools/Lib/pipes.py", "tools/Lib/site-packages/pip/__main__.py",
                 "tools/Lib/site-packages/pip-25.0.1.dist-info/RECORD", "tools/Lib/site-packages/pip/_vendor/distlib/t64.exe",
                 "tools/Lib/ensurepip/_bundled/pip-25.0.1-py3-none-any.whl", "elsewhere/readme.txt"]
        with tempfile.TemporaryDirectory() as folder:
            buffer = io.BytesIO()
            with zipfile.ZipFile(buffer, "w") as fixture:
                for name in names:
                    fixture.writestr(name, "x")
            digest = hashlib.sha256(buffer.getvalue()).hexdigest()
            (Path(folder) / "downloads").mkdir()
            (Path(folder) / "downloads" / digest).write_bytes(buffer.getvalue())
            with patch("package_test.ARTIFACTS", Path(folder)):
                found = [path for path, _, _ in bundle("out/", "https://unused", digest, "tools/", skip=PYTHON_SKIP)]
        self.assertEqual(found, ["out/python.exe", "out/Lib/pipes.py"])

    def test_bundled_capstone_is_the_one_the_build_needs(self):
        # The ZIP has no pip, so build_game.py cannot install a different Capstone.
        self.assertTrue(any(f"/capstone-{CAPSTONE}-" in url for url, _, _ in WHEELS), WHEELS)


if __name__ == "__main__":
    unittest.main()
