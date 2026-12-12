# DOA2U-to-DOA3 Catch-Up Audit and Porting Plan

This document audits merged PRs in `NoRain211/doa2u-re` through release `0.7.5`
(PR `#505`, commit `18daa924`, covering `#294`–`#505`) against `NoRain211/doa3-re`
at `main` (`5a8bbd9`, PR `#164`) and its 19 open PRs (`#165`–`#186`).

It records:
1. Triage of all 19 open DOA3 PRs (keep, merge first, or close as superseded).
2. Netcode, rollback, desync diagnostics, and matchmaker ports (vs DOA2U
   Xbox Live-only changes that do not apply to DOA3).
3. Jukebox and soundtrack import architecture adapted for DOA3.
4. Quality-of-life, launcher, input, free camera, audio, runtime performance,
   graphics, and build/CI ports — split into host-portable work (Tier 1) and
   game-address reverse-engineering work (Tier 2).

---

## 1. Open DOA3 PR Triage (`#165`–`#186`)

`main` (`5a8bbd9`) currently has two inherited CI failures:
- `custody` on Linux (`tools/test_update.py::test_unpack_spares_the_running_bundled_python`
  fails on a `0o644` vs `0o600` zip mode mismatch).
- `runtime-tests-macos` (`recomp-runtime-netplay-lobby` fails because macOS
  `getaddrinfo(..., AF_INET6)` synthesizes `::ffff:127.0.0.1` for `"127.0.0.1"`).

PR `#185` fixes both and is the only open PR with fully green CI.

| PR | Branch | Summary | Verdict | Notes |
|---|---|---|---|---|
| `#185` | `norain/fix-ci-failures` | Linux `test_update.py` mode + macOS `resolve6` IPv4-mapped rejection | **Absorb / Merge first** | Unblocks CI across all branches; included in catch-up. |
| `#170` | `norain/port-doa2u-matchmaker-prs` | 5-line `docs/matchmaking.md` note on DOA2U Live PRs `#332`–`#367` | **Close (superseded)** | Superseded by updated `docs/matchmaking.md` and Section 2.3 below covering through `#505`. |
| `#168` | `norain/port-doa2u-rollback-sync` | Audio ring fill (`dsound_api_adapter.c`, DOA2U `#343`) | **Close once catch-up lands (superseded)** | Missing DOA2U's 300 ms forward-lead cap (`c63d97ac`); absorbed with cap in catch-up. |
| `#175` | `norain/port-doa2u-netplay-stats` | First-gen netplay stats overlay (DOA2U `#382`) | **Close once catch-up lands (superseded)** | Superseded by `#382` + `#481` telemetry (48-sample history ring, jitter, delay, relay, stall flag). |
| `#176` | `norain/port-doa2u-netplay-pacing` | First-gen 1/4-frame slew (`d0ae04f7`) | **Close once catch-up lands (superseded)** | Superseded by DOA2U micro-slew (`af9dfd35`/`49fdd332`/`68c71485`) + `contact_ms` RTT jitter (`cd2f85e0`). |
| `#169` | `norain/port-doa2u-game-features` | Free-camera roll and FOV slider (DOA2U `#366`) | **Close once catch-up lands (or keep if split)** | Absorbed into the free-camera overhaul (`#366` + `#380` photo mode + `#488` HUD/gears/prompts). |
| `#179` | `norain/port-doa2u-photo-mode` | Photo mode (freeze + hidden HUD, DOA2U `#380`) | **Close once catch-up lands (or keep if split)** | Absorbed into the free-camera overhaul. |
| `#186` | `norain/keyboard-controls` | Keyboard port, prompt mode, launcher rebind (DOA2U `#442`) | **Close once catch-up lands (or update)** | Missing `#442` follow-ups (`e3223900`, `4ffb8207`, `7c51f98b`, `7e739da4`) and `#477` `input_bindings` extraction. |
| `#165` | `norain/port-doa2u-launcher-ux` | Build check, lift-skip, update rebuild, PS glyphs (`#294`/`#326`/`#360`/`#365`) | **Keep / Rebase (or absorb launcher parts)** | Rebase after `#185`; coordinate launcher UI edits with `#423` sidebar overhaul and Jukebox page. |
| `#178` | `norain/port-doa2u-display-mode` | Window/borderless/fullscreen display mode (DOA2U `#323` slice) | **Keep / Rebase** | Clean host presenter + launcher slice; rebase after `#185`. |
| `#166` | `norain/port-doa2u-presenter-prs` | Staged SDL_GPU texture uploads (`#298`) and CAS sharpening (`#316`) | **Keep / Rebase** | Independent D3D/SDL_GPU presenter PR; rebase after `#185`. |
| `#167` | `norain/port-doa2u-runtime-hygiene` | Presenter exception logging (`#308`) and lint fixes (`#328`) | **Keep / Rebase** | Small independent hygiene PR; rebase after `#185`. |
| `#174` | `norain/port-doa2u-vulkan-hdr` | Vulkan scRGB HDR presentation (DOA2U `#375`) | **Keep / Rebase** | Independent SDL_GPU Vulkan HDR PR; rebase after `#185`. |
| `#177` | `norain/port-doa2u-vs-prewarm` | Boot-time guest vertex program prewarm (DOA2U `#301`) | **Keep / Rebase** | Contains DOA3-specific Europe/USA vertex program address handling. |
| `#171` | `norain/costume-variant-mirror-match` | Mirror matches on costumes with colour swaps | **Keep / Merge** | DOA3-specific feature; unaffected by DOA2U catch-up. |
| `#172` | `norain/add-vs-cpu-mode` | Versus vs CPU with one controller (DOA2U `#368`) | **Keep / Merge** | DOA3 USA 3.0 hooks; `#480` rematch random re-roll is a Tier 2 follow-up. |
| `#180` | `norain/fix-controller-settings` | Remove dead DOAXBV `controller_settings` hooks | **Keep / Merge** | Clean DOA3 dead-code removal; coordinate with future `#383` bindings. |
| `#182` | `norain/doa3-pp-1.49` | Update DOA3++ accepted hash from 1.46a to 1.49 | **Keep / Merge** | DOA3-specific build update. |
| `#184` | `norain/av-false-positive` | Trim large launcher icons and strip pip from Windows ZIP | **Keep / Merge** | DOA3 release packaging fix. |

