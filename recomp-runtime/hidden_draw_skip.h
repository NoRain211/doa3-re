/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RECOMP_HIDDEN_DRAW_SKIP_H
#define RECOMP_HIDDEN_DRAW_SKIP_H

#include "runtime.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Skips audited pure-draw game functions while rollback runs frames again
   (docs/rollback-netcode.md, "Hidden draw skips"; DOA2U #482 and #426).

   DOA3 hashes all of guest RAM, so a function may be bound only when its
   whole call tree writes no guest memory outside its own stack frame, calls
   no RNG, and has the same RET N in USA 3.0, Japan 3.1 (and DOA3++) and
   Europe 3.2. A wrong skip desyncs netplay silently. The audit has found no
   such function yet, so nothing is bound. */

/* True only while a netplay session runs a frame again (netplay_session.cpp). */
bool recomp_netplay_hidden_frame(void);

/* Where the skip asks whether this frame is hidden. NULL (the default) never
   skips. netplay_session.cpp installs recomp_netplay_hidden_frame; tests
   install their own, so they need not link the session. */
void recomp_hidden_draw_skip_set_source(bool (*hidden)(void));

/* RECOMP_NETPLAY_SKIP_HIDDEN_DRAWS: on unless set to 0. Tests override it. */
bool recomp_hidden_draw_skip_enabled(void);
void recomp_hidden_draw_skip_set_enabled(bool enabled);

/* Calls skipped since start; a host-side count, not guest or rollback state. */
uint64_t recomp_hidden_draw_skip_count(void);

/* Runs body, or on a hidden frame returns as body would without running it:
   pops the return address and ret_bytes of stdcall arguments (RET N). */
void recomp_hidden_draw_skip_call(RecompFunction body, uint32_t ret_bytes);

/* Wraps sub_<hex> in program_forwards*.c. The lifter only renames a body to
   sub_<hex>_gen when it reads the extern on a line of its own, so write it
   out before the macro:
     extern void sub_00012345_gen(void);
     RECOMP_HIDDEN_DRAW_SKIP(00012345, 4u) // RET 4, audited in the doc */
#define RECOMP_HIDDEN_DRAW_SKIP(hex, ret_bytes) \
    void sub_##hex(void) \
    { \
        recomp_hidden_draw_skip_call(sub_##hex##_gen, (ret_bytes)); \
    }

#ifdef __cplusplus
}
#endif

#endif
