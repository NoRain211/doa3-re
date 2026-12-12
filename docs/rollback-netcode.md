# Rollback netcode

Status: two players can fight online. Pressing A on Versus in the main menu
opens the netplay menu, where one player hosts a room and the other joins it
by address or finds it on FIND MATCH. When both are ready the game boots
again in the same window, walks both players to Versus character select and
plays the session. Menus run in lockstep and live rounds roll back. Every
session records a replay. Results below come from the Japan 3.1 build unless
noted. The USA build has played a 4,000-frame command-line session with
identical guest RAM on both runners; its menu sessions have not run yet.

The rollback ring, transport, lobby, room, matchmaker client, replays and
menu are DOA2U's, unchanged except where this page says so. Their design,
packet formats and pacing are described in
[doa2u-re](https://github.com/NoRain211/doa2u-re)'s `docs/rollback-netcode.md`,
on its `codex/rollback-netcode` branch. The matchmaker server is DOA2U's
room-protocol server, kept here as `tools/matchmaker.py` since DOA2U's own
moved to Xbox Live; [matchmaking.md](matchmaking.md) describes it and its
packets. DOA3's packets and replay headers keep DOA2U's magic numbers. The
build digest in every lobby, room and replay header keeps the two games
apart: the matchmaker lists rooms only to runners of the same build, and a
replay only plays on the build that recorded it.

The client also learns an IPv6 path through the matchmaker, over a second,
IPv6-only socket that sends its address (ADDR6) with every ask. When both
players have one, rooms punch IPv4 and IPv6 together and a peer that answers
over IPv6 is sent to there, though a relay fallback overrides it; IPv4 stays
primary. It needs the matchmaker to listen on IPv6 with an AAAA record; see
[matchmaking.md](matchmaking.md#ipv6).

DOA3 has no player profile, so NETPLAY SETTINGS has a NAME of up to 15
letters, digits and spaces, checked with the same banned-name filter as
DOA2U's profile names. A player with no name who opens HOST ONLINE, JOIN
ONLINE or FIND MATCH is asked for one, once per launch; B skips it and
they show as PLAYER. Rooms and FIND MATCH show the name. In a room's
session the runner draws both names above the life bars from the intro
to the winner's pose (game state 1 or 3), this side's in yellow, as DOA2U
draws profile names where Xbox Live drew gamertags. It draws over the
frame and writes no guest memory, so the desync hash is unchanged.
Command-line sessions and replays have no names.

B leaves a room, and the runner first tells the other player with its own
leave message, separate from the session's goodbye, which can arrive late
into a room both players just returned to. A host that hears it says who
left and lets the next player in; a joiner drops the host as its peer and
shows THE HOST CLOSED THE ROOM, so a room opened again on the same port
starts empty.

## Determinism

DOA3 already ran on a deterministic clock for input logs: guest time is a
counter that advances only when the game waits, by exactly the time it
waits for, and the system clock starts at a fixed date. Sessions, replays
and SyncTest use it too, so the CRT's `srand(time(0))` reseeds at boot,
match start and stage load give both players the same numbers. File times
read as that date as well, and the game sees only whether a file is a
directory or read-only in its attributes: Windows adds archive and other
bits that Linux and macOS never report.

The frame boundary is `D3DDevice_Present` and `D3DDevice_Swap` returning
to the guest. SyncTest (`RECOMP_SYNCTEST`) saves every runtime module and
the written guest RAM pages there, runs frames again and compares them. It
ignores kernel data (`0x00f80000` to `0x01000000`) and the fiber, thread
and kernel stacks, which the host writes on its own schedule. In the Japan
build, from swap 2500 every 8 frames through a scripted Story fight, the
title and attract mode, it matched 831 times up to swap 9216. Its only skip
was the frame after the game's save, which a rewind must not cross.
In the USA build, every 8 frames from swap 2500, attract mode matched
8,001 times up to swap 66,508 and a scripted Story route 4,134 times up to
swap 35,640, again skipping only the frame after a save. Before host output
left the saved state, a 3D voice's reverb send position differed after
frames run again (swap 4,060).

A save reads the list of written guest RAM pages without clearing it and
compares each with a shadow copy, clearing the list only once it holds more
than twice the changed pages plus 64; after a clear the first write to every
page faults. A rewind writes each page once, from the oldest save it undoes.
Saves clear only the fiber states' headers, as a restore reads just the used
stack bytes. Page hashes are brought up to date at a check, not at every save.

Frames run again present nothing and play no sound; the D3D frame adapter
drops their flips, clears and draws, and DirectSound drops their output,
while the models advance as usual. A dropped draw is neither deferred nor
saved, so a hidden frame builds no draw at all. Host output keeps its own
real-time place in each buffer outside the saved state, so a rewind neither
replays nor loses what was heard; a re-simulated frame neither plays nor
moves it. The runner computes RCPSS and RSQRTSS exactly
(`RECOMP_PORTABLE_MATH`), as DOA2U does.

## Input

The game reads pads only through its XInput poll (`0x9EAF0`, Japan
`0xA4DD0`), so the input adapter's ports 0 and 1 carry the session's two
players and ports 2 and 3 stay empty. Both runners report the same
controllers, which the Japan build also checks by subtype. The fight maps
players to ports through `0x2FD550` (Japan `0x30E3F4`).

A local pad is stored with the values DOA3's pad conversion (`0x9EB90`,
Japan `0xA4E70`) reads as zero set to zero: sticks within 0x2000 of center,
face, Black and White under 0x20, and triggers under 0x80. The fight reads
only its zeroed stick copy, and a trigger's raw copy only while that trigger
is pressed (`0x21110`), so a resting stick's noise is no misprediction.

## Live rounds

A session predicts only while a round is live (`game_state.c`): game
state 1, the pause menu closed, the fight tasks running, round phase 1, and
the round neither decided nor out of time. Elsewhere it runs in lockstep, so
saves after a match never run on a guess.

## Walk to Versus

A session starts from boot. Both sides replace port 0's pad with Start until
the front end runs, Right until the main menu has Versus (index 5) under its
cursor, then A, and A again for Single on the battle type menu, until
character select settles. Each press lasts one frame in every 16 and waits
for the scene to settle. The walk is hidden and silent behind the STARTING
MATCH panel. In the scripted runs it reached character select at frame
597. After a room session, port 0 walks back to the main menu with Versus
chosen while the reopened room covers the screen.

Backing out of character select to the main menu ends the session
(`netplay:left-versus`): a room session goes back to its room, and a
command-line one stops with exit code 4. Menus run in lockstep, so both
sides see the settled main menu at the start of the same frame and leave
together.

## The game's cache

DOA3 copies its three archives from the disc to the Z: utility drive over
its first boots. A player whose copy had not finished desynced at frame 30,
because their boot ran the copy. Before a session connects, the runner
copies any missing or partial archive into the play folder's
`.recomp-storage/partition5` itself, as the game would. They are copies,
not hardlinks, so a copy the game starts again never writes through to the
disc's files.

A player who had never booted the game also desynced: their boot formatted
the cache partition. A session therefore keeps the utility drives' format
sectors (`partition0` and `partition*.raw`) in its own
`.recomp-storage/netplay` folder, which is wiped when the session starts,
so both sides format alike. The cached archives stay shared.

## Screen shape

`RECOMP_D3D_WIDESCREEN` reaches the guest: it sets the video flags the
game reads and the camera constants the runner writes. A 16:9 host and a
4:3 joiner desynced at frame 30. Sessions and replays therefore boot the game
at 16:9 on every screen, and an offline boot gets the player's own shape back
(`chooseScreenShape` in `runner_boot.cpp`). When a reboot changes the shape,
the presenter rebuilds its main targets on the same window if their size
changes (above scale 1) and fits the picture with black bars, so a 4:3 or 21:9 player sees 16:9 online. The shape
is no longer part of the netplay build identity, so players on any screen
find each other's rooms. A 16:9 host and a joiner set to 4:3, both USA 3.0
from the command line, had identical guest RAM at frame 2,500.

## Booting again

A room's session and the return from it boot the game again in the same
process and window. The runner maps the XBE into fresh guest RAM and runs
its per-boot setup again (`bootGuest`) on a new native fiber, after
`recomp_reset_runtime_modules` puts every module back to power-on: files,
DirectSound, the soundtrack, CRI, the D3D models (the presenter and its
window stay), threads, fibers, kernel memory, interrupts, video, the heap,
input, the clock, the boot fast-forward and the Analog Button fix.

## Desync checks

Each side hashes guest RAM, without SyncTest's ignored ranges, at frame 1
and every 30th frame, and the other side compares. Frame 0 runs in lockstep
on both sides' pads, so a difference at frame 1 was already in guest RAM
before the session: it is logged as `(session start, report only)` and the
session goes on, and frame 30 decides whether the match desynced. A
difference at a later check ends the session.

A difference also writes a dump to `private/play-logs/desync-*.bin`, at most
four a boot and one more for a frame-1 report
(`recomp-runtime/netplay_desync_dump.cpp`). It holds the per-page hashes of
each confirmed check still kept, taken from the rollback ring's own hash
pass, and guest RAM as of the newest check with the ignored ranges zeroed.
That image is kept up to date by copying only the pages whose hash changed
at each check, so a check costs no full copy. With both players' dumps,
`python tools/desync_diff.py mine.bin theirs.bin` prints the address runs of
the pages that differ at each shared check frame and, when both images are
of the same frame, the bytes that differ. The tool reads private logs and
does not ship in the release. Ported from DOA2U `15579edd`, which dumps only
its Live fight ranges; DOA3 has no such ranges, so it keeps the page hashes
of all of guest RAM and one image instead.

## Netplay stats

NETPLAY SETTINGS' **NETWORK DISPLAY** row, in the Versus menu, picks the
corner readout of a session: **off**, **ping**, or **full**. At **full** it
draws four lines over every presented frame of a session
(`recomp-runtime/netplay_stats.c`):

- `PING`: the transport's pad round trip (`rtt_ms`, `--` until a sample
  exists and in a Loopback run, which has no peer): the time from stamping a
  pad to the other side's ack of it. The ack rides the other side's next
  packet, so the figure is the network plus up to one of its frames, and it
  keeps its last value while a wait goes on, since no new pad is stamped. It
  reads higher than an ICMP ping and does not measure a stall. `PING n+-j MS`
  adds the smoothed round-trip jitter (`rtt_jitter_ms`, the mean deviation of
  each sample from the smoothed round trip) once it is above 0. Pads first
  sent before the other side's first packet are not timed, so its start-up is
  not counted as a round trip.
