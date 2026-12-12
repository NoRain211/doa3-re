# DOA3 front end: modes, scenes and the select screens

How the front end picks a mode, which scene runs next and what the select
screens keep, as far as the ports need it. Addresses are USA 3.0 unless a
table names Japan 3.1 or Europe 3.2. The first sections were read in Ghidra
(decompiler and disassembly); the host hooks' sections, and every Japan and
Europe address, were read from disassembly of the three XBEs side by side
(same branches, constants and field offsets). None of it has been played
through.

## Modes

The front end keeps its state in one context at `0x008610e0`:

| Field | Address | Meaning |
|---|---|---|
| mode | `+0x1d8` (`0x008612b8`) | chosen mode, `u32` |
| scene | `+0x1cd` (`0x008612ad`) | running scene |
| previous scene | `+0x1ce` | for the transition |
| next scene | `+0x1cf` | for the transition |
| menu cursor | `+0x1dc` | position in the main menu |

Availability is one `int` per mode at `0x008613a8`, indices 0 to 0xe; `2`
means the main menu lets the mode be chosen. `0x000cfce0` fills it once a
frame from the menu's update (`0x000d0060`): it counts the connected pads, one
`0x0009ee10(pad)` per slot (`0x000cef60()` is the same count elsewhere in the
front end), and leaves every mode at 2 except Versus (mode 5), which is 0 with
fewer than two pads and 2 otherwise. On a confirm the update reads
`0x008613a8[mode]` (`MOV ECX,[EAX*4+0x8613a8]` at `0x000d015a`) and, for
anything but 2, plays the refusal sound 0x29 and stays put.

The menu confirm (`0x000cf840`) turns the mode into the game mode with
`0x000cf160(mode)` and stores it in byte `0x0047e723`:

| mode | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 8 | 0xe | 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| game mode | 2 | 3 | 5 | 9 | 10 | 4 | 7 | 0xc | 0x13 | 8 |

So Versus (mode 5) runs as game mode 4. A mode the table does not name keeps
the default game mode 2.

## Scenes

`0x000cef80` runs the front end loop: it copies the scene to the context and
calls one update per scene from the table at `0x003691e0` (ten entries).
`0x000ce7d0(context, scene)` makes the transition. Scenes read so far:

