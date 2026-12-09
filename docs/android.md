# Android (test)

Status: test. The runner boots and plays on Android x86-64 (MSI App Player,
Android 9), and a netplay session with the Windows runner matched guest RAM
through 7,200 frames of a scripted fight. It has not run on an arm64 phone.

Like the desktop runner, the APK holds code generated from your disc, so you
build it on your own computer from your own disc and never share it. The
release archives hold no game files and no APK.

## Build

On Windows, Linux or macOS, with the tools from [building.md](building.md)
and a JDK 17 or newer (`javac` on `PATH`, or `JAVA_HOME`):

```bash
python tools/build_game.py /path/to/doa3.iso --android
```

`./build_game.sh /path/to/doa3.iso --android` does the same on Linux and
macOS. The build lifts the disc as the desktop build does, then:

1. On its first run, downloads the Android NDK, build tools, platform tools,
   CMake and the Android platform into `private/android` (about 1 GB, 4 GB
   unpacked), checked against the SHA-1s in Google's repository index. Using
   them accepts the
   [Android SDK License Agreement](https://developer.android.com/studio/terms).
2. Builds shaderc from pinned sources, once per ABI. The presenter loads it
   to compile the game's shaders on the device.
3. Builds the runner for `arm64-v8a` (phones) and `x86_64` (emulators).
4. Packs both into `private/DOA3.apk` (`DOA3-jp.apk` for Japan 3.1), signed
   with a key made once in `private/android/debug.keystore`, so a later
   build installs over the last one.

## Install

With the device connected over adb (USB debugging, or an emulator's adb
port), add `--android-install`:

```bash
python tools/build_game.py /path/to/doa3.iso --android --android-install
```

This installs the APK, opens the app once so it makes its own files folder,
and copies the play folder there without its cache and saves. Set
`ANDROID_SERIAL` when more than one device is connected; MSI App Player
also shows a phantom `emulator-5554`, so use `127.0.0.1:5555` there.

To install by hand, install the APK, open DOA3 once, then copy the disc's
files into `Android/data/io.github.norain211.doa3re/files/play-disc/` with
`adb push`. Copy every file: a disc with missing movies stops on a black
screen.

One app holds one disc version: building Japan 3.1 replaces USA 3.0.

## The files folder

`Android/data/io.github.norain211.doa3re/files/` stands in for the checkout:

| Path | Purpose |
|---|---|
| `play-disc/` | The disc. The game keeps its cache and saves in `play-disc/.recomp-storage`. |
| `runner.log` | The runner's output for the last session. |
| `runner.env` | `KEY=VALUE` lines, the variables `run_game.py` sets on the desktop (see [runtime-options.md](runtime-options.md)). |
| `runner.args` | Runner options, one per line, after a default `--xbe play-disc/default.xbe`. |

## Controls

A controller that Android sees as a gamepad drives player 1, as on the
desktop, and the keyboard keeps its desktop keys. There are no touch
controls. MSI App Player and BlueStacks keep a USB controller for their own
key mapping by default: set **Settings > Gamepad > Gamepad input settings**
to **ON**, then restart the player.

## Online

Online play uses the same Versus netplay menu, and the Android runner pairs
with desktop runners of the same release. Both players' disc files must
match: a disc whose movies are 8 KB stubs desyncs at frame 30 against a
full disc, on any platform, because the game keeps every file's size in
guest RAM. Build with movies (the default) to play desktop players.

## Not done

- Leaving the app (Home, a call) can stop the game; start it again.
- No settings screen: use `runner.env`.
- No touch controls.
- Not run on an arm64 phone, Android 11 or later, or a Mali GPU.