- `DELAY d F WIN n F`: the input delay the room picked, and the frames this
  side may run ahead of the other's pads (`session.window`, at most
  `RECOMP_ROLLBACK_WINDOW`), or `LOCKSTEP` while the window is closed (menus
  and the frames around a live round). A Loopback run shows its full window;
  its generated peer's lateness is `RECOMP_ROLLBACK_LAG`.
- `ROLLBACK last/most`: the frames the newest rewind ran again, and the most
  any rewind ran again in the last second. The meter keeps a 48-bucket ring
  of 125 ms buckets (six seconds) of ping, deepest rewind and stalls; "most"
  slides over its last eight buckets.
- `NET OK`, `NET STALL` or `NET TEST` (Loopback), then `P2P` or `RELAY` for
  the route the matchmaker gave the session. `NET STALL` shows for a
  second after a frame waited 17 ms or more for the other player's pads in a
  rollback window: the other side is more than the window behind, and the
  player saw a hitch. Lockstep frames wait for the other side by design and
  never count. A wait of a second or more shows the session's own waiting
  panel, not this one, and an opponent who left ends the session and hides it.

The runner samples it at every Swap, whether the row is on or not, so a
session that starts with it on shows that session's numbers from its first
frame, never the last one's, and a session that ends clears it. A connected
session follows the row's three values; a `RECOMP_ROLLBACK` run, which has no
room, draws nothing below **full**. It draws the runtime's overlay text and
reads the session's own counters; it writes no guest memory, input record or
desync hash, so it is safe online and the two players may see different
numbers. A replay plays a recording back and draws none.