---

## 2. Netcode, Rollback, and Matchmaker Improvements

DOA3 uses custom rollback/lockstep room netplay (`netplay.c`, `netplay_session.cpp`,
`rollback.c`, `tools/matchmaker.py` D2MM v2, wire magic `D2RB`, symmetric
room-negotiated input delay, whole-RAM masked desync hashes). DOA2U has an
Xbox Live layer (`live_*`) that DOA3 does not have.

### 2.1 Port Now (P1 and P2)

| Priority | DOA2U Source | Summary | DOA3 Targets |
|---|---|---|---|
| P1 | `#185` / `#400` | Fix `resolve6` IPv4-mapped IPv6 addresses on macOS and `test_update.py` zip file mode | `recomp-runtime/netplay.c`, `netplay_lobby_test.cpp`, `tools/test_update.py` |
| P1 | `#467` (`0d4e30dc`) | Pair netplay builds on Git tree IDs (`recomp-runtime`, `xbe`, `tools/xboxrecomp`) instead of `VERSION`/`HEAD` | `recomp-runtime/CMakeLists.txt`, `tools/package_test.py`, `tools/test_package_test.py`, `docs/matchmaking.md` |
| P1 | `#469` (`15579edd`, part 1) | Frame-1 report-only hash check to separate pre-session boot drift from mid-match desyncs | `recomp-runtime/netplay_session.cpp` |
| P1 | `#343` + `c63d97ac` | Stalled audio ring fill plus 300 ms forward-lead cap (supersedes `#168`) | `recomp-runtime/dsound_api_adapter.c`, `dsound_api_adapter_test.c` |
| P1 | `cd2f85e0` + `d0ae04f7` | `contact_ms` RTT guard, RTT jitter tracking, and `recomp_netplay_input_delay_for` feeding room suggested delay | `recomp-runtime/netplay.c`, `netplay.h`, `netplay_test.c` |
| P1 | `#410` / `#457` (`fbe02721`, `662e5451`) | Matchmaker hot-path optimizations: per-pair cookie cache, one-shot `hmac.digest`, `RELAY_HEAD`, ordered expiry in `sweep`, per-address indexes | `tools/matchmaker.py`, `tools/test_matchmaker.py` |
| P2 | `af9dfd35`, `49fdd332`, `68c71485`, `219c1cad` | Micro-slew frame pacing (1/16-frame steps, 16-frame window, sub-quarter-frame jitter deadzone; supersedes `#176`) | `recomp-runtime/netplay.c`, `netplay.h`, `netplay_session.cpp`, `netplay_test.c` |
| P2 | `#382` + `#481` (`c0194f3f`, `af02540d`, `2148f052`) | Expanded netplay telemetry stats (48-sample history ring, jitter, delay, relay flag, stall flag, host text display; supersedes `#175`) | `recomp-runtime/netplay_stats.c`, `netplay_stats.h`, `netplay_stats_test.c`, `netplay_session.cpp` |
| P2 | `#469` (`15579edd`, part 2) | Bounded confirmed-check-frame masked-RAM desync dumps (`maxDumpsPerBoot=4`) + `tools/desync_diff.py` & tests (kept out of release ZIP) | `recomp-runtime/netplay_desync_dump.*`, `netplay_session.cpp`, `tools/desync_diff.py`, `tools/test_desync_diff.py` |
| P2 | `#411` (`fc51d27e`) | Pack active slots in rollback module snapshots (`kernel_file.c`, `kernel_memory.c` high-water mark, `*_state_equal` skipping stale bytes) | `recomp-runtime/kernel_file.c`, `kernel_memory.c`, `synctest_modules.c`, tests |
| P2 | `#412` (`6aae25a1`) | Linux `userfaultfd` write-protect dirty page tracking in `guest_snapshot.c` (resolves existing `shortcut` comment) | `recomp-runtime/guest_snapshot.c`, `guest_snapshot.h`, tests |

