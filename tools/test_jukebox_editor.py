# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the editor's persistence and archive checks without opening a window."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

import import_soundtrack
from package_test import CSC

SOURCE = Path(__file__).with_name("jukebox_editor.cs")

HARNESS = r'''
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.Serialization;
using System.Text;
using System.Windows.Forms;
static class EditorChecks
{
    const BindingFlags Static = BindingFlags.NonPublic | BindingFlags.Static;
    const BindingFlags Instance = BindingFlags.NonPublic | BindingFlags.Instance;
    static object Call(string name, params object[] args)
    {
        return typeof(JukeboxEditor).GetMethod(name, Static).Invoke(null, args);
    }
    static object Run(JukeboxEditor editor, string name, params object[] args)
    {
        return typeof(JukeboxEditor).GetMethod(name, Instance).Invoke(editor, args);
    }
    static object Get(object target, string name)
    {
        return typeof(JukeboxEditor).GetField(name, Instance).GetValue(target);
    }
    static void Set(object target, string name, object value)
    {
        typeof(JukeboxEditor).GetField(name, Instance).SetValue(target, value);
    }
    static void Be32(byte[] b, int at, uint v)
    {
        b[at] = (byte)(v >> 24); b[at + 1] = (byte)(v >> 16); b[at + 2] = (byte)(v >> 8); b[at + 3] = (byte)v;
    }
    // A synthetic bgm.afs like DOA3's: an ADX header of the given samples per entry, and no name table.
    static byte[] Archive(uint[] samples)
    {
        int count = samples.Length, entry = 0x800;
        byte[] data = new byte[entry + 0x800 * count];
        Array.Copy(new byte[] {65,70,83,0}, data, 4);
        BitConverter.GetBytes((uint)count).CopyTo(data, 4);
        for (int i = 0; i < count; ++i)
        {
            BitConverter.GetBytes((uint)(entry + 0x800 * i)).CopyTo(data, 8 + 8 * i);
            BitConverter.GetBytes(0x800u).CopyTo(data, 12 + 8 * i);
            int at = entry + 0x800 * i;
            data[at] = 0x80; data[at + 2] = 0x20; data[at + 4] = 3; data[at + 5] = 0x12;
            data[at + 6] = 4; data[at + 7] = 1;
            Be32(data, at + 8, 22050); Be32(data, at + 12, samples[i]);
        }
        return data;
    }
    static void Check(bool ok, [System.Runtime.CompilerServices.CallerLineNumber] int line = 0)
    {
        if (!ok) throw new Exception("Editor regression failed at harness line " + line);
    }
    static void Main()
    {
        string path = Path.GetFullPath("assignments.txt");
        Call("AtomicText", path, "01\tDOA3\told.adx\n02\tDOA4\tgame.adx\n03\tDOA3\tclear.adx\n");
        var picks = new Dictionary<string, string> { {"01", "DOA4\tedited.adx"}, {"02", "DOA3\tstale.adx"} };
        var merged = (Dictionary<string, string>)Call("MergeAssignments", path, picks, new[] {"01", "03"});
        Check(merged["01"] == "DOA4\tedited.adx" && merged["02"] == "DOA4\tgame.adx" && !merged.ContainsKey("03"));
        Check((string)Call("RecordText", "one\r\ntwo\tthree = four") == "one  two three = four");

        // A save keeps the player's own lines and only rewrites the records it knows.
        string names = Path.GetFullPath("names.txt");
        Call("AtomicText", names, "# keep me\nalbum = Old Title\none.adx = Player One\nmystery = whatever\n");
        var named = new Album { Tab = "DOA3", Title = "Titles", Folder = "doa3" };
        named.Tracks.Add(new Track { File = "one.adx", Name = "One" });
        named.Tracks.Add(new Track { File = "two.adx", Name = "Two" });
        Call("MergeNames", names, named);
        string mergedNames = File.ReadAllText(names);
        Check(mergedNames.Contains("# keep me") && mergedNames.Contains("mystery = whatever"));
        Check(mergedNames.Contains("album = Titles"));
        Check(mergedNames.Contains("one.adx = One") && mergedNames.Contains("two.adx = Two"));
        Call("MergeNames", names, named);
        Check(File.ReadAllText(names) == mergedNames);
        Directory.CreateDirectory("fresh");
        string fresh = Path.GetFullPath("fresh/names.txt");
        Call("MergeNames", fresh, named);
        Check(File.ReadAllText(fresh).Contains("album = Titles") && File.ReadAllText(fresh).Contains("two.adx = Two"));

        // Saving assignments keeps the player's comments and writes the header once.
        string assignments = Path.GetFullPath("kept-assignments.txt");
        Call("AtomicText", assignments, "# The Jukebox's assignments: the game's music slot<TAB>album<TAB>track file. Set in game.\n# mine\n00\tDOA3\tx.adx\n");
        var kept = new Dictionary<string, string> { { "05", "DOA4\ty.adx" } };
        string saved = (string)Call("AssignmentText", assignments, kept);
        Check(saved.Contains("# mine\n") && saved.Contains("05\tDOA4\ty.adx\n") && !saved.Contains("00\tDOA3"));
        Check(saved.IndexOf("# The Jukebox's assignments") == saved.LastIndexOf("# The Jukebox's assignments"));

        // Two tracks can share a name: the chosen row keeps its track, not the last matching text.
        var picker = (JukeboxEditor)FormatterServices.GetUninitializedObject(typeof(JukeboxEditor));
        var shared = new Album { Tab = "DOA4", Title = "Dead or Alive 4", Folder = "doa4" };
        shared.Tracks.Add(new Track { File = "a.adx", Name = "Same" });
        shared.Tracks.Add(new Track { File = "b.adx", Name = "Same" });
        var music = new List<Track> { new Track { File = "07", Name = "Game Theme" } };
        Set(picker, "albums", new List<Album> { shared });
        Set(picker, "music", music);
        Set(picker, "assigned", new Dictionary<string, string>());
        Set(picker, "editedSlots", new HashSet<string>());
        var slots = new DataGridView();
        slots.Columns.Add(new DataGridViewTextBoxColumn());
        Type choice = typeof(JukeboxEditor).GetNestedType("Choice", BindingFlags.NonPublic);
        slots.Columns.Add(new DataGridViewComboBoxColumn { ValueType = choice });
        Set(picker, "slots", slots);
        Run(picker, "BuildSlots");
        object chosen = null;
        foreach (object item in ((DataGridViewComboBoxColumn)slots.Columns[1]).Items)
        {
            var track = (Track)choice.GetField("Track").GetValue(item);
            if (track != null && track.File == "a.adx") chosen = item;
        }
        Check(chosen != null && Convert.ToString(chosen) == (string)Call("TrackLabel", shared, shared.Tracks[0]));
        string label = Convert.ToString(slots.Rows[0].Cells[0].Value);
        Check(slots.Rows.Count > 0 && label.StartsWith("Slot 07") && label.EndsWith("Game Theme"));
        slots.Rows[0].Cells[1].Value = chosen;
        Run(picker, "SlotEdited", null, new DataGridViewCellEventArgs(1, 0));
        Check(((Dictionary<string, string>)Get(picker, "assigned"))["07"] == "DOA4\ta.adx");

        using (var locked = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            bool failed = false;
            try { Call("AtomicText", path, "partial"); }
            catch (TargetInvocationException) { failed = true; }
            Check(failed);
        }
        Check(File.ReadAllText(path).Contains("game.adx"));
        Check(Directory.GetFiles(".", "*.tmp.*").Length == 0);
        Call("AtomicText", path, "complete");
        Check(File.ReadAllText(path) == "complete");

        // bgm.afs has no names: each entry is its number, named from the game's own list. A
        // corrupt table is no music, and a one-sample filler is not a track.
        Directory.CreateDirectory("disc");
        foreach (uint count in new uint[] {0, 0xffffffff, 4097, 1})
        {
            byte[] bytes = new byte[24];
            Array.Copy(new byte[] {65,70,83,0}, bytes, 4);
            Array.Copy(BitConverter.GetBytes(count), 0, bytes, 4, 4);
            File.WriteAllBytes("disc/bgm.afs", bytes);
            Check(((List<Track>)Call("ReadArchive", Path.GetFullPath("disc/bgm.afs"))).Count == 0);
        }
        File.WriteAllBytes("disc/bgm.afs", Archive(new uint[] {44100, 1, 44100}));
        var entries = (List<Track>)Call("ReadArchive", Path.GetFullPath("disc/bgm.afs"));
        Check(entries.Count == 2 && entries[0].File == "00" && entries[0].Name == "Kasumi");
        Check(entries[1].File == "02" && entries[1].Name == "Gen Fu" && entries[1].Offset == 0x1800);

        // A USA disc stops at 25 songs; a Japanese one adds the 26th, and the editor offers it.
        var usa = new uint[25];
        for (int i = 0; i < usa.Length; ++i) usa[i] = 44100;
        var japan = new uint[26];
        for (int i = 0; i < japan.Length; ++i) japan[i] = 44100;
        Directory.CreateDirectory("usa");
        Directory.CreateDirectory("japan");
        File.WriteAllBytes("usa/bgm.afs", Archive(usa));
        File.WriteAllBytes("japan/bgm.afs", Archive(japan));
        var editor = (JukeboxEditor)FormatterServices.GetUninitializedObject(typeof(JukeboxEditor));
        Set(editor, "music", new List<Track>());
        Set(editor, "discs", new List<string> { Path.GetFullPath("usa") });
        var game = (Album)Run(editor, "LoadGame");
        Check(game.Tab == "GAME" && game.Folder == null && game.Tracks.Count == 25);
        Check(game.Tracks[24].File == "24" && game.Tracks[24].Name == "Nine Lives (Aerosmith)");
        Check(((List<Track>)Get(editor, "music")).Count == 25);
        Set(editor, "discs", new List<string> { Path.GetFullPath("usa"), Path.GetFullPath("japan") });
        game = (Album)Run(editor, "LoadGame");
        Check(game.Tracks.Count == 26 && game.Tracks[25].File == "25" && game.Tracks[25].Name == "Staff Roll");
        Check(game.Tracks[0].Path.EndsWith(Path.Combine("usa", "bgm.afs")));
        Check(game.Tracks[25].Path.EndsWith(Path.Combine("japan", "bgm.afs")));
        Run(editor, "ApplyNames", game); // the game's own names are fixed: no names.txt to read
        Check(game.Title == "Dead or Alive 3");

        // The known folders keep their tabs; doaxbv is DOAX.
        Directory.CreateDirectory("jukebox");
        Set(editor, "jukebox", Path.GetFullPath("jukebox"));
        foreach (var pair in new[] { new[] {"doa2u", "DOA2U"}, new[] {"doa1u", "DOA1U"}, new[] {"doa3", "DOA3"},
            new[] {"doa4", "DOA4"}, new[] {"doaxbv", "DOAX"} })
        {
            Directory.CreateDirectory("jukebox/" + pair[0]);
            File.WriteAllText("jukebox/" + pair[0] + "/tracks.txt", "#title\tT\na.adx\t-2\t-2\tA\n", new UTF8Encoding(false));
            var known = (Album)Run(editor, "LoadFolder", pair[0]);
            Check(known != null && known.Tab == pair[1] && known.Title == "T" && known.Tracks.Count == 1);
        }

        // tracks.txt names files beside itself only, as the game's own reader holds.
        Directory.CreateDirectory("jukebox/bad");
        File.WriteAllText("jukebox/bad/tracks.txt",
            "#title\tBad\nok.adx\t-2\t-2\tOk\n../out.adx\t-2\t-2\tOut\n..\\out.adx\t-2\t-2\tUp\nsub/out.adx\t-2\t-2\tSub\nC:\\abs.adx\t-2\t-2\tAbs\n\t-2\t-2\tEmpty\n",
            new UTF8Encoding(false));
        var bad = (Album)Run(editor, "LoadFolder", "bad");
        Check(bad != null && bad.Title == "Bad" && bad.Tracks.Count == 1 && bad.Tracks[0].File == "ok.adx");
        Console.WriteLine("Editor persistence and archive checks passed");
    }
}
'''


class EditorTests(unittest.TestCase):
    def test_slot_names_match_the_importers_album(self):
        block = re.search(r"GameNames = \{(.*?)\};", SOURCE.read_text(encoding="utf-8"), re.S).group(1)
        self.assertEqual(re.findall(r'"([^"]+)"', block), import_soundtrack.DOA3_NAMES)

    @unittest.skipUnless(sys.platform == "win32" and CSC.is_file(), "uses the Windows C# compiler")
    def test_persistence_and_archives(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            harness = root / "checks.cs"
            harness.write_text(HARNESS, encoding="utf-8", newline="\n")
            exe = root / "checks.exe"
            compiled = subprocess.run(
                [str(CSC), "/nologo", "/target:exe", "/main:EditorChecks", f"/out:{exe}", str(SOURCE), str(harness)],
                capture_output=True, text=True)
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            checked = subprocess.run([str(exe)], cwd=root, capture_output=True, text=True)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)


if __name__ == "__main__":
    unittest.main()