These are ported from DOA2U (`#382` and the data layer of `#481`); DOA2U's
ImGui panel and graph and its Xbox Live fallback states are not.

## Results

All on one machine, each runner in its own hardlinked play folder, from the
Japan build's scripted input. Runs compared with each other need play folders
whose `.recomp-storage` starts alike, or the game loads different saves:

| Run | Result |
|---|---|
| Loopback from boot, generated remote pads 8 frames late, 4,000 frames | 3,980 rollbacks, 31,840 frames run again; guest RAM identical to lag 0 (also at lag 4 over 1,500 frames) |
| `--netplay-host` and `--netplay-join`, input delay 0, 4,000 frames | Versus character select at frame 597, rollback in both live windows, guest RAM identical; the joiner's replay matched it |
| Room session from the menu, 3,500 frames | Guest RAM identical on both sides and to the joiner's replay played in a fresh process |
| Host kept through a killed joiner, the return to its room and a second session with a new joiner | Back at the Versus menu after the 15 s timeout; guest RAM identical at frame 4,000 |
| FIND MATCH through a local matchmaker started with `--relay-only` | Joined through the relay; guest RAM identical at frame 2,500 |
| `--netplay-host` and `--netplay-join`, the host pressing B twice from character select | Both sides left Versus at frame 984; with one B, back on the battle type menu, both ran to frame 3,000 |

