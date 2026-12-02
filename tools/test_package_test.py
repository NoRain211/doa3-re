# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

from build_game import CAPSTONE
from package_test import PYTHON_SKIP, WHEELS, small_icon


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


class PythonSkipTests(unittest.TestCase):
    def test_bundled_capstone_is_the_one_the_build_needs(self):
        # The ZIP has no pip, so build_game.py cannot install a different Capstone.
        self.assertTrue(any(f"/capstone-{CAPSTONE}-" in url for url, _, _ in WHEELS), WHEELS)
    def test_leaves_out_pip_and_ensurepip_but_not_capstone(self):
        for path in ("Lib/site-packages/pip/_vendor/distlib/t64.exe", "Lib/site-packages/pip-25.0.1.dist-info/RECORD",
                     "Lib/ensurepip/_bundled/pip-25.0.1-py3-none-any.whl"):
            self.assertTrue(path.startswith(PYTHON_SKIP), path)
        for path in ("python.exe", "Lib/site-packages/capstone/lib/capstone.dll", "Lib/pipes.py"):
            self.assertFalse(path.startswith(PYTHON_SKIP), path)


if __name__ == "__main__":
    unittest.main()
