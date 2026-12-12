/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_COMBO_HUD_H
#define DOA3_RECOMP_COMBO_HUD_H

#include "d3d_presenter.h"
#include "runtime.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fight HUD additions ported from the DOA2U port (combo_hud.c): the combo's
   damage under the game's hit counter, the critical stun's share of the
   life bar (USA 1.0; Japan 3.1 draws its own), and the life bar colour.
   Each boot reads RECOMP_COMBO_DAMAGE, RECOMP_CRITICAL_STUN,
   RECOMP_LIFE_BAR_COLOUR and RECOMP_LIFE_BAR_CUSTOM, which the launchers set
   from private/launcher.json. Online the life bar keeps its own colour and
   draws no critical segment, so both players' guest RAM matches; the damage
   line, drawn by the host from guest RAM, stays. */
void recomp_combo_hud_install(bool online);
/* The runner's overlay hook: draws the combo damage over a shown frame. */
void recomp_combo_hud_overlay(const RecompD3dPresenterTarget *target);
RecompFunction recomp_combo_hud_lookup_manual(uint32_t guest_address);
/* The forwards files wrap the combo damage pass (USA 0x000B91E0, Japan
   0x000BEDE0, Europe 0x000BF020) to see each frame's damage for the lone-hit
   readout. */
void recomp_combo_hud_damage_pass(RecompFunction original);

#ifdef __cplusplus
}
#endif

#endif
