# SPDX-License-Identifier: GPL-3.0-or-later
"""Play-disc linking with and without movies, on a synthetic disc."""
import gzip
import hashlib
import io
import http.client
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import build_game
from build_game import (MOVIE_STUB, drop_owned_extraction, find_disc, installed_versions, prepare_play_disc,
                        record_install, runner_dir)
from extract_iso import sha256


def sha256_of(data):
    return hashlib.sha256(data).hexdigest()


def fake_extract(iso, output, tool, iso_sha256):
    """extract-xiso stand-in: the ISO's bytes become default.xbe."""
    assert iso_sha256 == sha256(iso), "find_disc hands extract the ISO's hash"
    (output / "disc").mkdir(parents=True)
    (output / "disc" / "default.xbe").write_bytes(iso.read_bytes())
    (output / "receipt.json").write_text(f'{{"iso_sha256": "{sha256(iso)}"}}', encoding="utf-8")


def staging_locked(source, target):
    """rename_retrying stand-in: a scan holds the fresh extraction past every retry."""
    if source.name == "imported-disc.new":
        raise PermissionError("locked by a scan")
    return source.rename(target)


class PlayDiscTests(unittest.TestCase):
    def test_movies_are_cut_and_restored(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            disc, play = root / "user disc", root / "private" / "play-disc"
            (disc / ".recomp-storage").mkdir(parents=True)
            (disc / ".recomp-storage" / "save").write_bytes(b"save")
            (disc / "default.xbe").write_bytes(b"xbe")
            movie = bytes(range(256)) * 64
            (disc / "mv_st.sfd").write_bytes(movie)
            (disc / "short.sfd").write_bytes(b"tiny")

            prepare_play_disc(disc, movies=False)
            self.assertEqual((play / "mv_st.sfd").read_bytes(), movie[:MOVIE_STUB])
            self.assertEqual((disc / "mv_st.sfd").read_bytes(), movie, "a user's folder is never cut")
            self.assertEqual((play / "short.sfd").read_bytes(), b"tiny", "a short file is never padded")
            self.assertTrue(os.path.samefile(play / "default.xbe", disc / "default.xbe"))
            self.assertFalse((play / ".recomp-storage").exists())
            self.assertEqual(drop_owned_extraction(disc, play), disc, "a user's folder is never dropped")
            self.assertEqual((disc / "mv_st.sfd").read_bytes(), movie)

            prepare_play_disc(disc, movies=True)
            self.assertTrue(os.path.samefile(play / "mv_st.sfd", disc / "mv_st.sfd"))

            # An extraction the build owns stays whole until the build succeeds.
            owned = root / "private" / "imported-disc" / "disc"
            owned.parent.mkdir(parents=True)
            disc.rename(owned)
            prepare_play_disc(owned, movies=False)
            self.assertEqual((owned / "mv_st.sfd").read_bytes(), movie)
            self.assertEqual((play / "mv_st.sfd").read_bytes(), movie[:MOVIE_STUB])
            # Saves left in an extraction by an older build keep it.
            self.assertEqual(drop_owned_extraction(owned, play), owned)
            self.assertEqual((owned / ".recomp-storage" / "save").read_bytes(), b"save")
            build_game.shutil.rmtree(owned / ".recomp-storage")
            # A folder that stays locked, or a disc.old that cannot be cleared, keeps
            # the extraction instead of failing the finished build.
            with patch.object(build_game, "rename_retrying", side_effect=PermissionError("locked")), \
                    patch("builtins.print"):
                self.assertEqual(drop_owned_extraction(owned, play), owned)
            self.assertEqual((owned / "mv_st.sfd").read_bytes(), movie)
            self.assertEqual(drop_owned_extraction(owned, play), play)
            self.assertFalse(owned.exists())
            self.assertEqual((play / "mv_st.sfd").read_bytes(), movie[:MOVIE_STUB])
            self.assertEqual((play / "default.xbe").read_bytes(), b"xbe")

    def test_dropped_extraction_is_reused_from_the_play_folder(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)),                 patch.object(build_game, "extract", side_effect=fake_extract),                 patch.object(build_game, "VERSIONS", {sha256_of(b"iso"): {"suffix": "-jp"}}):
            private = Path(folder) / "private"
            imported, play = private / "imported-disc-jp", private / "play-disc-jp"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"iso")
            disc = find_disc(iso)
            prepare_play_disc(disc, movies=True, name="play-disc-jp")
            self.assertEqual(drop_owned_extraction(disc, play), play)
            self.assertTrue((imported / "receipt.json").is_file())

            with patch.object(build_game, "extract") as extract:
                self.assertEqual(find_disc(iso), play)
            extract.assert_not_called()
            self.assertEqual(build_game.rebuild_disc(), play)
            # Without the play folder the ISO is extracted again.
            build_game.shutil.rmtree(play)
            self.assertIsNone(build_game.rebuild_disc())
            self.assertEqual(find_disc(iso), imported / "disc")

    def test_cut_extraction_is_rebuilt_or_restored(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            imported = Path(folder) / "private" / "imported-disc"
            (imported / "disc").mkdir(parents=True)
            (imported / "disc" / "mv_st.sfd").write_bytes(bytes(MOVIE_STUB))
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"iso")
            (imported / "receipt.json").write_text(f'{{"iso_sha256": "{sha256(iso)}"}}', encoding="utf-8")

            # Without an ISO a rebuild keeps the movies out instead of failing.
            self.assertFalse(build_game.ask_movies(None))
            self.assertEqual(find_disc(None, movies=False), imported / "disc")
            with self.assertRaisesRegex(ValueError, "restore them"):
                find_disc(None, movies=True)
            # The same ISO with movies re-extracts.
            with patch.object(build_game, "extract", side_effect=fake_extract), \
                    patch.object(build_game, "VERSIONS", {sha256_of(b"iso"): {"suffix": ""}}):
                self.assertEqual(find_disc(iso, movies=True), imported / "disc")
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"iso")
            self.assertFalse(build_game.movies_cut(imported / "disc"))

    def test_each_version_keeps_its_own_extraction(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"jp"): {"suffix": "-jp"},
                                                      sha256_of(b"usa"): {"suffix": ""},
                                                      sha256_of(b"eur"): {"suffix": "-eur"}}):
            private = Path(folder) / "private"
            usa = private / "imported-disc"
            (usa / "disc").mkdir(parents=True)
            (usa / "disc" / "default.xbe").write_bytes(b"usa")
            (usa / "receipt.json").write_text('{"iso_sha256": "other"}', encoding="utf-8")
            iso = Path(folder) / "jp.iso"
            iso.write_bytes(b"jp")
            eur_iso = Path(folder) / "eur.iso"
            eur_iso.write_bytes(b"eur")

            self.assertEqual(find_disc(iso), private / "imported-disc-jp" / "disc")
            self.assertEqual(find_disc(eur_iso), private / "imported-disc-eur" / "disc")
            self.assertEqual((usa / "disc" / "default.xbe").read_bytes(), b"usa", "USA extraction untouched")
            self.assertEqual((private / "imported-disc-jp" / "disc" / "default.xbe").read_bytes(), b"jp",
                             "Japan extraction untouched")
            self.assertFalse((private / "imported-disc.new").exists())
            # The same ISO again reuses its extraction.
            with patch.object(build_game, "extract") as extract:
                self.assertEqual(find_disc(iso), private / "imported-disc-jp" / "disc")
                self.assertEqual(find_disc(eur_iso), private / "imported-disc-eur" / "disc")
            extract.assert_not_called()
            with self.assertRaisesRegex(ValueError, r"Europe 3.2 and DOA3\+\+ 1.46a only"):
                build_game.disc_version(Path(folder))

    def test_different_iso_replaces_the_import(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"first"): {"suffix": ""},
                                                      sha256_of(b"second"): {"suffix": ""}}):
            private = Path(folder) / "private"
            imported = private / "imported-disc"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"first")
            self.assertEqual(find_disc(iso), imported / "disc")

            iso.write_bytes(b"second")
            self.assertEqual(find_disc(iso), imported / "disc")
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"second")
            self.assertEqual(json.loads((imported / "receipt.json").read_text())["iso_sha256"],
                             sha256_of(b"second"))
            self.assertFalse((private / "imported-disc.new").exists())

    def test_unsupported_iso_keeps_the_import(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"first"): {"suffix": ""}}):
            private = Path(folder) / "private"
            imported = private / "imported-disc"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"first")
            self.assertEqual(find_disc(iso), imported / "disc")

            iso.write_bytes(b"unwanted")
            with self.assertRaisesRegex(ValueError, r"Europe 3.2 and DOA3\+\+ 1.46a only"):
                find_disc(iso)
            self.assertFalse((private / "imported-disc.new").exists())
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"first")
            self.assertEqual(json.loads((imported / "receipt.json").read_text())["iso_sha256"],
                             sha256_of(b"first"))

    def test_failed_extraction_keeps_the_import(self):
        def broken(iso, output, tool, iso_sha256):
            (output / "disc").mkdir(parents=True)
            raise OSError("unreadable image")

        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"first"): {"suffix": ""}}):
            private = Path(folder) / "private"
            imported = private / "imported-disc"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"first")
            self.assertEqual(find_disc(iso), imported / "disc")

            iso.write_bytes(b"broken")
            with patch.object(build_game, "extract", side_effect=broken):
                with self.assertRaisesRegex(OSError, "unreadable image"):
                    find_disc(iso)
            self.assertFalse((private / "imported-disc.new").exists())
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"first")
            self.assertEqual(json.loads((imported / "receipt.json").read_text())["iso_sha256"],
                             sha256_of(b"first"))

    def test_failed_rename_restores_the_import(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"first"): {"suffix": ""},
                                                      sha256_of(b"second"): {"suffix": ""}}):
            private = Path(folder) / "private"
            imported = private / "imported-disc"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"first")
            self.assertEqual(find_disc(iso), imported / "disc")

            iso.write_bytes(b"second")
            with patch.object(build_game, "rename_retrying", side_effect=staging_locked):
                with self.assertRaisesRegex(PermissionError, "locked by a scan"):
                    find_disc(iso)
            self.assertFalse((private / "imported-disc.new").exists())
            self.assertFalse((private / "imported-disc.old").exists())
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"first")

    def test_leftover_import_is_put_back(self):
        # A run that died between the renames left the only import at imported-disc.old.
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {sha256_of(b"first"): {"suffix": ""},
                                                      sha256_of(b"second"): {"suffix": ""}}):
            private = Path(folder) / "private"
            imported = private / "imported-disc"
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"first")
            find_disc(iso)
            imported.rename(private / "imported-disc.old")

            iso.write_bytes(b"second")
            with patch.object(build_game, "rename_retrying", side_effect=staging_locked):
                with self.assertRaisesRegex(PermissionError, "locked by a scan"):
                    find_disc(iso)
            self.assertEqual((imported / "disc" / "default.xbe").read_bytes(), b"first")
            self.assertFalse((private / "imported-disc.old").exists())

    def test_locked_staging_keeps_the_real_error(self):
        real_rmtree = build_game.shutil.rmtree

        def locked(path, ignore_errors=False):
            if Path(path).name == "imported-disc.new" and not ignore_errors:
                raise PermissionError("staging locked")
            return real_rmtree(path, ignore_errors=ignore_errors)

        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "extract", side_effect=fake_extract), \
                patch.object(build_game, "VERSIONS", {}), \
                patch.object(build_game.shutil, "rmtree", side_effect=locked):
            iso = Path(folder) / "doa3.iso"
            iso.write_bytes(b"unwanted")
            with self.assertRaisesRegex(ValueError, r"Europe 3.2 and DOA3\+\+ 1.46a only"):
                find_disc(iso)

    def test_closed_stdin_installs_movies(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch("sys.stdin.isatty", return_value=True), patch("builtins.input", side_effect=EOFError):
            self.assertTrue(build_game.ask_movies(None))

    def test_locked_play_disc_rename_is_retried(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game.time, "sleep") as sleep:
            disc = Path(folder) / "disc"
            disc.mkdir()
            (disc / "default.xbe").write_bytes(b"xbe")
            rename = Path.rename
            calls = []

            def locked_once(self, target):
                calls.append(self)
                if len(calls) == 1:
                    raise PermissionError("scanning")
                return rename(self, target)

            with patch.object(Path, "rename", locked_once):
                prepare_play_disc(disc, movies=True)
            self.assertEqual(len(calls), 2)
            sleep.assert_called_once()
            self.assertEqual((Path(folder) / "private" / "play-disc" / "default.xbe").read_bytes(), b"xbe")


class BuildRecordTests(unittest.TestCase):
    def test_each_version_keeps_its_own_runner_folder(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            self.assertEqual(runner_dir({"suffix": ""}), root / "build" / "recomp-program")
            self.assertEqual(runner_dir({"suffix": "-jp"}), root / "build" / "recomp-program-jp")
            self.assertEqual(runner_dir({"suffix": "-eur"}), root / "build" / "recomp-program-eur")

    def test_cache_made_in_another_folder_is_moved(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder) / "build"
            build.mkdir()
            for made_in, moved in ((build, False), (Path(folder) / "old" / "build", True)):
                (build / "CMakeCache.txt").write_text(f"CMAKE_CACHEFILE_DIR:INTERNAL={made_in.as_posix()}\n")
                self.assertEqual(build_game.cache_moved(build), moved)

    def test_installed_list_keeps_every_version_most_recent_last(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            (root / "private").mkdir()
            jp = runner_dir({"suffix": "-jp"})
            usa = runner_dir({"suffix": ""})
            record_install("Japan 3.1", "play-disc-jp", "default.xbe", jp)
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual((record["version"], record["play_disc"], record["xbe"]),
                             ("Japan 3.1", "play-disc-jp", "default.xbe"), "the top-level keys stay the last build")
            self.assertEqual(record["installed"], [{"version": "Japan 3.1", "play_disc": "play-disc-jp",
                                                    "xbe": "default.xbe", "build_dir": "build/recomp-program-jp"}])

            record_install("USA 3.0", "play-disc", "default.xbe", usa)
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual(record["version"], "USA 3.0")
            self.assertEqual([each["version"] for each in record["installed"]], ["Japan 3.1", "USA 3.0"])
            self.assertEqual([each["build_dir"] for each in record["installed"]],
                             ["build/recomp-program-jp", "build/recomp-program"])

            # Rebuilding a version updates its entry and moves it to the end, without
            # replacing the others.
            record_install("Japan 3.1", "play-disc-jp", "default.xbe", jp)
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual([each["version"] for each in record["installed"]], ["USA 3.0", "Japan 3.1"])

    def test_the_release_zip_records_its_version_with_the_install(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            (root / "private").mkdir()
            (root / "VERSION").write_text("0.8.2\n", encoding="utf-8")
            record_install("USA 3.0", "play-disc", "default.xbe", runner_dir({"suffix": ""}))
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual((record["release"], record["installed"][0]["release"]), ("0.8.2", "0.8.2"))
            # A source checkout has no VERSION, so it records none and rebuilds by hand.
            (root / "VERSION").unlink()
            record_install("USA 3.0", "play-disc", "default.xbe", runner_dir({"suffix": ""}))
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertNotIn("release", record)
            self.assertNotIn("release", record["installed"][0])

    def test_old_record_becomes_the_first_install(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            (root / "private").mkdir()
            (root / "private" / "build.json").write_text(
                json.dumps({"version": "USA 3.0", "play_disc": "play-disc", "xbe": "default.xbe"}), encoding="utf-8")
            record_install("Japan 3.1", "play-disc-jp", "default.xbe", runner_dir({"suffix": "-jp"}))
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual([(each["version"], each["build_dir"]) for each in record["installed"]],
                             [("USA 3.0", "build/recomp-program"), ("Japan 3.1", "build/recomp-program-jp")])

    def test_a_build_drops_the_install_whose_runner_it_replaced(self):
        # Before the list, Japan 3.1 built into build/recomp-program, which is USA's
        # folder now; a USA build replaces that runner, so Japan must not stay listed there.
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            (root / "private").mkdir()
            (root / "private" / "build.json").write_text(
                json.dumps({"version": "Japan 3.1", "play_disc": "play-disc-jp", "xbe": "default.xbe"}), encoding="utf-8")
            record_install("USA 3.0", "play-disc", "default.xbe", runner_dir({"suffix": ""}))
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual([(each["version"], each["build_dir"]) for each in record["installed"]],
                             [("USA 3.0", "build/recomp-program")])

    def test_unreadable_record_starts_over(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)):
            root = Path(folder)
            (root / "private").mkdir()
            (root / "private" / "build.json").write_text("{not json", encoding="utf-8")
            record_install("USA 3.0", "play-disc", "default.xbe", runner_dir({"suffix": ""}))
            record = json.loads((root / "private" / "build.json").read_text(encoding="utf-8"))
            self.assertEqual([each["version"] for each in record["installed"]], ["USA 3.0"])

    def test_a_record_without_a_list_is_one_install(self):
        self.assertEqual(installed_versions({}), [{"version": "USA 3.0", "play_disc": "play-disc",
                                                   "xbe": "default.xbe", "build_dir": "build/recomp-program"}])
        self.assertEqual(installed_versions({"version": "Japan 3.1", "play_disc": "play-disc-jp"}),
                         [{"version": "Japan 3.1", "play_disc": "play-disc-jp",
                           "xbe": "default.xbe", "build_dir": "build/recomp-program"}])
        listed = [{"version": "USA 3.0", "play_disc": "play-disc", "xbe": "default.xbe",
                   "build_dir": "build/recomp-program"}]
        self.assertEqual(installed_versions({"version": "USA 3.0", "installed": listed}), listed)


class ProgramReuseTests(unittest.TestCase):
    def test_a_program_is_reused_only_from_the_same_recipe_and_unchanged(self):
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            (work / "generated").mkdir()
            for name in ("recomp_0000.c", "recomp_dispatch.c", "recomp_funcs.h"):
                (work / "generated" / name).write_text("int x;\n")
            manifest, ebp = build_game.program_manifest(work / "generated")
            recipe = {"xbe_sha256": "a"}
            receipt = work / "receipt.json"
            receipt.write_text(json.dumps({"recipe": recipe, "manifest_sha256": manifest, "ebp_count": ebp}))
            self.assertEqual(build_game.reusable_program([work], recipe, (manifest, ebp)), work)
            self.assertIsNone(build_game.reusable_program([work], {"xbe_sha256": "b"}, (manifest, ebp)))
            self.assertIsNone(build_game.reusable_program([work], dict(recipe, capstone="0.0"), (manifest, ebp)))
            # A program the build would reject for this disc is lifted again, not reused.
            self.assertIsNone(build_game.reusable_program([work], recipe, ("0" * 64, 0)))
            self.assertEqual(build_game.reusable_program([work], recipe, (manifest, ebp)), work)
            # A changed chunk, a receipt that is no receipt, and a missing one are all lifted again.
            (work / "generated" / "recomp_0000.c").write_text("int y;\n")
            self.assertIsNone(build_game.reusable_program([work], recipe, (manifest, ebp)))
            (work / "generated" / "recomp_0000.c").write_text("int x;\n")
            receipt.write_text("[]")
            self.assertIsNone(build_game.reusable_program([work], recipe, (manifest, ebp)))
            receipt.unlink()
            self.assertIsNone(build_game.reusable_program([work], recipe, (manifest, ebp)))

    def test_the_recipe_covers_the_manual_functions_and_forwards(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            xbe = root / "default.xbe"
            xbe.write_bytes(b"xbe")
            recipe_dir = root / "recipe"
            recipe_dir.mkdir()
            manual = recipe_dir / "manual_functions.json"
            manual.write_text("{}")
            forwards = root / "program_forwards.c"
            forwards.write_text("")
            with patch.object(build_game, "lifter_revision", return_value="abc"):
                recipe = build_game.program_recipe(xbe, b"[]", recipe_dir, forwards)
                manual.write_text('{"a": 1}')
                manual_changed = build_game.program_recipe(xbe, b"[]", recipe_dir, forwards)
                forwards.write_text("int x;\n")
                forwards_changed = build_game.program_recipe(xbe, b"[]", recipe_dir, forwards)
            self.assertEqual(recipe["lifter_commit"], "abc")
            self.assertNotEqual(recipe["manual_functions_sha256"], manual_changed["manual_functions_sha256"])
            self.assertNotEqual(manual_changed["forwards_sha256"], forwards_changed["forwards_sha256"])

    def test_an_edited_lifter_checks_out_is_marked(self):
        with tempfile.TemporaryDirectory() as folder:
            lifter = Path(folder) / "lifter"
            (lifter / ".git").mkdir(parents=True)
            answers = {"rev-parse": "abc\n", "status": "\n", "diff": b"", "ls-files": b""}

            def git(args, **kwargs):
                return answers[args[1]]
            with patch.object(build_game, "LIFTER", lifter), \
                    patch.object(build_game.subprocess, "check_output", side_effect=git):
                self.assertEqual(build_game.lifter_revision(), "abc")
                answers["status"] = " M tools/recomp.py\n"
                answers["diff"] = b"-old\n+new\n"
                edited = build_game.lifter_revision()
                self.assertTrue(edited.startswith("abc+"), edited)
                answers["diff"] = b"-old\n+other\n"
                self.assertNotEqual(build_game.lifter_revision(), edited)
                answers["status"] += "?? tools/new.py\n"
                answers["ls-files"] = b"tools/new.py\0"
                (lifter / "tools").mkdir()
                (lifter / "tools" / "new.py").write_bytes(b"one")
                with_new = build_game.lifter_revision()
                (lifter / "tools" / "new.py").write_bytes(b"two")
                self.assertNotEqual(build_game.lifter_revision(), with_new)

    def test_a_reused_program_builds_over_the_previous_logs(self):
        class FakeProcess:
            def __init__(self, *args, **kwargs):
                self.stdout = iter(())

            def __enter__(self):
                return self

            def __exit__(self, *error):
                return False

            def wait(self):
                return 0

        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "private").mkdir()
            (root / "tools" / "doa3").mkdir(parents=True)
            (root / "tools" / "doa3" / "functions.json.gz").write_bytes(gzip.compress(b"[]"))
            work = root / "private" / "program-abcdef12"
            (work / "generated").mkdir(parents=True)
            for name in ("recomp_0000.c", "recomp_dispatch.c", "recomp_funcs.h"):
                (work / "generated" / name).write_text("int x;\n")
            (work / "configure.log").write_bytes(b"old configure\n")
            (work / "build.log").write_bytes(b"old build\n")
            manifest, ebp = build_game.program_manifest(work / "generated")
            recipe = {"xbe_sha256": "a"}
            (work / "receipt.json").write_text(json.dumps(
                {"recipe": recipe, "manifest_sha256": manifest, "ebp_count": ebp}))
            disc = root / "user-disc"
            disc.mkdir()
            xbe = disc / "default.xbe"
            xbe.write_bytes(b"xbe")
            version = {"name": "USA 3.0", "recipe": "doa3", "forwards": "program_forwards.c",
                       "jp": False, "eur": False, "suffix": "", "program": manifest, "ebp": ebp}
            with patch.object(build_game, "ROOT", root), patch("build_game.sys.platform", "linux"), \
                    patch.object(build_game, "check_tools"), patch.object(build_game, "find_disc", return_value=disc), \
                    patch.object(build_game, "disc_version", return_value=(xbe, version)), \
                    patch.object(build_game, "prepare_play_disc"), patch.object(build_game, "program_recipe",
                                                                                 return_value=recipe), \
                    patch.object(build_game, "linux_compilers", return_value=None), \
                    patch.object(build_game, "available_memory", return_value=None), \
                    patch("extract_iso.subprocess.Popen", FakeProcess), patch("builtins.print"):
                build_game.build(disc, movies=True, costumes=False)
            self.assertEqual((work / "configure.log").read_bytes(), b"")
            self.assertEqual((work / "build.log").read_bytes(), b"")
            self.assertEqual([folder.name for folder in (root / "private").glob("program-*")], [work.name],
                             "the program was reused, not lifted again")

    def test_unchanged_generated_files_keep_their_time(self):
        # A reused program's files stay untouched, so the runtime sources stay current.
        with tempfile.TemporaryDirectory() as folder:
            generated = Path(folder)
            SECOND = 1_000_000_000  # Windows keeps 100 ns steps; 1 ns reads back as 0
            kept, converted = generated / "recomp_0000.c", generated / "recomp_0001.c"
            kept.write_bytes(b"a\r\nb\r\n")
            converted.write_bytes(b"a\nb\n")
            os.utime(kept, ns=(SECOND, SECOND))
            os.utime(converted, ns=(SECOND, SECOND))
            with patch("build_game.sys.platform", "darwin"):
                build_game.use_windows_newlines(generated)
            self.assertEqual(kept.stat().st_mtime_ns, SECOND)
            self.assertEqual(converted.read_bytes(), b"a\r\nb\r\n")
            self.assertNotEqual(converted.stat().st_mtime_ns, SECOND)

    def test_a_release_without_git_takes_the_lifter_pin(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "tools" / "lifter").mkdir(parents=True)
            (root / "public-export.json").write_text(json.dumps(
                {"gitlinks": [{"path": "tools/xboxrecomp", "commit": "abc"}]}), encoding="utf-8")
            with patch.object(build_game, "ROOT", root), patch.object(build_game, "LIFTER", root / "tools" / "lifter"):
                self.assertEqual(build_game.lifter_revision(), "abc")


class BuildJobsTests(unittest.TestCase):
    def test_windows_runs_one_job_per_4_gb_and_at_least_4(self):
        for cores, gigabytes, jobs in ((16, 64, 16), (16, 32, 8), (16, 16, 4), (16, 0, 4), (2, 64, 2), (8, 64, 8)):
            with self.subTest(cores=cores, gigabytes=gigabytes), patch.object(os, "cpu_count", return_value=cores),                     patch.object(build_game, "physical_memory", return_value=gigabytes << 30):
                self.assertEqual(build_game.windows_jobs(), jobs)


class WindowsToolsTests(unittest.TestCase):
    def test_download_is_verified_and_unpacked_once(self):
        with tempfile.TemporaryDirectory() as folder:
            with zipfile.ZipFile(Path(folder) / "tool.zip", "w") as contents:
                contents.writestr("tool-1.0-x86_64/bin/tool.exe", b"tool")
            zipped = (Path(folder) / "tool.zip").read_bytes()

        def fake_download(url, path):
            Path(path).write_bytes(zipped)

        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch("urllib.request.urlretrieve", side_effect=fake_download) as download, \
                patch("builtins.print"):
            private = Path(folder) / "private"
            home = private / "tool-1.0"
            with patch.object(build_game, "WINDOWS_TOOLS", [("tool-1.0", "tool.exe", "https://x/tool.zip", "0" * 64)]), \
                    self.assertRaisesRegex(ValueError, "pinned SHA-256"):
                build_game.windows_tools()
            self.assertEqual(list(private.iterdir()), [], "a rejected download leaves nothing")
            with patch.object(build_game, "WINDOWS_TOOLS",
                              [("tool-1.0", "tool.exe", "https://x/tool.zip", sha256_of(zipped))]):
                self.assertEqual(build_game.windows_tools(), [home / "bin"])
                self.assertEqual((home / "bin" / "tool.exe").read_bytes(), b"tool")
                self.assertEqual(list(private.iterdir()), [home])
                self.assertEqual(build_game.windows_tools(), [home / "bin"])
            self.assertEqual(download.call_count, 2, "an unpacked toolchain is reused")


class CostumeTests(unittest.TestCase):
    def test_each_character_gets_only_the_room_its_menu_has(self):
        offered = [(name, name) for name in [f"kas{n:02}" for n in range(70)] + [f"aya{n:02}" for n in range(5, 13)]
                   + ["zac04", "kas17", "alp01"]]
        # The menu holds 64 save costumes, and Kasumi's 2 Booster costumes keep their place;
        # one of Ayane's is present; alp is no character the game reads.
        picked = build_game.pick_costumes(offered, {"kasA0", "kasA1", "aya05", "SaveMeta"})
        self.assertEqual([name for name, _ in picked],
                         [f"kas{n:02}" for n in range(62)] + [f"aya{n:02}" for n in range(6, 13)] + ["zac04"])

    def test_packs_are_installed_once_and_a_bad_pack_is_skipped(self):
        archive = tempfile.SpooledTemporaryFile()
        with zipfile.ZipFile(archive, "w") as contents:
            for name in ["aya05.xpr", "aya05.cat", "aya07-nobow.xpr", "aya07-nobow.cat", "kas17.xpr", "aya.jpg"]:
                contents.writestr("pack/" + name, name)
        archive.seek(0)
        zipped = archive.read()

        def fake_download(page, path):
            if page == "bad":
                raise http.client.IncompleteRead(b"")  # a dropped download, not an OSError
            path.write_bytes(zipped)

        # The bad pack comes first, so the good one must not trip over its staging folder.
        with tempfile.TemporaryDirectory() as folder, patch.object(build_game, "ROOT", Path(folder)), \
                patch.object(build_game, "COSTUME_PACKS", [("Bad", "bad", sha256_of(zipped)),
                                                           ("Good", "good", sha256_of(zipped))]), \
                patch.object(build_game, "download_mediafire", side_effect=fake_download) as download, \
                patch("builtins.print"):
            storage = Path(folder) / "private" / "play-disc" / ".recomp-storage"
            saves = storage / "partition1" / "TDATA" / "54430001"
            build_game.install_costumes("play-disc")
            # The variant is not a name the game loads, and kas17 has no .cat.
            self.assertEqual(sorted(file.name for file in saves.iterdir()), ["aya05.cat", "aya05.xpr"])
            self.assertEqual((storage / "costume-packs.txt").read_text(encoding="utf-8"), "good\n")
            self.assertFalse((Path(folder) / "private" / "costume-packs.tmp").exists())
            (saves / "aya05.xpr").unlink()
            (saves / "aya05.cat").unlink()
            build_game.install_costumes("play-disc")
            self.assertEqual(list(saves.iterdir()), [], "a deleted costume stays deleted")
            self.assertEqual([call.args[0] for call in download.call_args_list], ["bad", "good", "bad"])


class LinuxBuildTests(unittest.TestCase):
    def test_jobs_fit_every_chunk_in_free_memory(self):
        gib = 1 << 30
        self.assertEqual(build_game.build_jobs(True, cpus=16, memory=24 * gib), 16)
        self.assertEqual(build_game.build_jobs(False, cpus=16, memory=24 * gib), 12)
        self.assertEqual(build_game.build_jobs(True, cpus=8, memory=6 * gib + gib // 2), 6)
        self.assertEqual(build_game.build_jobs(False, cpus=8, memory=gib), 1)
        self.assertEqual(build_game.build_jobs(True, cpus=16, memory=None), 4)

    def test_cache_naming_another_compiler_is_dropped(self):
        with tempfile.TemporaryDirectory() as folder:
            cache = Path(folder) / "CMakeCache.txt"
            for cached, compiler, kept in (("STRING=/usr/bin/clang", "/usr/bin/clang", True),
                                           ("STRING=/usr/bin/clang", "/usr/bin/gcc", False),
                                           ("FILEPATH=/usr/bin/cc", "/usr/bin/clang", False),
                                           ("FILEPATH=/usr/bin/cc", None, True)):
                cache.write_text(f"CMAKE_C_COMPILER:{cached}\nCMAKE_C_COMPILER_AR:FILEPATH=/usr/bin/ar\n")
                build_game.drop_stale_cache(Path(folder), compiler)
                self.assertEqual(cache.is_file(), kept, (cached, compiler))

    def test_free_memory_stays_within_a_container_limit(self):
        files = {"/proc/meminfo": "MemTotal: 32000000 kB\nMemAvailable: 24000000 kB\n",
                 "/sys/fs/cgroup/memory.max": "8000000000\n", "/sys/fs/cgroup/memory.current": "2000000000\n"}

        def fake_open(path, *args, **kwargs):
            if path not in files:
                raise FileNotFoundError(path)
            return io.StringIO(files[path])
        with patch("builtins.open", fake_open):
            self.assertEqual(build_game.available_memory(), 6000000000)
            files["/sys/fs/cgroup/memory.stat"] = "anon 1000000000\ninactive_file 1500000000\n"
            self.assertEqual(build_game.available_memory(), 7500000000)  # page cache the kernel can drop
            files["/sys/fs/cgroup/memory.max"] = "max\n"
            self.assertEqual(build_game.available_memory(), 24000000 * 1024)

    def test_linux_prefers_clang_unless_the_environment_names_a_compiler(self):
        tools = {"clang": "/usr/bin/clang", "clang++": "/usr/bin/clang++"}
        with patch.dict("build_game.os.environ", {}, clear=True):
            with patch("build_game.shutil.which", side_effect=tools.get):
                self.assertEqual(build_game.linux_compilers(), ("/usr/bin/clang", "/usr/bin/clang++"))
            with patch("build_game.shutil.which", side_effect={"clang": "/usr/bin/clang"}.get):
                self.assertIsNone(build_game.linux_compilers())
        with patch.dict("build_game.os.environ", {"CC": "gcc"}, clear=True), \
                patch("build_game.shutil.which", side_effect=tools.get):
            self.assertIsNone(build_game.linux_compilers())


class BuildToolTests(unittest.TestCase):
    """A host missing a build tool refuses before the long disc import."""

    def test_steamos_stops_before_the_import_and_names_the_container_script(self):
        with patch("build_game.sys.platform", "linux"), patch("build_game.on_steamos", return_value=True), \
                patch("build_game.find_disc") as find_disc, self.assertRaisesRegex(ValueError, "build_steamdeck.sh"):
            build_game.build(Path("disc.iso"))
        find_disc.assert_not_called()

    def test_missing_cmake_stops_before_the_import(self):
        with patch("build_game.sys.platform", "linux"), patch("build_game.on_steamos", return_value=False), \
                patch("build_game.shutil.which", return_value=None), \
                patch("build_game.find_disc") as find_disc, self.assertRaisesRegex(ValueError, "CMake"):
            build_game.build(Path("disc.iso"))
        find_disc.assert_not_called()

    def test_pipless_python_stops_before_the_import(self):
        with patch("build_game.sys.platform", "linux"), patch("build_game.on_steamos", return_value=False), \
                patch("build_game.shutil.which", return_value="/usr/bin/tool"), \
                patch.dict("sys.modules", {"capstone": None}), \
                patch("build_game.importlib.util.find_spec", return_value=None), \
                patch("build_game.find_disc") as find_disc, self.assertRaisesRegex(ValueError, "has no pip"):
            build_game.build(Path("disc.iso"))
        find_disc.assert_not_called()

    def test_windows_uses_the_tools_its_build_downloads(self):
        capstone = type("capstone", (), {"__version__": build_game.CAPSTONE})
        with patch("build_game.sys.platform", "win32"), patch("build_game.shutil.which", return_value=None), \
                patch.dict("sys.modules", {"capstone": capstone}):
            build_game.check_tools()  # no CMake or Ninja from PATH, and no install attempt


if __name__ == "__main__":
    unittest.main()