### 2.2 Deferred / Needs Ghidra Verification (P3)

- **#482 (`1115a4e7`) / #426**: Skipping pure-draw guest functions during hidden rollback frames (`RECOMP_HIDDEN_DRAW_SKIP`). Every candidate function must be audited in Ghidra across USA 3.0, JP 3.1, and EUR 3.2 to prove zero RNG/snapshotted-state side effects before enabling.
- **#374 per-side adaptive input delay**: DOA3 negotiates symmetric input delay in the room (`rollback.h` requires equal delay on both sides). Instead of changing the rollback contract mid-match, feed `recomp_netplay_input_delay_for(rtt, jitter, hidden)` into `recomp_netplay_suggested_delay`.

### 2.3 DOA2U Live-Only (Do Not Port to DOA3)

- **Live game state, sessions & handback**: `#343` (Live RNG/Miyama), `#346`, `#347`, `#354`, `#357`, `#358`, `#371`–`#373`, `#414`, `#429`, `#468`, `#470`, `#471`, `#475`, `#486`, `#497`.
- **Live stats, QoS & matchmaker protocol**: `#350`, `#352`, `#353`, `#355`, `#356`, `#359`, `#367`, `#405`, `#458`, `#459`, `#460` (DOA TV), `#461` (DOA3 already has `ADDR6`/LAN punching), `#463` (Ed25519), `#487`, `#496`, `matchmaker_store.py`.
- **Live voice & session chat**: `#476`, `#479`, `#498`, `#500` (Live logon/CPUID/MAC), `#502`, `#504`, `#505`.
- **Mod digest (`#466`) & RLE wire (`#412` `D2R2`)**: DOA3 uses `D2RB` (fits 1185-byte relay cap) and pairs on `RECOMP_NETPLAY_BUILD` + XBE SHA; Jukebox slots are disabled when `online = true`.

