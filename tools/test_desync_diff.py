# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import desync_diff  # noqa: E402

PAGE = 16


def page_hash(page):
    return hash(bytes(page)) & 0xFFFFFFFFFFFFFFFF


def dump(image, frames=(30, 60), image_frame=60, digest=b"build", player=0, report_only=0,
         ignored=((16, 20),), pages=None):
    """A version 1 dump with the same layout as RecompDesyncLog::writeDump."""
    image = bytes(image)
    for start, stop in ignored:
        image = image[:start] + bytes(stop - start) + image[stop:]
    hashes = pages or [page_hash(image[i:i + PAGE]) for i in range(0, len(image), PAGE)]
    data = desync_diff.HEADER.pack(b"D3DS", 1, report_only, player, 75, 60, 0, 60, 0, 3, digest,
                                   len(image), PAGE, len(ignored), len(frames), image_frame if image else 0)
    for start, stop in ignored:
        data += struct.pack("<II", start, stop)
    for frame in frames:
        data += struct.pack("<IQ", frame, sum(hashes) & 0xFFFFFFFFFFFFFFFF)
        data += struct.pack(f"<{len(hashes)}Q", *hashes)
    return data + (image if image_frame else b"")


class DesyncDiffTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def write(self, name, data):
        path = Path(self.folder.name) / name
        path.write_bytes(data)
        return path

    def run_diff(self, mine, theirs):
        lines = []
        result = desync_diff.diff(desync_diff.load(self.write("a.bin", mine)),
                                  desync_diff.load(self.write("b.bin", theirs)), lines.append)
        return result, lines

    def test_same_dumps_differ_nowhere(self):
        image = bytes(range(64))
        result, lines = self.run_diff(dump(image), dump(image, player=1))
        self.assertEqual(result, 0)
        self.assertIn("image of frame 60: 0 differing byte runs", lines)

    def test_a_changed_byte_names_its_page_and_run(self):
        image = bytearray(range(64))
        theirs = bytearray(image)
        theirs[37] ^= 0xFF
        theirs[38] ^= 0xFF
        result, lines = self.run_diff(dump(image), dump(theirs))
        self.assertEqual(result, 2)
        self.assertIn("  pages 0x00000020 - 0x0000002f, 16 bytes", lines)
        self.assertTrue(any(line.startswith("  0x00000025 - 0x00000026, 2 bytes: 25 26 mine, da d9 theirs")
                            for line in lines), lines)

    def test_ignored_bytes_never_differ(self):
        image = bytearray(range(64))
        theirs = bytearray(image)
        theirs[17] ^= 0xFF  # inside the ignored range, zeroed in both
        result, _ = self.run_diff(dump(image), dump(theirs))
        self.assertEqual(result, 0)

    def test_images_of_different_frames_compare_pages_only(self):
        image = bytearray(range(64))
        theirs = bytearray(image)
        theirs[0] ^= 1
        result, lines = self.run_diff(dump(image), dump(theirs, frames=(30, 60, 90), image_frame=90))
        self.assertEqual(result, 2)
        self.assertIn("no RAM image of the same frame in both dumps; byte runs need one", lines)

    def test_no_shared_frame(self):
        image = bytes(64)
        result, lines = self.run_diff(dump(image, frames=(30,), image_frame=30), dump(image, frames=(60,)))
        self.assertIsNone(result)
        self.assertIn("no check frame is in both dumps", lines)

    def test_different_builds_refused(self):
        with self.assertRaisesRegex(ValueError, "different builds"):
            self.run_diff(dump(bytes(64)), dump(bytes(64), digest=b"other"))

    def test_different_ignored_ranges_refused(self):
        with self.assertRaisesRegex(ValueError, "ignored ranges"):
            self.run_diff(dump(bytes(64)), dump(bytes(64), ignored=((0, 4),)))

    def test_malformed_dumps_refused(self):
        good = dump(bytes(64))
        for data, message in ((good[:10], "too short"), (b"D2DS" + good[4:], "not a version 1"),
                              (good[:-1], "truncated in the RAM image"), (good + b"x", "after the RAM image")):
            with self.subTest(message), self.assertRaisesRegex(ValueError, message):
                desync_diff.load(self.write("bad.bin", data))

    def test_main_exit_codes(self):
        image = bytes(range(64))
        same = self.write("same.bin", dump(image))
        other = bytearray(image)
        other[50] ^= 1
        changed = self.write("changed.bin", dump(other))
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(desync_diff.main([str(same), str(same)]), 0)
            self.assertEqual(desync_diff.main([str(same), str(changed)]), 1)
        with self.assertRaises(SystemExit):
            desync_diff.main([str(same)])


if __name__ == "__main__":
    unittest.main()
