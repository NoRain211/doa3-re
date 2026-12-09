# Free camera

The free camera takes over the game's camera and flies it anywhere in the
scene, for screenshots or a closer look at the fighters and stages. It is off
by default. Tick **Free camera** in the launcher, or set
`RECOMP_FREE_CAMERA=1` before the runner starts. Then, in an offline fight
(from the intro to the winner's pose), press **F1** or **`** (backquote), or
click the right stick, to take the camera; press again to give it back. The controls follow the DOAXBV
port's free camera, with one change: DOA3 acts on **Back** (it resets
training and skips cutscenes) before a combo could catch it, so no control
outside photo mode uses Back, and the controller's screenshot is the d-pad's
right instead of Back + A.

Online matches, replays and synctests turn it off: moving one game's camera or
freezing its scene would desync the two games. It comes back in the room.

Menus, the title screen, the results screen and the attract loop's demo
fights keep the camera, photo mode and **P** off. When the game leaves the
fight, the camera goes back to the game, photo mode ends and a frozen scene
resumes.

While it flies, the pad and keyboard are the camera's, and the game reads a
still controller, so it ignores what moves the camera. The game itself keeps
running until you freeze it.

| Action | Keyboard | Controller |
|---|---|---|
| Take / give back the camera | **F1** or **`** | Click the right stick |
| Move | **W A S D** | Left stick |
| Down / up | **Q** / **E** | Left / right trigger |
| Look | Arrow keys, or drag with the right mouse button | Right stick |
| Field of view (zoom in / out) | **Z** / **X** | (move closer with the left stick) |
| Roll | **[** / **]** | Hold the left shoulder, right stick left / right |
| Speed gear (0.25x to 16x, under the held boost) | **Page Up** / **Page Down** | Hold the left shoulder, D-pad up / down |
| Faster / slower (held) | **Shift** / **Ctrl** | **A** / **B** |
| Next camera the game built | **C** | **X** |
| Back to the view it started from | **R** | **Y** |
| Freeze / resume the game (P works in a fight, camera on or off) | **P** | **Start** (while flying) |
| Photo mode: take the camera, freeze the scene and hide the HUD | **F2** | **LB** + **RB** (both shoulders together) |
| Leave photo mode: give the camera back and resume the scene | **F2** | **Back** |
| Clean view: hide the camera HUD and, outside photo mode, the game's 2D overlay | **H** | Left shoulder (hides when let go, if the hold did not roll or step the speed) |
| Advance one frame while frozen; hold to keep stepping | **.** (period) | Right shoulder |
| Turn to the next fighter and choose her | **\\** (backslash) | D-pad left |
| Previous / next swimsuit on the chosen fighter; hold to scroll, worn when let go | **-** / **=** | D-pad down / up |
| Screenshot of the game's frame, without the panel | **F12** (works with the camera off too) | D-pad right (while flying) |

**Photo mode** (**F2**, or the pad's **LB** and **RB** together) takes the
camera, freezes the game and hides the game's 2D overlay and HUD in one action,
and shows its help strip and status panel, which the saved shot leaves out. **F2** or the
pad's **Back** leaves it: the camera goes back to the game and the scene
resumes. It works only in an offline fight, as the free camera does. Until it is left, the freeze
and clean-view controls, the frame step and the swimsuit keys do nothing, so
the scene and the HUD stay as photo mode found them; the camera still flies,
and **F12** or the d-pad's right still saves a shot.

Roll, the field of view slider, the speed gears, the HUD below, the near-clip
tightening and the fight-only gate are ports of DOA2U's free camera (its
#366, #380, #488 and #495); none has been tried in a DOA3 run yet. DOA2U's
stage occlusion bypass is not ported: it needs DOA3 addresses.

While the camera flies, the near clip plane drops from the game's 0.3 to
0.03, so the camera can go close to the fighters without cutting into them.
Giving the camera back writes the game's plane back.

While the camera flies, a telemetry bar along the top edge names the mode
(free camera or photo mode), whether the game is frozen, the camera, the speed
gear with its pips, the field of view as a slider and the roll in degrees; with
[DOAXBV swimsuits](doaxbv-swimsuits.md) on, the chosen fighter's swimsuit shows
under it. A controls dock along the bottom shows a badge for each control: the
keyboard's keycaps after a key was last used, the controller's after a
controller was (and from the start on a Steam Deck), named for the pad's family
(PlayStation or Xbox) and for the keys and buttons bound in the launcher or
`private/keyboard.json`. The camera starts where the game's
camera was. Its speed scales with how far the game's camera stood from what
it looked at, times the chosen speed gear (**0.25x** for close-ups to **16x**
for large stages; **1x** at the start), and it steps by the time since its last
step, so it flies at the same speed at any frame rate. Giving the camera back
resumes a frozen game and resets the gear.

The camera rides on the keyboard's player port (`private/launcher.json`'s
`keyboardPort`, P1 by default), so with the keyboard on another player the
free camera answers that player's pad and the keys together.

Clicking the left stick opens the [swimsuit menu](doaxbv-swimsuits.md)
while the camera flies too; while the menu is open it has the controller,
and the camera and the right stick's click wait until it closes.

Linux and macOS save the launcher choice in `private/launcher.json` as
`free_camera`, and `tools/run_game.py` turns it into the variable. The Windows
launcher sets the variable itself.

## Screenshots

**F12**, or the d-pad's right while flying, saves the game's frame as a PNG
without the panel or anything else the runtime draws over it. Screenshots go
to `DOA3` in the user's Pictures folder: on Windows the Pictures known
folder, which follows a relocated or OneDrive-backed Pictures; elsewhere
`~/Pictures/DOA3`. `RECOMP_SCREENSHOT_DIR` chooses another folder. Paths are
UTF-8, and Windows opens them as UTF-16, so any user name works.
`screenshot.c` writes the PNG without an image library. The Direct3D 11
presenter saves the window's back buffer, the SDL_GPU presenter the game's
frame at its rendering size.

## How it works

The free camera works on both discs. The addresses below are USA 3.0's;
Japan 3.1's are in the table after them.

DOA3 keeps five camera objects of 0xCC0 bytes from 0x003C29C0. The game's
camera logic sets each one's eye (+0x00), target (+0x10) and vertical field
of view (+0x30) and roll (+0x34), both in radians, and keeps a working copy
of them at +0xA8, +0xB8, +0xD8 and +0xDC. 0x0002A540 builds the view and
projection matrices (+0x150, +0x190) that the frame's draws use from that
copy, rolled by +0xDC. It takes the object in ESI. The free camera writes
its eye, target and field of view in both places and its roll in the working
copy alone: the build rolls by +0xDC, while the game keeps animating the roll
at +0x34 (intro shots roll up to about 50 degrees, fights sway it slightly),
and a roll left there would keep the game's camera tilted after the free
camera is given back. The direction a positive roll tips the picture was not
checked in a run.

| | USA 3.0 | Japan 3.1 |
|---|---|---|
| Camera objects | 5 x 0xCC0 bytes from 0x003C29C0 | 5 x 0xC80 bytes from 0x004DAE90 |
| Camera build, object in | 0x0002A540, ESI | 0x00027720, EAX |
| Camera task | 0x0002D060 | 0x000235B0 |
| Fighter layout task | 0x000B4AC0 | 0x000B4720 |
| Task table, running task | 0x005E5A08, 0x005E5C4C | 0x0073C400, 0x0073C644 |
| Near clip plane (float, 0.3) | 0x0048081C | 0x00598B2C |
| Game state (byte: 1 match, 3 post-match) | 0x00480B70 | 0x00598E80 |
| Attract demo flag (byte) | 0x0048E648 | 0x005A696C |

Europe 3.2 keeps the near clip plane at 0x0059956C, the game state at
0x005998C0 and the attract demo flag at 0x005A73AC.

The camera build projects with one near and one far plane for every object
(0x0048081C and 0x0047E758, far 32767), from which it builds the
projection's depth terms at +0x1B8 and +0x1C8. They are not fields of the
camera object; culling reads the near plane too. The camera setup (0x0002D030;
inlined in several scene setups on Japan and Europe) writes 0.3 again on a
scene change, so the free camera writes 0.03 before each build while it
flies, and keeps the game's value to write back when it is given back.

The fight gate reads the game state that netplay reads (`game_state.c`): a
fight on screen is the match (1) or the post-match (3), and the results
screen (4), title (2) and front end (0) are not. The attract loop's demo
fights run in the match state too. The title's attract launch (0x00050060;
Japan 0x00052DA0) sets the flag byte to 1 when it starts a demo fight, and
the title's teardowns clear it before a player's mode starts. The flag was
found by static analysis and has not been watched in a run.

The object's fields up to the matrices sit at the same offsets on both.
Japan's were matched by code shape: the same instructions with other
registers and addresses, called from the same places.

`recomp-runtime/program_forwards.c` (Japan: `program_forwards_jp.c`) wraps
that build. Its line `extern void sub_0002A540_gen(void);` tells the lifter
(`--exclude-manual`) to emit the generated body as `sub_0002A540_gen` and
send every call to `sub_0002A540`, which the file defines: the wrapper puts
the free camera's eye, target and field of view in both places and its roll
in the working copy alone, then runs the game's build
(`recomp-runtime/free_camera_adapter.c`). The game then
builds its matrices, and culls, for the free camera, so nothing at the edges
of the new view goes missing. The values stay in the object, since the game
culls against the eye and target it finds there; when the camera is given
back, the game's camera logic takes the object over again. Because the wrap
changes the generated program, `tools/build_game.py` authenticates the
re-lifted program (`PROGRAM_SHA256`). The flying itself is
`recomp-runtime/free_camera.c`, shared with the DOAXBV port's free camera
and tested by `free_camera_test.c`.

The free camera flies the first camera object built after it is taken up; in
fights and their cutscenes that is the main view. It takes the next one
built whenever the one it flies stops being built, and **Next camera** moves
it to the next object the game built in the previous frame.

## Freezing the scene

DOA3 runs its systems as cooperative tasks, one turn each per frame on its own
fiber. The task table at `0x005E5A08` holds 17 records of 32 bytes: `+0` the
state (bit `0x10` running), `+4` frames to wait, `+8` the fiber, `+0xC` the
function; the scheduler keeps the running task's index at `0x005E5C4C`.
`recomp-runtime/scene_freeze_adapter.c` hooks the fiber adapter's
`SwitchToFiber` and, while frozen, declines the turns of tasks that have not
drawn lately (`scene_freeze.c`, shared with the DOAXBV port and tested by
`scene_freeze_test.c`). The drawing tasks keep their turns, so the last state
is drawn again, and presented, every frame from wherever the camera is. Two
tasks that draw nothing are kept too: `0x000B4AC0` lays out the fighters for
the drawing tasks, and `0x0002D060` builds the cameras while the free camera
flies. The game polls the controller from a task the freeze skips, so while
frozen the camera samples it once a frame itself. A frame step lets every
task take its turns until the next frame is presented, then holds the scene
again.

The hooks are installed only with `RECOMP_FREE_CAMERA=1`; without it, input
samples and task switches go through unhooked.

The clean view leaves out the game's draws that are already in screen space
(the life bars, timer, names and subtitles) in `d3d_draw_adapter.c`; DOA3
draws them from the same task as the fighters, so they cannot be left out by
task as in the DOAXBV port. Subtitles are timed by a clock the freeze does not
stop, so a line can end while the scene is frozen. A movie the game draws in
screen space is left out too; H shows it again.

## Keys and the mouse

The input host (`input_host_win32.c`) reads the keys the camera uses for
itself: on Windows with `GetAsyncKeyState` while the game window has the
keyboard, elsewhere from SDL's keyboard state. The keyboard names in this
file are the US layout's: **`**, **\\**, **[** and **]** are the keys at
those positions. A right-mouse drag turns the camera by the pixels moved. On
Windows it honors swapped mouse buttons (the
logical right button) and starts only over the game's window.

