# SPDX-License-Identifier: GPL-3.0-or-later
"""The Android build's pins, manifest and ZIP unpacking."""
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
import zipfile

import android_build


class AndroidBuildTest(unittest.TestCase):
    def test_every_host_has_each_package(self):
        for name, archives in android_build.SDK_PACKAGES.items():
            for host in ("windows", "linux", "macosx"):
                archive, sha1 = archives.get(host) or archives[None]
                self.assertTrue(archive.endswith(".zip"), name)
                self.assertRegex(sha1, r"^[0-9a-f]{40}$", name)

    def test_manifest_allows_netplay_and_is_not_debuggable(self):
        text = android_build.manifest("0.8.1")
        self.assertIn('package="io.github.norain211.doa3re"', text)
        self.assertIn('android:versionName="0.8.1"', text)
        self.assertIn("android.permission.INTERNET", text)
        self.assertNotIn("debuggable", text)

    def test_unzip_keeps_modes_and_links(self):
        with tempfile.TemporaryDirectory() as temp:
            temp = Path(temp)
            archive = temp / "tools.zip"
            with zipfile.ZipFile(archive, "w") as contents:
                tool = zipfile.ZipInfo("ndk/bin/clang-21")
                tool.external_attr = (stat.S_IFREG | 0o755) << 16
                contents.writestr(tool, "#!/bin/sh\n")
                link = zipfile.ZipInfo("ndk/bin/clang")
                link.external_attr = (stat.S_IFLNK | 0o777) << 16
                contents.writestr(link, "clang-21")
            if sys.platform == "win32":  # Windows archives hold no links, and making one needs a privilege
                return
            android_build.unzip(archive, temp / "out")
            self.assertTrue(os.access(temp / "out" / "ndk" / "bin" / "clang-21", os.X_OK))
            self.assertEqual(os.readlink(temp / "out" / "ndk" / "bin" / "clang"), "clang-21")


if __name__ == "__main__":
    unittest.main()
