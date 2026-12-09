/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_STAGE_SELECT_H
#define DOA3_RECOMP_STAGE_SELECT_H

#include "runtime.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stage Select opens on Random (stage_select.c, docs/doa3-select.md), or on
   the row the open hook gives. RECOMP_RANDOM_STAGE_DEFAULT=0 keeps the
   game's row 2; online (a session, SyncTest or an input log) keeps it too. */
void recomp_stage_select_install(bool online);
/* Wrappers program_forwards*.c bind: the open (USA 0x000D0D60, cdecl row)
   and the row input and confirm (USA 0x000D0EC0). */
void recomp_stage_select_open(RecompFunction original);
void recomp_stage_select_input(RecompFunction original);
/* The row the list being opened gives an entry (0 to 13), or 0xff. */
uint8_t recomp_stage_select_row_for_entry(uint8_t entry);
/* Before the open: the row's environment (0 to 2, its day, night or other
   look) the screen shows. */
void recomp_stage_select_show_variant(uint8_t row, uint8_t variant);
/* Asked on a fresh open with the row it would open on (Random, or the
   game's row 2 with the default off); returns the row to open on. */
typedef uint8_t (*RecompStageOpenHook)(uint8_t default_row);
void recomp_stage_select_set_open_hook(RecompStageOpenHook hook);
/* Told the entry and environment of a confirmed row, not of Random. */
typedef void (*RecompStageConfirmHook)(uint8_t entry, uint8_t variant);
void recomp_stage_select_set_confirm_hook(RecompStageConfirmHook hook);

#ifdef __cplusplus
}
#endif

#endif