For the game, the input host presses controller buttons for some keys: by
default A, S, Z, X, Q, W, E and R press X, Y, A, B, White, Black and the
triggers, the arrows press the d-pad, and Return and Backspace press Start
and Back; `private/keyboard.json` can rebind them (see the README). The free
camera leaves the buttons those keys press out of what it reads while they
are down, since it reads the keys themselves: otherwise holding S would
press Y and reset the view, and the right arrow would take a screenshot.

The swimsuit menu keeps the stick clicks from the game. The input host
hands the camera the pad's R3 apart from the rest of the sample, so the
camera's toggle works with the swimsuits on.

## Options

| Variable | Effect |
|---|---|
| `RECOMP_FREE_CAMERA=1` | Allows the free camera (the launcher's **Free camera**). |
| `RECOMP_SCREENSHOT_DIR` | Folder for screenshots. |
| `RECOMP_FREE_CAMERA_AT=<n>` | Test: takes the camera up at the n-th camera build. |
| `RECOMP_FREE_CAMERA_DRIFT=right,up,forward,turn,pitch` | Test: holds those controls (each -1 to 1) while flying. |
| `RECOMP_FREE_CAMERA_FREEZE_AT=<frame>` | Test: freezes the scene at that presented frame (`RECOMP_FREE_CAMERA_HIDE=1` also hides the overlay). |
| `RECOMP_FREE_CAMERA_TEST_AT=<frame>` | Test: requests a screenshot and moves the chosen fighter's swimsuit on one. |

## Recorded runs

On 2026-10-22, in the attract fight (`--input-start-pulse-at 1000000000`),
with the camera taken by `RECOMP_FREE_CAMERA_AT=9836` at the fight's
close-up, frozen by `RECOMP_FREE_CAMERA_FREEZE_AT=13030` and orbiting with
`RECOMP_FREE_CAMERA_DRIFT=0.25,0,0,-0.2,0`; frame dumps at 2x scale:

- macOS (Apple Silicon, SDL_GPU on Metal): the fight held mid-kick while the
  camera moved around it; with the camera still, frozen frames six seconds
  apart were identical. The clean view left out the attract's logo, and
  `RECOMP_FREE_CAMERA_TEST_AT` saved a 1280x960 PNG of the game's frame and
  moved P1's swimsuit.
- Windows 11 (RTX 3070, Direct3D 11): the same, with the panel (camera,
  frozen, P1's swimsuit) and the keyboard's or, with `SteamDeck=1`, the
  controller's hint drawn over the game; the screenshot left the panel out.

On 2026-10-26, rebased on the Japan main build, on macOS: in Japan 3.1's
attract fight (camera taken at build 3150, frozen at frame 11450, the same
drift), the camera moved around the frozen fighters, frozen frames were
identical, the fighters stayed while frozen, the clean view left out the
logo and the test screenshot was saved; USA 3.0 repeated its run above.

Keys, the mouse and the pad buttons were not pressed in these runs; the
test variables stand in for them. These runs predate the fight-only gate:
the attract fight now keeps the camera off, so the test variables need a
player's fight.