---

## 3. Jukebox Feature Port

DOA3's existing `custom_music.cpp` and `soundtrack_adapter.c` are dormant DOAXBV
Xbox Custom Soundtracks code gated behind `RECOMP_DOAXBV_BINDINGS`. DOA3 plays
BGM through CRI AFS/ADX from `bgm.afs` (cached from `D:` to `Z:`).

### 3.1 Key DOA3 Archive Differences

- **Same ADX codec**: Encoding 3, 18-byte frames, 44.1 kHz stereo, 2048-byte
  aligned, with native header loops on looping tracks. DOA2U's `adx_decoder.c`,
  `adx_encoder.c`, and `adx_encode_tool.c` port directly.
- **Index-based slots (no AFS name table)**: DOA3's `bgm.afs` has no attribute
  name table (25 real tracks + 1 filler on USA/`++`; 26 real tracks + 1 filler
  on JP/EUR). Slots are addressed by index via a lightweight `afs_slots.[ch]`
  overlay rather than DOA2U's full name-based `mod_loader.c`.
- **`D:` to `Z:` cache-copy safety**: DOA3's cache worker copies `bgm.afs` from
  `D:` to `Z:`. The overlay must attach only to read-only handles opened for
  playback (never corrupting the `D:`-to-`Z:` copy or write handles).
