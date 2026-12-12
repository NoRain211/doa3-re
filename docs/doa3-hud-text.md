# HUD text in the game's lettering

Sparring's readouts and any other runner overlay can print in DOA3's own
lettering instead of a host font. `recomp-runtime/hud_text.c` is the
game-independent half (style, row layout, draw callbacks);
`recomp-runtime/hud_text_doa3.c` binds the game's text engine for USA 3.0,
Japan 3.1 and Europe 3.2.

Every address on this page was read statically from that build's executable:
a function was matched by its body with relocated operands masked, and a data
address was read from the matched instruction. Japan and Europe are compiled
alike, so each Europe function is a unique masked match of the Japan one;
USA to Japan was matched by call graph and constants. Nothing here has been
checked in a running game yet.

## How the game prints text

DOA3 draws text with sprite letters, not a font the engine rasterises. The help
line, which every menu screen calls, is the smallest caller and the model for
this module. It fills a descriptor and calls the text engine:

| offset | field |
|---|---|
| `+0x00` | `char *text`, NUL-terminated bytes |
| `+0x04` | float, a per-run strength the engine multiplies (1.0 as the help line sets it) |
| `+0x08` | float 1.0 |
| `+0x0c` | float, scale x |
| `+0x10` | float, scale y; also the line height that places vertical alignment |
| `+0x14` | `u16` x |
| `+0x16` | `u16` y; the engine advances it on `'\n'` |
| `+0x18` | `u8` sort key, 2 in the help line |
| `+0x19` | `u8` alignment: low nibble 0/1/2 is left/centre/right of x, high nibble 0/1/2 is the run's bottom/middle/top at y |
| `+0x1b` | `u8` tracking between characters |
| `+0x1c` | `u8` 0 for direct characters, 1 to convert Shift-JIS first (Japan and Europe also test 2) |
| `+0x20` | Japan and Europe only: `u32` font index into a four-entry font table; 0, the default font, as the help line leaves it |

USA passes the descriptor on the stack; Japan and Europe pass it in ESI. The
module sets every field it relies on and zeroes the rest (0x20 bytes on USA,
0x24 on Japan and Europe).

The engine looks each byte up in the glyph table (one `u16` sprite id per
character; 128 entries are set, covering ASCII). The id names a 12-byte record
(left, top, right, bottom as `u16`, then the texture slot index) and the slot's
texture. Japan and Europe glyph ids are the USA id less 2 for every printable
character, with the same glyph sizes; their glyph tables are byte-identical.
The engine computes the run's width itself, so the alignment byte places left,
centred and right runs without any host measurement.

`'@'` is the engine's escape prefix (`@+` and `@-` move x by a digit) and a lone
`'@'` at the end would read past the NUL, so the module prints it as `'?'`, as
it does every character outside printable ASCII; a newline is kept.

A run's colour is the frame's sprite tint, one ARGB dword that every menu
screen sets before its own text (USA through the setter `0x000692f0`; Japan and
Europe write it inline, with no setter). The 2D list's end resets it to white.
The tint multiplies each glyph, so the module sets it for the run and puts the
previous value back. `RecompHudTextStyle.colour` is 0 to keep the game's own
colour, which at the pass's entry is white.

## Where the run is queued

