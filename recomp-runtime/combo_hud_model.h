/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_COMBO_HUD_MODEL_H
#define DOA3_RECOMP_COMBO_HUD_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The game-free part of the fight HUD additions (combo_hud.c): the life bar
   colours, the combo damage shown under the hit counter, and the critical
   stun's share of the life bar. Plain functions, no guest memory. */

/* The life bar colours, in the DOA2U port's PC Settings order: the game's
   own, 16 to pick from, and Custom (launcher.json's lifeBarCustom). */
enum {
    RECOMP_LIFE_BAR_DEFAULT = 0,
    RECOMP_LIFE_BAR_CUSTOM = 17,
    RECOMP_LIFE_BAR_COLOURS = 18,
};
/* launcher.json's lifeBarColour names, and their colours as 0xRRGGBB (0 for
   Default and Custom). */
extern const char *const recomp_life_bar_names[RECOMP_LIFE_BAR_COLOURS];
extern const uint32_t recomp_life_bar_rgb_table[RECOMP_LIFE_BAR_COLOURS];

/* A lifeBarColour name's index; Default for NULL or an unknown name. */
unsigned recomp_life_bar_colour_index(const char *name);
/* lifeBarCustom, "RRGGBB" with an optional '#', as 0xRRGGBB. False, and
   *rgb untouched, when it is not one. */
bool recomp_life_bar_parse_custom(const char *text, uint32_t *rgb);
/* The colour to draw: 0 keeps the game's own; Custom black is 0x010101. */
uint32_t recomp_life_bar_rgb(unsigned colour, uint32_t custom_rgb);
/* The drain trail's colour for a life bar colour: the game's red trail
   vanishes against a reddish fill, so it turns gold (PC Settings' gold,
   0xFFC21E) there; 0 keeps the game's own trail colour. */
uint32_t recomp_life_bar_drain_rgb(uint32_t life_rgb);
/* One of the game's bar vertex colours (0xAARRGGBB) in rgb: its brightest
   channel scales rgb, so the game's shading stays; alpha is kept. */
uint32_t recomp_life_bar_recolour(uint32_t argb, uint32_t rgb);

/* The damage under one side's hit counter. The game adds a combo's damage
   to the defender while the combo lasts and clears it when the combo ends,
   but the counter stays up a little longer: keep the last value until the
   counter goes, or a new combo starts. */
typedef struct RecompComboLatch {
    unsigned hits;
    unsigned damage;
} RecompComboLatch;
/* shown: the counter is up; hits: its number; now: the defender's combo
   damage this frame. Returns the damage to show, 0 for none. */
unsigned recomp_combo_latch(RecompComboLatch *latch, bool shown, unsigned hits, unsigned now);

/* The damage of a lone hit, which the counter does not show. An attack's
   damage starts the readout for RECOMP_COMBO_SINGLE_FRAMES; any damage while
   the defender is still in its reaction (a wall or fall after the hit, a
   throw's later parts) adds to it, and the next hit once the defender is free
   again starts over. Damage with no attack and no open readout (a stage
   hazard on a free fighter) shows nothing. The counter taking over ends it. */
enum { RECOMP_COMBO_SINGLE_FRAMES = 64 };
typedef struct RecompComboSingle {
    unsigned damage;
    unsigned frames;
    bool open;          /* the defender has not recovered since the readout began */
} RecompComboSingle;
/* Once a frame. added: damage the defender took this frame; attack: some of
   it was an attack's; counter_shown: the hit counter is up; defender_free:
   the defender is out of its reaction. Returns the damage to show, 0 for none. */
unsigned recomp_combo_single(RecompComboSingle *single, unsigned added, bool attack, bool counter_shown,
    bool defender_free);

/* The hit popups stack under the counter in slots of one line: 0 free, 1
   held by the counter itself (it draws nothing there), 2 a popup. The
   damage line's slot of count: the counter's, else the first free; -1 when
   popups hold them all. */
int recomp_combo_damage_slot(const int32_t *slots, unsigned count);

/* The critical stun's damage left before it breaks, as a share of the life
   bar's fill: (allows - taken) / life, from 0 to 1. */
float recomp_critical_share(unsigned allows, unsigned taken, unsigned life);
/* The life bar's fill as the game keeps it: two edges, each a start point
   (x, y) and its extent (dx, dy) toward the draining end:
   {x0, y0, dx0, dy0, x1, y1, dx1, dy1}. out is the share of it at the
   draining end. */
void recomp_critical_segment(const float fill[8], float share, float out[8]);

#ifdef __cplusplus
}
#endif

#endif