- **Loudness leveling**: DOA3's native BGM averages approximately `-23.5 dBFS`
  (vs DOA2U's `-17.0 dBFS`). `import_soundtrack.py` targets DOA3's loudness
  when DOA3 is the host game.
- **Online/replay safety**: Booting with `online = true` (netplay, replay,
  synctest) disables Jukebox slot swaps so peers read pristine disc bytes.

### 3.2 Components to Port

1. **ADX codec & tool**: `recomp-runtime/adx_decoder.[ch]`, `adx_encoder.[ch]`,
   `adx_encode_tool.c`, unit tests, and `public-export.json`
   `byte_literal_exceptions` for the synthetic test ADX header.
2. **AFS slot overlay**: `recomp-runtime/afs_slots.[ch]` + unit tests, attached
   in `kernel_file.c` with `entry_start` callback for track-change detection.
3. **Jukebox runtime & preview audio**: `recomp-runtime/jukebox.[ch]`,
   `jukebox_import.[ch]`, `jukebox_toast.[ch]`, unit tests, audio output slot
   `259` (`RECOMP_AUDIO_OUTPUT_JUKEBOX_SLOT`) in `audio_output.h`,
   `audio_output_xaudio2.cpp`, `audio_output_sdl.cpp`, `runner.cpp` boot/pump/toast
   wiring, and `synctest_modules.c` reset.
4. **Soundtrack importer & editor**: `tools/import_soundtrack.py`,
   `tools/disc_source.py`, `tools/xact.py`, `tools/jukebox_editor.cs`, and their
   unit tests (supporting importing soundtracks from DOA2U, DOAXBV, DOA4, DOA1U,
   and DOA3 discs, with loop-preserving leveling `#336`/`#339` and fast parallel
   encoding `#448`).
5. **Launcher Jukebox page**: Add JUKEBOX tab (Import Disc + Edit Tracks) to
   `tools/launcher.cs`, `tools/launcher_sdl.cpp`, and `tools/launcher_macos.swift`.

---

## 4. QoL, Launcher, Input, Camera, Audio, Graphics & Build Ports

### 4.1 Tier 1 — Host/Runtime Portable Now (No New DOA3 Ghidra RE)

| Area | DOA2U PRs | Summary & DOA3 Target |
|---|---|---|
| **Audio Perf** | `#434` (`c09f97ed`) | Vectorized HRTF filter (`dsound_hrtf.c`) and DirectSound adapter fixes |
| **Runtime Perf & Crash Logs** | `#424` (`c87a4202`), `#415` (`42c3f378`), `#387` (`fba39fdd`) | Cache hot-path env lookups, module+offset in crash logs (`host_diagnostics.cpp`), prevent Release folding in `sse_semantics_test.c` |
| **Build & Packaging** | `#503` (`408a7b43`), `#431` (`9e2c9486`), `#294` (`e5c574e7`) | Clear stale CMake cache (`CMAKE_HOME_DIRECTORY`, `_deps/*-subbuild`, `*-build`) in `build_game.py`; initial build speedups |
| **Launcher Overhaul** | `#318` (`1a02e769`), `#423` (`399131ae`, `32edb5a1`), `#315` (`670f9155`) | Network share launch, sidebar rail, parity & settings safety across `launcher.cs`, `launcher_sdl.cpp`, `launcher_macos.swift`, plus Jukebox page |
| **Input & Keyboard** | `#442` follow-ups (`e3223900`, `4ffb8207`, `7c51f98b`, `7e739da4`), `#477` (`input_bindings.[ch]`), `#383` (`controller_names.[ch]`) | Keyboard port, rebind, extracted binding store, controller name identification |
| **Free Camera & Photo Mode** | `#366` (`#169`), `#380` photo half (`#179`), `#488` HUD/speed gears/prompts | Unified free-camera + photo mode + speed gears and HUD prompt overhaul |
| **D3D / Presenter** | `#418` (`63c3b52c`), `#430` (`dd4217b1`), `#348` (`291ca847`), `#311`/`#312` (D3D12 SDL_GPU), `#319`/`#394` (SSAO), `#321`/`#322` (texture dump/replace), `#396` (per-pixel lighting) | Port `#418` & `#430` hot-path improvements now; track larger graphics features (`#311`/`#319`/`#321`/`#396`) as dedicated presenter PRs after `#166`/`#174`/`#177`/`#178` land |

### 4.2 Tier 2 — Requires DOA3 Game-Address RE (Ghidra)

These DOA2U features hook game-specific memory addresses or menus that differ
across DOA3 USA 3.0, JP 3.1, and EUR 3.2 (Ghidra MCP was offline during this
audit and is required before hooking):

- **PC Settings in-game page (`#323` menu half, `#380` Quick Settings, `#381`, `#409`, `#419`, `#489`, `#493`)**: Host settings model is portable, but injecting the page into DOA3's Options/Sparring pause menus needs per-region menu hooks (or a runner-drawn overlay modelled on `netplay_menu.cpp`).
- **Free-camera fight-mode gating (`#495`) & near-clip offset (`#488` object write)**: Needs DOA3 fight-mode global and camera near-plane struct offset.
- **VS CPU rematch random re-roll (`#480`)**: Needs DOA3 `REMATCH_PICKS` equivalent on top of `#172`.
- **Stage/Select memory & random stage default (`#378`/`#440`, `#474`, `#393`)**: Needs DOA3 select cursor and stage-select hooks.
- **XMB title menu categories (`#438`)**: Needs DOA3 main-menu entry enumeration hooks.
- **Game lettering (`#379`), Frame Data / Meter / Skill Info / Hold Feedback / Combo HUD (`#384`, `#385`, `#407`, `#417`, `#446`, `#450`, `#481` Skill Info, `#490`, `#492`)**: Pure layout/meter models are portable, but live fighter frame/stun/life-bar state reads require DOA3 `doa3_fighter.h` field mapping.
- **Lifter flag liveness (`#451`)**: DOA2U pins `codex/doa2u-recipe` (`5d35259`) while DOA3 pins `codex/doa3-recipe` (`4f5b0f3`). Must be ported onto `NoRain211/xboxrecomp`'s `codex/doa3-recipe` branch and pinned in `public-export.json`.
- **Decompiled combat/render routines (`#425`, `#483`)**: DOA2U-specific functions; only the shared ABI/harness pattern is reusable.