The 2D pass runs once a frame. It queues sprites, flushes them (the only reader
of the frame's command list), and then ends the list, which zeroes the sprite
put counter, resets the tint and frees the command list.

The module's one hook is the pass's entry, so a run is queued just before the
game's own flush draws it and the pass's own end clears it. Nothing has to be
put back. The hook is a temporary seam wrapped in `program_forwards.c`,
`program_forwards_jp.c` and `program_forwards_eur.c` (`sub_X_gen` is the
lifted body). On USA the pass takes one stack argument; on Japan and Europe it
takes it in EAX, and the wrapper passes it on untouched. Japan and Europe
reach the pass from its parent by a tail `jmp`, which the lifter emits as a
call to `sub_X`, so the wrapper sees it. The wrapper changes the generated
program, so each build's `program` hash in `tools/build_game.py` moves with it.

Draws happen only from a registered callback (`recomp_hud_text_add_draw`) and
at most once per presented frame, tracked by the presenter's swap counter. With
no callback the hook is the pass alone, so it is safe to leave installed
online.

| item | USA 3.0 | Japan 3.1 | Europe 3.2 |
|---|---|---|---|
| 2D pass (hooked) | `0x00065500` | `0x00069560` | `0x00069390` |
| its parent | `0x00066090` | `0x00069390` | `0x000691c0` |
| sprite flush | `0x0006c480` | `0x0006f310` | `0x0006f0b0` |
| 2D list end | `0x0006c430` | `0x0006deb0` | `0x0006dc50` |
| command list start (end is + 4) | `0x0049a98c` | `0x00c659b4` | `0x00c20a24` |
| sprite put counter | `0x0049a8d0` | `0x005b12b0` | `0x005b1cf0` |
| sprite capacity (put counter − 4; 0x200, set beside it) | `0x0049a8cc` | `0x005b12ac` | `0x005b1cec` |
| sprite tint (ARGB) | `0x00306390` | `0x00303cc4` | `0x003046c4` |
| text engine | `0x00055ad0` | `0x00059970` | `0x00059890` |
| help line | `0x000568a0` | `0x0005ac50` | `0x0005a960` |
| glyph table (default font) | `0x003017a8` | `0x00309480` | `0x00309e90` |
| glyph records (12 bytes) | `0x002fd668` | `0x003049b8` | `0x003053b8` |
| texture slots (8 bytes) | `0x0048f288` | `0x005a75a0` | `0x005a7fe0` |

The Europe data addresses above sit at Japan + 0xA00 (tint, help line
descriptor, glyph records) or + 0xA10 (glyph table), and the command list at
Japan − 0x44E90. `docs/doa3-eur-test.md` gives other shifts for these ranges;
the values here are the ones the matched instructions read.

## Combo HUD and life bars

`combo_hud.c` draws the combo's damage under the game's hit counter, recolours
the life bars, and (USA only) adds the critical stun's share to the bar.
Europe's life bar code and bar record match Japan's.

| item | USA 3.0 | Japan 3.1 | Europe 3.2 |
|---|---|---|---|
| fighters (stride 0x68, life + 0x20) | `0x00484c48` | `0x0059cf58` | `0x0059d998` |
| battle mode | `0x0048a528` | `0x005a2858` | `0x005a3298` |
| HUD y | `0x00491a54` | `0x00c59448` | `0x00c144c0` |
| HUD frame count | `0x00491d74` | `0x005a8a8c` | `0x005a94cc` |
| hit counter (+ 0x10 per side) | `0x004917e0` | `0x005a8570` | `0x005a8fb0` |
| counter origin / digit step | `0x00305874` / `0x00305870` | `0x00304754` / `0x00304750` | `0x00305154` / `0x00305150` |
| popup slots | `0x00491940` | `0x005a86d0` | `0x005a9110` |
| combo damage (+ 4 per defender) | `0x0085ce88` | `0x009b3788` | `0x0096e7e8` |
| hit counter function | `0x000528e0` | `0x000559a0` | `0x000558c0` |
| combo damage function | `0x000b91e0` | `0x000bede0` | `0x000bf020` |
| life bar function | `0x00066350` | `0x0006a870` | `0x0006a6a0` |
| bar callback / partner bar callback | `0x00067110` / `0x00067140` | `0x0006b180` / `0x0006b1c0` | `0x0006afb0` / `0x0006aff0` |
| bar record; side / partner stride | `0x00491e50`; 0x130 / 0x98 | `0x00c6b250`; 0x198 / 0xcc | `0x00c262c0`; 0x198 / 0xcc |
| record: fill edges / fill colours | + 0x28 / + 0x68 | + 0x2c / + 0x8c | + 0x2c / + 0x8c |
| record: trail colours v0..v3 | + 0x78 .. + 0x84 | + 0x9c .. + 0xa8 | + 0x9c .. + 0xa8 |
| record: fighter pointer | + 0x88 | + 0xbc | + 0xbc |

The callbacks are called through a pointer, so they bind through
`recomp_lookup_manual` (Japan and Europe map them to the USA keys in their
forwards files) without changing the generated program.

**Damage trail.** After the fill the bar draws a four-vertex trail for the
damage still draining: v0 and v2 (+ 0x78 and + 0x80 on USA) are `0x80FFFFFF` at
the fill's end, and v1 and v3 (+ 0x7c and + 0x84) are the fill's colour at 20%
alpha at the far end. A coloured life bar recolours the fill and the trail's
far end; a reddish colour (red at least 0x60, green and blue each under half
of it) turns the far end gold (`0xFFC21E`) instead, so the trail stays visible
against the fill, as in the DOA2U port.

**Lone hits.** Every hit's damage passes through the defender's `u16` at
fighter + 0x22, which the combo damage function consumes once a frame. When
the attacker's combo flag (fighter + 0x5c, 1 during a combo) is set it goes to
the combo damage above; otherwise it goes to the draining damage (a dword per
defender at USA `0x0085ce34`, Japan `0x009b3734`, Europe `0x0096e794`), which
the battle update lowers by 3 a frame.
A lone hit's readout follows the DOA2U port: `combo_hud.c` wraps the combo
damage pass (each build's address above) and reads every defender's incoming
damage before the pass consumes it. The strike, throw and hold hits set the
attacker's combo flag with their first hit (the strike path writes + 0x5c = 1
and its hit count + 0x5d = 1 together), so damage under the flag is an
attack's. An attack's damage outside the counter (one hit) starts the
readout in the counter's slot; any damage while the defender is still in its
reaction (motion class neither 0 nor one of its own moves) adds to it; the
next hit once the defender is free starts over. A rollback would sample a
frame twice, so the readout is off online; the combo line itself stays on.

## Sparring's training readouts

`frame_data.c` (frame data and skill info), `frame_meter.c` and
`hold_feedback.c` are game-free models ported from the DOA2U port, tested by
`recomp-runtime-frame-data`, `-frame-meter` and `-hold-feedback`.
`frame_data_doa3.c` binds them, draws text through `hud_text` and the meter's
bars through the host overlay. Each readout is opt-in and off online:

| setting | readout |
|---|---|
| `RECOMP_FRAME_DATA` | each side's last move: its own startup, active and recovery frames, then ON HIT, ON GUARD or CRITICAL and the frame advantage |
| `RECOMP_FRAME_METER` | two rows of blocks, one a frame, coloured by phase, with the exchange's startup, total and advantage |
| `RECOMP_HOLD_FEEDBACK` | after P1 (side 0) holds an active strike: HOLD OK with its timing, or HOLD FAILED and the hold that catches it |
| `RECOMP_SKILL_INFO` | each side's last move: STRIKE, HOLD, THROW or DOWN ATTACK, its move id and strike priority |

**USA 3.0 only.** Japan 3.1 and Europe 3.2 bind nothing (`DOA3(usa, 0, 0)`)
and add no wrapper: their fighters, interaction resolver (Japan `0x000b7180`,
Europe `0x000b73c0`), hold resolver (`0x000afcf0`, `0x000aff30`, same
convention), section table (`0x005a0cf4`, `0x005a1734`) and hold grade
(`0x009b2464`, `0x0096d4c4`) were matched, but not the phase, new-motion and
actionable fields or Japan's frame record scaling (it divides by a ratio).

### Fighter fields (USA 3.0)

Fighter s is `0x00484c48 + 0x68 s`; the record is the DOA2U side record moved
down 4 bytes, with the same fields.

| field | offset | evidence |
|---|---|---|
| character data bank | + 0x03 | section lookup `0x0009e9a0`; a bank past 3 reads bank 0 |
| move id (`u16`) | + 0x2e | move start `0x000aa6b0` writes it |
| paired (plays the partner's move) | + 0x32 | set by `0x000a6a20`, cleared by `0x000aa6b0`; section 0 reads swap the side |
| motion class | + 0x33 | section 0 entry + 3 for move ids under 0x4000 (`0x000aa83f`) |
| phase: 0 startup, 1 active, 2 recovery | + 0x39 | hit detection runs only at 1 (`0x0007a380`); the frame tracker picks frame record word 0, 1 or 2 by it (`0x00012b04`) |
| new motion | + 0x3c | set by every move start, cleared by the motion script's start (`0x0008a67c`) |
| actionable: guard or hit stun over | + 0x48 | `0x000114d0` counts class 7 or 9 with it as free |
| holdable window | + 0x49 | the hold resolver needs attacker class 2 or 3 with it (`0x000ad7de`) |
| combo flag / hit count | + 0x5c / + 0x5d | written together by the strike hit path (`0x000b3980`) |

Motion classes proven from the code: 0 free; 2 and 3 strikes (the only
classes hit detection and the hold catch take); 5 hold attempt; 7 guard stun
(guard reactions `0x42cb`, `0x42cc`); 8 critical stun (`0x000b0580`); 9 hit
stun; 14 down attack; 16 throw attempt (the throw resolver needs it at phase
1); 4 and 6 the attacker, 10 and 11 the defender, of a connected throw or
hold. Classes 1, 12, 13 and 15 are not confirmed (DOA2U: jump, downed,
wake-up, grounded reaction); the meter reads them as idle and a measurement
that reaches them ends without an advantage, so a knockdown shows ON HIT with
no number.

### Character data (USA 3.0)

The section table of bank b is the pointer at `0x004889bc + 0x1c b`, holding
0x21 section pointers.

| section | layout | evidence |
|---|---|---|
| 0 | 8 bytes a move: + 3 class, + 4 hit slot | `0x000a5f80`, `0x000ad390` |
| 2 | 0x24 bytes a hit slot: + 0x18 attack category (`u16`), + 0x1e strike priority (`u8`) | catch lookup `0x000ad39a`; clash compare `0x000a6f50` |
| 3 | catch rows: `u16` at `(slot * 12 + category) * 2`, 0xFFFF no catch | row entry `0x000a7540` |
| 0x14 | 12 bytes a move: startup, active, recovery (`u16`) | loader `0x000a70e0`; scaled by the float at `0x002fd558`, rounded, while `0x0048e613` is set |

A paired move's frame record is not shown: which side the loader is given for
one is not confirmed.

### Seams and other addresses (USA 3.0)

| item | address | use |
|---|---|---|
| interaction resolver | `0x000b4580` | wrapped; both fighters are sampled after it, once a game frame (skipped while the fight tasks are suspended) |
| hold resolver | `0x000ad860` | wrapped; cdecl, holder at esp+4, al 1 on a reversal; called for each side from `0x000b4817` and `0x000b4825` |
| hold timing grade | `0x0085baa8 + attacker` | written inside the hold resolver (`0x000ada40` → `0x000af680`): 1 late (x1.5), 2 (x1.25), 3 early |
| battle mode | `0x0048a528` | Sparring 7, its Training 11 (copied from the menu's `0x0047e723`) |
| hold motions | 0x72 to 0x77 | range test `0x000a7b20`; Sparring's COM action list names 0x72 HIGH, 0x74 MID PUNCH, 0x75 MID KICK, 0x76 LOW |

The hold the attack needs comes from the holder's own catch rows for those
four holds, in that order, at the attack's category (its section 2 entry
below 0xFFEB, as `0x000ad320` indexes it). The game's middle-hold fallback,
where 0x74 and 0x75 can use each other's row under a per-player flag, is not
modelled: a miss whose own row says it catches shows nothing, so the advice
never contradicts the game's verdict.

### Not confirmed

- Nothing on this page has been run in game; the layout of the readouts
  (y 268 to 436 in the 640x480 HUD) was not checked against Sparring's own
  panel.
- Which on-screen popup each counter level names, so frame data shows no
  counter tag.
- The base damage field's width (section 2 + 0x23 in DOA2U), so skill info
  shows no damage.
- Section 2 category values beyond their use as a catch-row index; hold
  motions 0x73 and 0x77.
- Sparring with the player on side 1: hold feedback judges side 0.
