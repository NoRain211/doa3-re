# SPDX-License-Identifier: GPL-3.0-or-later
import re
import unittest

import package_test
from package_test import git


class NetplayIdentityTest(unittest.TestCase):
    def test_netplay_trees_match_the_runtime_build(self):
        # The runner's fallback for a checkout must hash the trees a release's NETPLAY names.
        cmake = (package_test.ROOT / "recomp-runtime/CMakeLists.txt").read_text(encoding="utf-8")
        found = re.search(r"git rev-parse((?: HEAD:\S+)+)", cmake)
        self.assertIsNotNone(found)
        self.assertEqual(tuple(arg.removeprefix("HEAD:") for arg in found.group(1).split()),
                         package_test.NETPLAY_TREES)

    def test_release_carries_version_and_netplay_trees(self):
        files = []
        package_test.write_identity(files, "DOA3-0.0-test", "0.0-test")
        by_path = {path: data for path, data, _ in files}
        self.assertEqual(by_path["DOA3-0.0-test/VERSION"], b"0.0-test\n")
        expected = [git("rev-parse", f"HEAD:{tree}").decode().strip() for tree in package_test.NETPLAY_TREES]
        self.assertEqual(by_path["DOA3-0.0-test/NETPLAY"].decode(), " ".join(expected))


if __name__ == "__main__":
    unittest.main()
