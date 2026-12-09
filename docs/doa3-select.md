# DOA3 front end: modes, scenes and the select screens

How the front end picks a mode, which scene runs next and what the select
screens keep, as far as the ports need it. Addresses are USA 3.0; Japan 3.1
and Europe 3.2 are not mapped here. Everything below was read out of the XBE
in Ghidra (decompiler and disassembly); none of it has been played through.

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

## Where a host hook would sit

- the mode slots: `0x000cfce0` (fill), read back by the menu's update
  `0x000d0060`;
- the select gate: `0x000c4d00` (scene choice) and scene 2's input
  `0x000d1d40`/`0x000d1ed0`, which hold the pad count;
- the stage select: `0x000c7990` (list), `0x000c7a00` (row to entry),
  `0x000d0ec0` (movement and confirm);
- the character select: `0x000c6b10` (scene), `0x000cd390` (draw),
  `0x000ca540` (costume list draw) and the costume confirm `0x000c7200`.

