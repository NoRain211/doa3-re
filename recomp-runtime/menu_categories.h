/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_MENU_CATEGORIES_H
#define DOA3_RECOMP_MENU_CATEGORIES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Title menu categories, after DOA2U's XMB-style menu (doa2u-re #438): related
   modes share one carousel slot, which shows the selected one's own label and
   picture; Up and Down on the d-pad pick another. The model works on the
   game's order list (the table index at each carousel position), so the
   game's readers, drawers and confirm follow the selection with no hook of
   their own. menu_quit.c feeds it from its build and update wrappers.

   Opt-in: RECOMP_TITLE_CATEGORIES=1. Off, nothing here runs. */

#define RECOMP_MENU_CATEGORY_MAX_POSITIONS 0x80u

/* Reads RECOMP_TITLE_CATEGORIES, forgets any selection, and returns whether
   categories are on. Call at each boot. */
bool recomp_menu_categories_install(void);

/* After the game lists its entries. `modes` is the mode of each table index
   (`tables` of them); `order` and `*count` are the listed table indices and
   their number, condensed in place: the members of a category that are
   listed share the position of the first, which holds the selected one. A
   category with one listed member is left alone. A selection survives a new
   list while its mode is still listed. */
void recomp_menu_categories_build(const uint32_t *modes, unsigned tables, uint8_t *order, uint8_t *count);

/* Moves the selection of the category at `position` by `step` (+1 next, -1
   previous, wrapping) and writes its table index to order[position]. Returns
   false when that position is no category. */
bool recomp_menu_categories_cycle(uint8_t *order, unsigned count, unsigned position, int step);

#ifdef __cplusplus
}
#endif

#endif
