/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_HUD_TEXT_H
#define DOA3_RECOMP_HUD_TEXT_H

#include "runtime.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Text the runner draws in the game's own lettering, for host overlays such as
   Sparring's readouts.
 *
 * This file is the game-independent half: it owns the style, the row layout
 * and the list of draw callbacks. The game half (hud_text_doa3.c) binds the
 * game's text engine through RecompHudTextGuest and runs the callbacks once a
 * frame from its one hook, just before the frame's 2D sprites are flushed.
 * Nothing here reads guest memory, so the composition can move to the shared
 * runtime (docs/adr/0001-shared-runtime.md) unchanged.
 *
 * A draw callback is the only place these calls work: recomp_hud_text_draw and
 * _row return false anywhere else, because the game's text is queued into the
 * 2D list that exists only during the frame. */

enum {
    RECOMP_HUD_TEXT_CHARS = 96,     /* one drawn line, its end included */
    RECOMP_HUD_TEXT_MAX_DRAWS = 8,  /* draw callbacks at once */
};

/* Where x sits relative to the run: its left edge, centre or right edge. */
typedef enum RecompHudTextAlign {
    RECOMP_HUD_TEXT_LEFT = 0,
    RECOMP_HUD_TEXT_CENTRE = 1,
    RECOMP_HUD_TEXT_RIGHT = 2,
} RecompHudTextAlign;

/* Where y sits relative to the run: its top, middle or bottom edge. */
typedef enum RecompHudTextVAlign {
    RECOMP_HUD_TEXT_TOP = 0,
    RECOMP_HUD_TEXT_MIDDLE = 1,
    RECOMP_HUD_TEXT_BOTTOM = 2,
} RecompHudTextVAlign;

typedef struct RecompHudTextStyle {
    float scale;        /* 0 keeps recomp_hud_text_scale; 0.2 to 4 */
    uint32_t colour;    /* ARGB; 0 keeps the game's own colour for the frame */
    uint8_t align;      /* RecompHudTextAlign */
    uint8_t valign;     /* RecompHudTextVAlign */
} RecompHudTextStyle;

/* The game's own size: scale 1.0, which the help line draws at. */
extern const float recomp_hud_text_scale;

/* Left and top at the given position, at the game's size. */
void recomp_hud_text_style(RecompHudTextStyle *style);

/* A function that draws this frame's readouts with recomp_hud_text_draw and
   recomp_hud_text_row. */
typedef void (*RecompHudTextDrawFn)(void);

/* Registers or removes a draw callback; at most RECOMP_HUD_TEXT_MAX_DRAWS.
   Adding a function twice keeps one. False for NULL or a full list. The list
   outlives recomp_hud_text_install. */
bool recomp_hud_text_add_draw(RecompHudTextDrawFn draw);
void recomp_hud_text_remove_draw(RecompHudTextDrawFn draw);

/* Whether a frame has anything to draw, and the binding's way to run them
   once. run_draws returns how many callbacks ran. */
bool recomp_hud_text_has_draws(void);
unsigned recomp_hud_text_run_draws(void);

/* The game's text engine, supplied by the binding.
 *
 * prepare copies one line into the engine's own buffer and returns false when
 * nothing is drawable (NULL, empty, or characters the engine cannot print).
 * draw queues the prepared line, x and y in the game's 640x480 2D space, the
 * two alignments in the enums above, the scale, and colour (ARGB; 0 draws in
 * whichever colour the game's own drawing state holds). It returns false when
 * the engine cannot draw: before its UI has loaded, or outside a frame. */
typedef struct RecompHudTextGuest {
    bool (*prepare)(const char *text);
    bool (*draw)(int x, int y, unsigned align, unsigned valign, float scale, uint32_t colour);
} RecompHudTextGuest;

void recomp_hud_text_bind(const RecompHudTextGuest *guest);

/* Draws one run at a 640x480 position. False for empty text, before the game's
   UI has loaded, outside a draw callback, or when the binding is absent. */
bool recomp_hud_text_draw(const char *text, int x, int y, const RecompHudTextStyle *style);

/* A label and a value on one row spanning width pixels from the position the
   style gives: the label at the row's left edge, the value ending at its right
   edge, as the game's info bars lay them out. An empty label or value is left
   out. True when every non-empty part was drawn. The row's own align places
   the whole span; a part keeps its own edge. */
bool recomp_hud_text_row(const char *label, const char *value, int x, int y, int width,
    const RecompHudTextStyle *style);

/* ---- The DOA3 binding (hud_text_doa3.c); USA only for now ---- */

/* Takes the text buffer and the engine's descriptor from the guest heap and
   binds the guest calls. Call at each boot, after the XBE is mapped. */
void recomp_hud_text_install(void);

/* program_forwards.c wraps the frame's 2D pass (0x00065500), whose flush
   draws the queued sprites; this runs the callbacks just before it. */
void recomp_hud_text_frame(RecompFunction original);

/* True once the game's lettering can be drawn: its glyph records and their
   texture are loaded. */
bool recomp_hud_text_ready(void);

#ifdef __cplusplus
}
#endif

#endif