Each frame run again costs about 5 ms with one frame of rollback and 7.4 ms
at eight, against 3.7 ms in DOA2U, so about two frames of rollback fit beside
the live frame in a 60 Hz frame. The room suggests the input delay that
leaves the other side predicting at most those two frames: half the room's
ping in frames, rounded up, plus the frame a pad waits to be sent, less two,
at most 4 (`recomp_netplay_input_delay_for`, DOA2U `cd2f85e0`). The room's
ping is one sample through the matchmaker, so the suggestion counts no
jitter. Both sides still run the one delay the room picks.

Frame sync compares each side's advantage over the last 16 frames and, when
this side leads by a quarter frame or more, spreads the lead over the next
frames in 1/16-frame steps of the 60 Hz grid, so it never shows as a held
frame (`recomp_netplay_sync_slew`, DOA2U `49fdd332` and `68c71485`). A
smaller lead is jitter and is left alone. It then waits for the steps to
drain and 16 more frames before it measures again.

Shorter hitches in a live round are logged once per second when the second
had one: the time this side waited for the other player's pads after its
frame was due, its own slowest frame, how many frames it ran again after
rewinds and how long they took, and frames frame sync held back so the
other side could catch up. A slow second with long waits points at the other
machine; a slow frame here points at this one, and it includes any frames run
again after a rewind, since the player sees them as one late frame. The
summary line at the end of a run reports the time spent loading rewinds,
the total frames run again and their time, and the time spent saving. Both
renderers log each draw shader they build outside their boot precompile,
with how long it took.

The snapshot, pad, hidden-draw and timing changes above are ported from
DOA2U (`ae35d38`, `1dae1ee` and `e5fe8f0`) and have not been measured in
DOA3; the timings on this page predate them.

## Hidden draw skips

DOA2U (`#482`, `#426`) skips audited pure-draw game functions on frames run
again, which saves the game code that only builds draws the frame adapter
then drops. DOA3 has the same mechanism (`recomp-runtime/hidden_draw_skip.c`)
but binds no function yet: the audit below found none that is safe.

A bound function is wrapped in its build's `program_forwards*.c`:

```c
extern void sub_00012345_gen(void);
RECOMP_HIDDEN_DRAW_SKIP(00012345, 4u) /* RET 4 */
```

The lifter then emits the body as `sub_00012345_gen` and sends every call
to the wrapper. On a frame run again
(`recomp_netplay_hidden_frame()`: a session is active and the frame is
behind the frontier), the wrapper pops the return address and the
function's `RET N` bytes and returns; on every other frame it runs the body.
`RECOMP_NETPLAY_SKIP_HIDDEN_DRAWS=0` turns it off. `program_forwards_jp.c`
also builds DOA3++, so a Japan wrapper must hold for DOA3++ as well.

### Why DOA3 needs a stricter rule than DOA2U