| Scene | Update | Screen |
|---|---|---|
| 0 | `0x000d02a0` | main menu |
| 2 | `0x000d2650` | a select screen; see below |
| 3 | `0x000c6b10` | character select (its own file's name in the debug strings; the costume list draw `0x000ca540` is called from `0x000cd339`) |
| 4 | `0x000d1150` | stage select (its own file's name at `0x000d063c`, `0x000d0ef8`, `0x000d0f43`) |
| 5 | `0x000d2670` | two-choice screen, `0x000d11b0` |

The select enter is `0x000c4d00`: after resetting the select data it picks
the next scene from the mode and the pad count.

| Mode | Condition | Scene |
|---|---|---|
| 5 (Versus) | more than two pads | 1 (tag select) |
| 5 (Versus) | otherwise | 2 |
| 3 | more than one pad | 1 |
| 1, 2, 6 | — | 2 |
| 8 | — | 6 |
| any other | — | 0 (back to the main menu) |

Scene 2's input is `0x000d1d40` and `0x000d1ed0`. Both read the pad of one
side at a time. For mode 5 they read every connected pad and return without
acting unless at least two pads are connected; for every other mode they read
only the pad at `+0x230`. That single-pad path is what lets one controller
pick for more than one side in the modes that use it.

Scene 5's `0x000d11b0` toggles the byte at `+0x1e6` with Left/Right and, on A
or Start, sets the game mode from `0x000cf0e0(+0x1e6)` (`7` for either
choice) and advances `+0x160`.

The character select draws the chosen mode's label over the panel: it looks
the entry up with `0x000c7fc0(mode)` and draws the sprite at `+4` of the
12-byte main menu entry (`0x000cd390`).

## Stage select

The stage list is built by `0x000c7990(list)`: it copies the list's rows from
the table at `0x003683b4` (`first row`, `row count`, two bytes per list) into
`0x00860d90`, writes entry 14 after them, then stores the row count plus one at
`0x003683ba`. The tag flag `0x0048e612` forces list 1. `0x000c7a00(row)` maps
a row to its entry, `0x003682c0 + index * 0x10`, clamped to the row count.

| List | Rows | Stages |
|---|---|---|
| 0 | 0-8 | the nine stages that are not tag stages |
| 1 | 9-13 | the five tag stages |
| 2 | 0-13 | every entry |

The entries are fifteen, `0x10` bytes each, with three environment ids at
`+1` to `+3`. Entry 14 carries a 1 in `+0` and `0xff` ids; it is the row every
list ends with, and the confirm copies that `+0` byte to `+0x226`, which is
how the game marks a random pick. The lists above hold ids 52 to 72 only. The
day, night, evening, burning and storm environments - ids 0, 1, 3, 4, 10, 11,
15, 16, 26, 34, 35, 38 and 44 - are in no row, so no row can offer them as an
alternate: the modes that fix their own stage list pick them.

The stage cursor is the byte at context `+0x1ea`, the side that chooses is
`+0x22f`, and `0x000d0ec0` handles the row movement and the confirm. The
id-to-name table used by the debug output is at `0x003692b0` (`id`, name
pointer, eight bytes per id, ids 0 to 0x4d).

## Where a host hook sits

- the mode slots: `0x000cfce0` (fill), read back by the menu's update
  `0x000d0060`;
- the select gate: `0x000c4d00` (scene choice) and scene 2's input
  `0x000d1d40`/`0x000d1ed0`, which hold the pad count;
- the stage select: `0x000c7990` (list), `0x000c7a00` (row to entry),
  `0x000d0ec0` (movement and confirm);
- the character select: `0x000c6b10` (scene), `0x000cd390` (draw),
  `0x000ca540` (costume list draw) and the costume confirm `0x000c7200`.


## Host hooks

The runtime wraps these functions from each build's `program_forwards`
file. Every target is a function start in that build's lift.

### Versus against the CPU (`vs_cpu.c`)

| Hook | USA | Japan | Europe |
|---|---|---|---|
| mode-slot fill | `0x000cfce0` | `0x000d6c30` | `0x000d6cf0` |
| Normal/Tag input | `0x000d1d40` | `0x000d9390` | `0x000d9450` |
| its help line and two-pad warning | `0x000c9460` | `0x000ce800` | `0x000ce800` |
| match hand-off | `0x000ceb20` | `0x000d5570` | `0x000d5520` |
| fight stage label | `0x00052c20` | `0x00055c90` | `0x00055bb0` |
| round end | `0x00077ff0` | `0x00074a30` | `0x000748b0` |
| match end | `0x000711f0` | `0x00073870`, not a function | `0x000736f0`, not a function |
| battle start | `0x00077a30` | `0x00072fe0`, not a function | `0x00072e20`, not a function |
| result menu, AGAIN and CHARACTER SELECT | `0x00082780` | `0x00089000` | `0x00089150` |
| AGAIN's pick re-roll | `0x000ce2c0` | `0x000d5e40` | `0x000d5df0` |

Japan's and Europe's lifts merge the match end and the battle start into
the fight's state dispatcher (Japan `0x00072f50`, Europe `0x00072d90`), so
only USA binds these hooks. Japan and Europe take the Normal/Tag input's
context as stack argument 1 (USA: ESI); the help line keeps it in ESI. Their
Normal/Tag input accepts either owner byte `+0x234` or `+0x235` (USA:
`+0x230`), and their warning text id is `0x4c` (USA `0x48`).

| Data | USA | Japan | Europe |
|---|---|---|---|
| mode slots | `0x008613a8` | `0x009b7c88` | `0x00972ce8` |
| connected pads (bit per port) | `0x005e5ed0` | `0x0073c8c8` | `0x006f7928` |
| game mode | `0x0047e723` | `0x00596a33` | `0x00597473` |
| battle mode (the fight's copy) | `0x0048a528` | `0x005a2858` | `0x005a3298` |
| players (1 with two humans) | `0x0047e764` | `0x00596a74` | `0x005974b4` |
| CPU difficulty | `0x00479d24` | `0x00591fa4` | `0x005929e4` |
| Story difficulty | `0x00484d78` | `0x0059d088` | `0x0059dac8` |
| picks, five per side | `0x00484c34` | `0x0059cf44` | `0x0059d984` |
| their costumes | `0x0048a2f0` | `0x005a2620` | `0x005a3060` |
| side records, `0x68` bytes, `+0` human flag | `0x00484c48` | `0x0059cf58` | `0x0059d998` |
| select picks, five per side | `0x004705c4` | `0x00588838` | `0x00589278` |
| result menu's choice (1 AGAIN, 2 CHARACTER SELECT) | `0x0048a490` | `0x005a27c0` | `0x005a3200` |
| game mode a side's select returns to | `0x0048a2a4` | `0x005a25d4` | `0x005a3014` |
| owner side | `0x0048899f` | `0x005a0cd7` | `0x005a1717` |
| human sides (bit per side) | `0x00488984` | `0x005a0cbc` | `0x005a16fc` |
| tag flag | `0x0048e612` | `0x00c59866` | `0x00c148de` |
| front end context | `0x008610e0` | `0x009b79c0` | `0x00972a20` |

The character select's costume confirm (`0x000c7200`) stores a Random pick
as `0xff` in the select picks and the picks, with a 1 in its flag at
`0x0048a5c0` (five per side). The hand-off rolls every `0xff` pick
(`0x000c6100`: a random character and costume), which leaves the flag set.
AGAIN calls `0x000ce2c0` before the next fight: it wipes the select picks of
each side whose bit in the human sides is clear, then calls `0x000c6100`
per side, which in game modes 2, 3, 4, 5, 9 and 0xa also rolls every
flagged pick again. The battle start sets the human sides from each side
record's human flag. Against the CPU only one bit is set, so the CPU side
would get a new fighter on every AGAIN and a Random pick would not change;
the hook sets both bits for the call, as two players have, and the fight
then loads the re-rolled picks.

### Random CPU costumes (`cpu_costume.c`)

The CPU opponent's costume (cdecl select slot, opponent index; costume in
AL) is USA `0x00072130`, Japan `0x00076b30`, Europe `0x000769b0`. Its
helpers differ in calling convention: USA passes every argument on the
stack, Japan and Europe the slot in AL (EAX) and the tier in DL.

| | USA | Japan | Europe |
|---|---|---|---|
| costume by slot, tier, column | `0x000c81b0` | `0x000cd870` | `0x000cd910` |
| costume rows the select offers | `0x000c8140` | `0x000cd7c0` | `0x000cd860` |
| the arcade run's stage number | `0x0047e7cc` | `0x00596adc` | `0x0059751c` |
| its opponents, up to 19 | `0x00484d3c` | `0x0059d04c` | `0x0059da8c` |
| tiers earned, per character | `0x00487806` | `0x0059fb16` | `0x005a0556` |
| slot to character | `0x00309cb8` | `0x002ff868` | `0x00300268` |
| tiers, per slot | `0x0036806c` | `0x0029c70c` | `0x0029d11c` |
| each tier's column count, per slot | `0x003680f0` | `0x0029c790` | `0x0029d1a0` |

### Stage Select on Random (`stage_select.c`)

Every fresh entry opens Stage Select through the open (cdecl row) with row
2. The character select's return from a match passes the row it kept; its
call returns to USA `0x000c6e22`, Japan `0x000cadba`, Europe `0x000cae5a`.
Random's row is the list's row count, the second byte of its pair.

| | USA | Japan | Europe |
|---|---|---|---|
| open | `0x000d0d60` | `0x000d8470` | `0x000d8530` |
| row input and confirm | `0x000d0ec0` | `0x000d7930` | `0x000d79f0` |
| list builder | `0x000c7990` | `0x000cd620` (list in EAX) | `0x000cd6c0` |
| (first entry, row count) per list | `0x003683b4` | `0x0029ca54` | `0x0029d464` |
| row count of the list built | `0x003683ba` | `0x0029ca5a` | `0x0029d46a` |
| rows built | `0x00860d90` | `0x009b76c4` | `0x00972724` |
| entries | `0x003682c0` | `0x0029c960` | `0x0029d370` |
| Random confirmed, context offset | `+0x226` | `+0x22a` | `+0x22a` |

The confirm moves the context word `+0x14c` from 1 to 2. The row is still
`+0x1ea`, and a row's environment (0 to 2, an index into the entry's three
ids) is the context byte at the row's index. Japan and Europe's row input
takes the context in EDI (USA: EAX).

### Remembered picks (`select_memory.c`)

The context keeps a `0x38`-byte record per pad from `+0x10`: `+0` a costume
row per cursor, `+0x13` joined, `+0x14` the character, `+0x15` the costume,
`+0x16` the cursor, `+0x19` the fighters it has confirmed, `+0x1a` its side.
The record layout is the same on all three. Some context fields above
`+0x1ea` move on Japan and Europe, such as Random confirmed (`+0x226` to
`+0x22a`) and the active pad (`+0x22f` to `+0x233`).

| | USA | Japan | Europe |
|---|---|---|---|
| pad reset (cursor `0xff`: the side's default character) | `0x000c5460` | `0x000cd4e0` | `0x000cd580` |
| select init | `0x000c55d0` | `0x000ca620` | `0x000ca6c0` |
| costume confirm (AL record, context, column) | `0x000c7200` | `0x000cc760` | `0x000cc800` |
| character to cursor | `0x000c7c00` | `0x000cd820` (AL) | `0x000cd8c0` (AL) |
| cursor to character | `0x000c7be0` | inline | inline |
| costume to tier | `0x000c8290` | `0x000cd900` (CL) | `0x000cd9a0` (CL) |
| default character per side | `0x00368478` | `0x0029cb18` | `0x0029d528` |
| cursors (u32) | `0x00368474` | `0x0029cb14` | `0x0029d524` |
| character to cursor table | `0x00860d54` | `0x009b7688` | `0x009726e8` |
| cursor to grid entry | `0x00860d7c` | `0x009b76b0` | `0x00972710` |
| grid entries, 10 bytes, `+0` the character | `0x003683c0` | `0x0029ca60` | `0x0029d470` |

USA's reset is thiscall (record in ECX, cursor on the stack, `ret 4`);
Japan's and Europe's take the record in ESI and the cursor in AL. Japan's
and Europe's select init resets every pad through it; USA's has the same
reset written inline, so USA also wraps the init. A pad that joins later
(USA `0x000cf290`) and the return from a match after a Random pick
(`0x000c6b90`) reset through the function.
