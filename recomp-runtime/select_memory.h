/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_SELECT_MEMORY_H
#define DOA3_RECOMP_SELECT_MEMORY_H

#include "runtime.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* With RECOMP_REMEMBER_PICKS=1, Character Select starts each pad on its last
   confirmed character and costume row, and Stage Select on the last
   confirmed stage (select_memory.c). The picks are kept in <path>
   (private/last-picks.json). Online (a session, SyncTest or an input log)
   keeps the game's defaults. Installs the stage select's hooks. */
void recomp_select_memory_install(const char *path, bool online);
/* Wrappers program_forwards*.c bind: a pad's select reset (USA 0x000C5460,
   Japan 0x000CD4E0, Europe 0x000CD580), USA's select init (0x000C55D0),
   which resets the pads inline, and the costume confirm (USA 0x000C7200,
   Japan 0x000CC760, Europe 0x000CC800). */
void recomp_select_memory_reset(RecompFunction original);
void recomp_select_memory_init(RecompFunction original);
void recomp_select_memory_confirm(RecompFunction original);

#ifdef __cplusplus
}
#endif

#endif
