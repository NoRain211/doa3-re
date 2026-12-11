<div align="center">

# Shizzo3

**A native PC port of an Xbox fighting game (Windows, macOS & Linux), built by static recompilation, with the goal of rewriting it into readable source.**

[![CI](https://github.com/NoRain211/Shizzo3/actions/workflows/public-ci.yml/badge.svg)](https://github.com/NoRain211/Shizzo3/actions/workflows/public-ci.yml)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
![Platform: Windows, macOS & Linux](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-0078D6)

[Status](docs/bring-up.md) ·
[Report a bug](https://github.com/NoRain211/Shizzo3/issues) ·
[Code signing policy](#code-signing-policy)

<a href="https://discord.gg/dUdgUF4A"><img src="https://img.shields.io/badge/Join%20the%20Discord-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join the Discord" height="30"></a>

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/norainsrecomps)

</div>

> [!IMPORTANT]
> This project ships **no game files**. You need your own legally obtained copy
> of the Xbox game: the **Japan 3.1** disc, the main build, the USA 3.0
> disc, the Europe 3.2 disc (in bring-up) or the 1.46a fan mod of the
> Japan disc. It is not affiliated with or
> endorsed by the game's rights holders.

## About

The original Xbox executable is lifted to C with a static recompiler, then
linked against a hand-written runtime that replaces the Xbox kernel imports
and, one entry point at a time, the Direct3D 8 and DirectSound APIs with native
equivalents: Direct3D 11 (or Vulkan through SDL_GPU) and XAudio2 on Windows,
SDL_GPU (Metal or Vulkan) and SDL3 audio on macOS and Linux. The rest of the
game, including its statically linked libraries, runs as generated code. The
plan is to replace game logic with readable, hand-written source one
data-structure cluster at a time once the game runs.

The runtime comes from the sister project
[ShizzoX](https://github.com/NoRain211/ShizzoX), which is fully playable on
the same approach.

## Status

> [!NOTE]
> **Playable, in early testing.** Intro movie, title, menus, Story, Time
> Attack, Watch and Sparring fights with audio, stage transfers, continue and
> attract mode run on the whole-program recomp. See
> [bring-up](docs/bring-up.md) for run evidence, [history](docs/history.md)
> for how the port got here, and [runtime options](docs/runtime-options.md)
> for settings and runner flags.

The main build is the Japan 3.1 disc (XDK 4134), with 3.1's moves, balance
and costumes; the USA 3.0 disc still builds, and the Europe 3.2 disc (XDK
4134, built from the Japan bindings) is in bring-up. `tools/build_game.py` and
the launcher tell them apart by `default.xbe`, keep each in its own extraction
and play folder (so saves never mix), and the launcher shows which one is
installed. Japan specifics are in [Japan 3.1](docs/doa3-jp-test.md), Europe's
in [Europe 3.2](docs/doa3-eur-test.md). The 1.46a fan mod folder builds
too, from the Japan bindings; see [Fan mod](docs/doa3-pp.md).

| Area | State |
| --- | --- |
| Whole-program lift | Runs from boot to fights, paced to 60 Hz |
| Kernel imports | Shared with ShizzoX |
| D3D8 3925 | Device, frame, draws, textures, vertex programs and viewport bound to the game |
| DirectSound 3936 | Bound; XAudio2 (Windows) or SDL3 (macOS, Linux) output with 3D distance, Doppler and HRTF |
| Vulkan on a Windows HDR display | Presents through an scRGB swapchain at the window's SDR white level, which composes like Direct3D 11; not yet run with HDR on. `RECOMP_D3D_HDR=0` turns it off |
| macOS and Linux | Native builds; see [building on macOS and Linux](docs/building.md) |
| CRI Sofdec movies | Play natively |
| Hand-written game logic | Stage boundary and danger-zone collision |
| ShizzoX swimsuits | Every woman in the cast can wear her swimsuits from the ShizzoX game, switched live in a fight, built from your own copy of that disc |
| Free camera | Take the game's camera and fly it through fights and cutscenes, freeze and step the game, hide the HUD, change swimsuits (with your ShizzoX disc) and save screenshots; see [Free camera](docs/free-camera.md) |

### ShizzoX swimsuits

With your own copy of the game that ShizzoX ports (an `.iso` or its
extracted folder), Kasumi, Ayane, Christie, Tina, Hitomi, Helena and Lei Fang
can each wear any of her 307 swimsuits from that game. They keep their own heads,
hair and moves; the suit is built on the fly from your disc, and skirts swing
and clear the legs, and tassels swing, with that game's own cloth motion. In a fight, click
**L3** (the left stick) on any controller to open the swimsuit menu (click
again to close): its left half dresses P1
and its right half P2. **LB** / **LT** and **RB** / **RT** change the
swimsuits (hold to scroll), **X** / **B** mark a favorite (saved per girl),
and **Y** browses only favorites. A panel lists the controls
while the menu is open, and the keyboard's **1** / **2** switch too. Works on
Japan 3.1 and USA 3.0. The game finds
that game's `.iso` or extracted folder in `private/` (or in a `doaxbv-re`
checkout beside this one); otherwise choose or drop it in the launcher (steps
in [Getting the swimsuits](docs/doaxbv-swimsuits.md#getting-the-swimsuits)). The
suit recipes (`recipes/doaxbv-suits.pack.gz`) ship with the
port; none of that game's data does. See
[ShizzoX swimsuits](docs/doaxbv-swimsuits.md).

### Free camera

Tick **Free camera** in the launcher, then in a fight or cutscene press
**F1** or click the right stick to take the game's camera and fly it: the
sticks or **WASD** and the arrow keys move and look, the triggers or **Q** /
**E** go down and up. **Start** or **P** freezes the game and the right
shoulder or **.** steps it a frame, the left shoulder or **H** hides the
HUD, and the d-pad's left or **\\** turns to a fighter whose swimsuit the
d-pad's up and down change. **F12**, or the d-pad's right while flying,
saves a screenshot to `DOA3` in your Pictures folder. It works on both
Japan 3.1 and USA 3.0. **F3** turns on, or off again, a readout of the frame
rate, the average frame time and the slowest frame of the last second; it
starts off. No control uses Back, which the game acts on first. See [Free camera](docs/free-camera.md).

Offline, hold **Back** (Backspace on the keyboard) for two seconds on any
controller to quit to the desktop: **A** quits once any save in progress is
written, **B** keeps playing. The game still sees the held Back before the
panel opens, so it can reset training or skip a cutscene on the way. A netplay
session keeps the prompt closed. The main menu's last entry, **Quit Game**,
quits without asking on Japan 3.1 and USA 3.0, also once any save is written; Europe 3.2 has no such entry yet, so
quit there with held Back or by closing the window.

`recomp-runtime/` started from ShizzoX at `f6ad13e`. Its ShizzoX address
bindings are gated off; this game's D3D8, DirectSound, XAPI and CRI functions are
re-bound in its adapters.

| Library | Shizzo3 | ShizzoX |
|---------|------|--------|
| XAPILIB, D3DX8, XGRAPHC, XBOXKRNL | 3911 | 4928 |
| D3D8 | 3925 | 4928 |
| DSOUND | 3936 | 4928 |

Both games carry CRI Sofdec (`PSGSFD*`), XPP and DOLBY sections and ship AFS
archives and SFD movies.

## Build the tests from source

The runtime tests build without any game files or submodules:

```powershell
git clone https://github.com/NoRain211/Shizzo3.git
cd Shizzo3
# Windows: put llvm-mingw and CMake on PATH, downloading them into private/ the first time.
$env:PATH = (python -c "import os, sys; sys.path.insert(0, 'tools'); import build_game; print(os.pathsep.join(map(str, build_game.windows_tools())))" | Select-Object -Last 1) + ";$env:PATH"
cmake -S recomp-runtime -B build/recomp-runtime -G "MinGW Makefiles" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build/recomp-runtime
ctest --test-dir build/recomp-runtime --output-on-failure
```

The `$env:PATH` line uses the [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
Clang and `mingw32-make` and the CMake that `tools/build_game.py` pins; on
macOS and Linux skip it and use `-G Ninja` without the compiler options.
Visual Studio 2022 also works: configure with `-G "Visual Studio 17 2022"`
and pass `--config Release` to the build and `-C Release` to `ctest`.

This produces test executables, not the game runner. Passing tests does not
establish game accuracy.

## Set up a local build

```powershell
git submodule update --init
python tools/extract_iso.py <your-game.iso>        # -> private/imported-disc/disc
python tools/xbe_info.py private/imported-disc/disc/default.xbe
```

`extract_iso.py` needs XboxDev
[extract-xiso](https://github.com/XboxDev/extract-xiso/releases) on PATH or at
`tools/artifacts/extract-xiso.exe`. The lift and runner build are in
[docs/bring-up.md](docs/bring-up.md).

## Play

Download the ZIP from the latest
[release](https://github.com/NoRain211/Shizzo3/releases/latest) and extract it
to a folder with a short path. Drag a game ISO or extracted disc folder onto
`Launcher.exe`, or choose it on the launcher's **GAME** page, to build
the game; **START GAME** on that page
plays with the resolution, anti-aliasing, widescreen and volume you pick; see
[docs/test-release.md](docs/test-release.md). The **Version** row on that page
lists the disc versions you have built, and **START GAME** plays the one you
pick; the launcher remembers it, and each version keeps its own saves. After
that, `DOA3.exe` starts the game with those settings. In a checkout,
`python tools/package_test.py --launchers .` builds both exes. On Windows a checkout needs
only Python 3.12+ (the release ZIP carries its own); its first run downloads
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (Clang and make) and
CMake (245 MB, about 850 MB unpacked) into `private/`.
On macOS and Linux, extract the release's
`DOA3-<version>-macOS.tar.gz` or `DOA3-<version>-Linux.tar.gz` and run
`./build_game.sh` with your ISO, then `./launcher.sh` or `./run_game.sh`, or
open `./launcher.sh` and build from its GAME page; see
[docs/building.md](docs/building.md). The game keeps its cache and saves in
`private/play-disc` (USA 3.0; Japan 3.1 in `private/play-disc-jp`) and each
session's log in `private/play-logs`.
The USA and Japan builds also add mod costumes from
[Gultigargar](https://www.freestepdodge.com/threads/dead-or-alive-3-custom-skins-costumes-thread.4698/)
and [usagiZ](https://www.freestepdodge.com/threads/dead-or-alive-3-custom-skins-costumes-thread.4698/page-7#post-417158),
downloaded once from their MediaFire links into the play folder's
`.recomp-storage/partition1/TDATA/54430001`; `build_game.py --no-costumes`
skips them.
To uninstall, delete the folder; free camera screenshots stay in
`Pictures/DOA3`.

### Fan mod

The port also builds the 1.46a fan mod of the Japan disc. You need the
mod already applied: its game folder, or an ISO of it. The build does not
patch a Japan disc, and other versions of the mod are refused.

1. Drag the mod folder, or its `Default.xbe`, onto `Launcher.exe`, or
   choose it on the launcher's **GAME** page. On macOS and Linux, drop it on
   `./launcher.sh`, or run `./build_game.sh "<mod folder>"`. From the
   command line, give the folder, not the XBE:
   `python tools/build_game.py "<mod folder>"`.
2. Select **Build**. The build makes its own play folder,
   `private/play-disc-pp`, and puts the mod costumes in its own save folder
   (`TDATA/54430000`). Files on another drive are copied (about 4.4 GB with
   movies).
3. On the **GAME** page, set **Version** to the 1.46a fan mod and select
   **START GAME**.

The first boot spends about two minutes filling the game's cache behind the
opening movie. Online, fan-mod players meet only other fan-mod players on the
same port version. Details are in [Fan mod](docs/doa3-pp.md).

### Controls

The first connected controller, or the keyboard, drives player 1: arrows are
the D-pad, Enter is Start, Backspace is Back, A and S are X and Y, Z and X
are A and B, Q and W are White and Black, E and R are the triggers, and Tab
is L3, which opens the ShizzoX swimsuit menu.

To rebind the keyboard, create `private/keyboard.json` with the buttons to
change, for example `{"a": "Space", "b": "Ctrl", "start": "F9"}`. Buttons are
up, down, left, right, start, back, a, b, x, y, white, black, ltrig, rtrig
and l3;
keys are A-Z, 0-9, F1-F9, F12, Up, Down, Left, Right, Enter, Backspace,
Space, Tab, Shift, Ctrl and Esc. Buttons you leave out keep their keys,
except that a key you give to one button leaves the button that had it. F10
is a Windows system key and F11 is reserved, so neither can be bound. With
the free camera on, F1, backquote, F12 and P keep their jobs, so a button
bound to one of those does both.

## Display settings

`RECOMP_D3D_SCALE` (1-8, render height multiplier; 3 renders 1920x1440
natively), `RECOMP_D3D_MSAA` (sample count, for example 4) and
`RECOMP_D3D_SMAA=1` (built from the `third_party/smaa` submodule; Direct3D 11
only) work as in ShizzoX.

F11 or Alt+Enter switches between a window and borderless fullscreen.

Widescreen defaults off because the game's box lists no 16:9 support, but the
game honors the dashboard flag that `RECOMP_D3D_WIDESCREEN=1` reports: its 3D
view renders anamorphic 16:9 with a wider horizontal view, and the window
shows it at 16:9. The game leaves its 2D layer at 4:3, so the presenter
narrows screen-space quads that are narrower than the centered 4:3 area by
3/4 toward the center. The HUD, menus and subtitles keep their 4:3 shape;
full-screen fades, backdrops and the already pillarboxed movies are left as
drawn.

`RECOMP_D3D_WIDESCREEN=16:10`, or any `W:H` from 4:3 to 4:1 such as an
ultrawide monitor's `3440:1440`, makes the game render that shape itself:
the runner rewrites the 16:9 constants of its projection and fight camera,
and the presenter narrows the 2D layer to 4:3 of the shape. Wider than 16:9,
the fight camera keeps its 16:9 framing and the view widens around it.
Movies come in a centered 4:3 frame the game sized for 16:9; the presenter
keeps the film's shape, letterboxing 16:9 endings on 16:10 and pillarboxing
them on ultrawide. The launcher's Ultrawide screen uses the primary
monitor's own shape when it is wider than 16:9, up to 4:1, and 64:27
(2560x1080) otherwise.

## Repository layout

| Path | Contents |
| --- | --- |
| [`recomp-runtime/`](recomp-runtime) | Runtime, kernel and input adapters, audio, D3D8 replacements, presentation, tests |
| [`xbe/`](xbe) | XBE parsing and hashing |
| [`tools/`](tools) | ISO extraction, XBE info, lifter submodule, game function lists, build, launcher, packaging and export checks |
| [`third_party/`](third_party) | SMAA submodule |
| [`docs/`](docs) | Bring-up status, lift and build steps, D3D8, audio, input and fiber research |
| `private/` | Ignored local game inputs, generated output and run evidence |

## Contributing

Read the [contribution guide](CONTRIBUTING.md) first. Translation defects are
fixed in the lifter and regenerated; generated game C is never patched by hand.

When [reporting a bug](https://github.com/NoRain211/Shizzo3/issues), include
your build version, steps to reproduce, what happened, your hardware and
controller, and the stop or crash message
([how to read logs](recomp-runtime/README.md#reading-stop-and-crash-logs)).
Remove private paths from logs, and never upload game binaries, generated game
C, assets, extracted filenames, saves, BIOS data or private run evidence.

## AI assistance

This project uses large language models and AI coding agents extensively for
code, reverse-engineering analysis, debugging, tests and documentation. Their
output can contain mistakes; changes are reviewed and tested, and unverified
behavior is tracked as such.

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io/),
certificate by [SignPath Foundation](https://signpath.org/).

The signed files are `Launcher.exe` and `DOA3.exe` in the Windows release ZIP,
from the first release after SignPath Foundation accepts the project; 0.6.6
and earlier are unsigned. GitHub Actions builds them from this repository
([sign-launchers](.github/workflows/sign-launchers.yml)), and an approver signs
off on each release. The game itself is not in the ZIP and is not signed: your
computer builds it from your own disc.

The launcher icon is fan art with Tecmo's characters, so it stays out of the
repository as `private/launcher-icon.ico` (`.png` for macOS and Linux). Local
packaging stops without it, and the workflow restores the `.ico` from the
`LAUNCHER_ICON_ICO` secret (base64) when that is set.

- Committers and reviewers: [NoRain211](https://github.com/NoRain211).
  Pull requests from anyone else are reviewed before they are merged.
- Approvers: [NoRain211](https://github.com/NoRain211)

### Privacy

This program will not transfer any information to other networked systems
unless specifically requested by the user or the person installing or
operating it.

- **Build:** the first build on Windows downloads llvm-mingw, CMake, SDL3,
  Dear ImGui and miniupnpc from GitHub, shaderc from Maven Central and the
  Capstone package from PyPI, and the first USA or Japan build downloads the
  mod costume packs from MediaFire. Those sites see the requests, as with any
  download.
- **Online play:** only the Versus netplay menu goes online. It talks to the
  other player and to the matchmaking server set in its settings (the
  project's server by default). The server sees your public and local network
  addresses, a random player ID this install made, your room and the game
  build, and relays the session's packets when the two players cannot reach
  each other directly. Hosting asks your router, through UPnP, to forward the
  game's UDP port.

## License

Original code and documentation are licensed under
[GPL-3.0-or-later](LICENSE); see also [NOTICE](NOTICE). Third-party components
keep their own licenses. The license grants no rights to the game or its assets.