DOA2U compares and keeps only its fight ranges (`kept[]`), so a skipped
draw may write render state outside them. DOA3 has no such ranges: the
desync check hashes all of guest RAM except kernel data and the fiber,
thread and kernel stacks, and both peers compare that hash for the same
confirmed frame. One peer can run that frame again hidden while the other
ran it visibly. Any guest write that a skip leaves out then shows as a
desync, even one the next visible frame would overwrite. A function can
therefore be bound only when its whole call tree:

- writes no guest memory except its own stack frame below the return
  address (this also excludes any RNG, whose state is guest RAM);
- calls only functions that meet the same rule, or the three draw entries
  `D3DDevice_DrawVertices`, `DrawVerticesUP` and `DrawIndexedVertices`.
  Their adapters already drop every draw on a hidden frame and save none of
  its state (`submit_doa3_draw`);
- has no indirect call or jump, string store, `fldcw` or I/O instruction;
- saves and restores EBX, ESI, EDI and EBP, and returns with one `RET N`;
- has that `RET N` in USA 3.0, Japan 3.1, DOA3++ and Europe 3.2.

Every other D3D setter writes guest RAM or host model state that later
frames read. The generated setters (`SetTransform`, `SetStreamSource`,
resource code) write the device object and push buffer in guest RAM. Most
replaced render-state setters write a guest shadow
(`d3d_render_state_adapter.c`), and `SetRenderState_Simple` changes the
host render-state model.

### Audit

A Capstone pass over each XBE checked every direct call target. It followed
every direct jump and recursed into every direct call. It tracked ESP and
EBP to place each store, and rejected a function at the first rule it
broke. A function with no draw call in its tree is not a candidate. The
pass checked itself on the functions it accepts: they are leaf and math
helpers that only read memory and write their own frame.

| Build | Draw entries (UP, plain, indexed) | Direct calls to them | Functions checked | Pass the rule | Pass and reach a draw |
|---|---|---|---|---|---|
| USA 3.0 | `0x1B3760`, `0x1B38A0`, `0x1B3940` | 40 | 6,190 | 472 | 0 |
| Japan 3.1 | `0x1DF490`, `0x1DF5F0`, `0x1DF690` | 40 | 6,047 | 418 | 0 |
| DOA3++ 1.46a | as Japan | 40 | 6,025 | 418 | 0 |
| Europe 3.2 | `0x1DFDD0`, `0x1DFF30`, `0x1DFFD0` | 40 | 6,070 | 415 | 0 |

No function that reaches a draw passes in any build, so nothing is bound.
The USA functions that call a draw entry directly fail for these reasons:

- They call state setters before they draw: `SetVertexShader`, `SetTexture`,
  `SetRenderState_Simple` and `SetTransform` (for example `0x6D9A0`,
  `0x6DC80`, `0x6DD10`, `0x144520`, `0x156E30`, `0x158DE0`).
- They write globals directly: the D3D global at `0x1C046C`, set right
  after `SetRenderState_Simple`, and in the `0x156930`-`0x159440` family
  the counter at `0x99A1F0` (set or incremented on every call) and the
  words at `0x484BE8`-`0x484BF0`.
- They fill vertex data through object pointers or indexed stores in guest
  RAM (`0x11E250`, `0x120ED0`, `0x122890`, `0x139010`, `0x139690`,
  `0x139960`).
- They dispatch through a jump table, which a static pass cannot follow
  (`0x69CA0`).

The Japan, DOA3++ and Europe functions fail in the same ways. A function
could still be bound by hand-proving that each skipped write is restored
before the next hash and before any read. That is a per-frame property,
not a static one, so it is left to a hand-written replacement of the draw
pass, not to a skip.

The audit script and its output stay private, since they read the XBEs.
To repeat it, run the same pass against all four `default.xbe` files and
check that the counts match the table.

## Limits

- Only the Japan 3.1 build has played sessions from the netplay menu; the USA
  build has played command-line sessions only.
- macOS and Linux rewind native fibers as Windows does, but no session or
  SyncTest run of the game has played there yet.
- The fight names sit at fixed spots measured on the 4:3 HUD.
- The clipboard works only on Windows. macOS and Linux forward typed text
  through SDL, but no build there has tried it.
- The matchmaker is reached over IPv4; IPv6 is only an extra path between
  matched players.
- Tag Battle and other modes than Versus Single are unverified.
