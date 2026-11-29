# DOA3++ 1.49

DOA3++ is a fan mod of Japan 3.1. Its `default.xbe` keeps Japan's section
layout and XDK 4134 libraries, so the port builds it from the Japan recipe and
bindings. The user supplies the modded disc folder (or an ISO of it).

## What the mod changes in the XBE

- `.text`: five small patches in game code (constants, one call removed with
  NOPs, and one call into new code). None of the patched functions is
  hand-replaced, so the lift picks them up.
- `.rdata` and `.data`: move names, text, and move and menu tables. The
  runner maps these from the disc's XBE at run time, so they need nothing.
- One new routine at 0x002355E0, written over a debug path string in
  `.rdata`. The lifter treats `.rdata` as data, so
  `tools/doa3-jp/manual_functions.json` marks the address as manual and
  `recomp-runtime/doa3_pp.c` implements it. Japan 3.1 never calls that
  address, so its program pin stays the same.
- The certificate's title ID is 0x54430000 (Japan is 0x54430001), so saves
  and the mod costume packs go to `TDATA/54430000`.
- The mod does not update the section digests. A build with
  `-DRECOMP_DOA3_PP=ON` defines `RECOMP_DOA3_PP_BINDINGS`, and that build's
  runner checks the whole `default.xbe` against the v1.49 SHA-256 instead
  of the section digests. It refuses any other XBE, including Japan 3.1.

## Build

`tools/build_game.py` recognizes the DOA3++ `default.xbe`, lifts it with
`tools/doa3-jp`, checks the generated program against its own pin in
`VERSIONS`, and configures the runner with `-DRECOMP_DOA3_PP=ON`. That
option implies `RECOMP_DOA3_JP`. The play folder is `private/play-disc-pp`,
and the runner goes to `build/recomp-program-pp`. Netplay matches only other
DOA3++ builds, because the build ID includes the program manifest.

## Runs

These runs are from 1.46a. 1.49 changes no `.text` bytes and not the
routine at 0x002355E0 (only `.rdata`, `.data`, the title image and the
certificate's version), so it lifts to the same program as 1.46a; it has been
built but not yet played.

Windows, D3D11, with scripted START and A presses. On first boot the game
copies its main data archive to the Z: cache while the opening movie plays. Later
boots reached the DOA3++ title, Story character select, and a Story fight
(Kasumi v Brad Wong) with damage, KO, replay, Continue and Game Over. After
that, attract mode cycled stages and demo fights. A trace showed one call to
0x002355E0 during a fight, for an action that takes the clearing path. The
halving path was not observed in play; `doa3_pp_test.c` covers it.

Mod costumes: the build installed 217 of the packs' 220 into
`TDATA/54430000`, and the game read them from there. Kasumi's select list
went past the game's 9 rows (COS.30 and later), with Left and Right
flipping pages, and the pack costumes' portraits showed. COS.22 (`kas22`)
loaded into a Story fight against Bayman.

Netplay: `--netplay-host` and `--netplay-join` over loopback, on one machine,
each runner in its own hard-linked play folder, with scripted A presses on
both sides. The players reached a Versus fight (Kasumi v Hayate) and played
through rounds, the replay and the win screen. Guest RAM was identical on
both sides at session frame 4,000, both with input delay 2 (no rollbacks)
and with input delay 0 (64 and 58 rollbacks).
