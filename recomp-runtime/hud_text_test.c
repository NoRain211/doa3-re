/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hud_text.h"

#include <stdio.h>
#include <string.h>

/* The HUD text composition: style defaults, the row layout and the callback
   list, against a binding that records what it was asked to draw. The game
   half (hud_text_doa3.c) is exercised in game, not here. */

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

typedef struct Run {
    char text[RECOMP_HUD_TEXT_CHARS];
    int x, y;
    unsigned align, valign;
    float scale;
    uint32_t colour;
} Run;

static Run runs[8];
static unsigned run_count;
static bool prepared;          /* the binding accepted the last prepare */
static bool guest_ready;       /* the binding would draw */
static char prepared_text[RECOMP_HUD_TEXT_CHARS];

static bool record_prepare(const char *text)
{
    snprintf(prepared_text, sizeof prepared_text, "%s", text);
    prepared = text[0] != '\0';
    return prepared;
}

static bool record_draw(int x, int y, unsigned align, unsigned valign, float scale, uint32_t colour)
{
    if (!guest_ready || !prepared) return false;
    if (run_count == sizeof runs / sizeof runs[0]) return false;
    Run *run = &runs[run_count++];
    snprintf(run->text, sizeof run->text, "%s", prepared_text);
    run->x = x;
    run->y = y;
    run->align = align;
    run->valign = valign;
    run->scale = scale;
    run->colour = colour;
    return true;
}

static void reset_runs(void)
{
    run_count = 0u;
    prepared = false;
    prepared_text[0] = '\0';
}

static unsigned calls[RECOMP_HUD_TEXT_MAX_DRAWS + 1];
static void callback_0(void) { ++calls[0]; }
static void callback_1(void) { ++calls[1]; }
static void callback_2(void) { ++calls[2]; }
static void callback_3(void) { ++calls[3]; }
static void callback_4(void) { ++calls[4]; }
static void callback_5(void) { ++calls[5]; }
static void callback_6(void) { ++calls[6]; }
static void callback_7(void) { ++calls[7]; }
static void callback_8(void) { ++calls[8]; }

int main(void)
{
    const RecompHudTextGuest guest = {record_prepare, record_draw};
    RecompHudTextStyle style;

    /* Without a binding nothing is drawn. */
    reset_runs();
    guest_ready = true;
    check(!recomp_hud_text_draw("x", 1, 2, NULL), "no binding draws nothing");
    check(!recomp_hud_text_row("a", "b", 0, 0, 10, NULL), "no binding draws no row");

    recomp_hud_text_bind(&guest);
    reset_runs();

    /* The default style is the game's own size at the left edge, top, in the
       game's own colour. */
    recomp_hud_text_style(&style);
    check(style.scale == recomp_hud_text_scale && style.align == RECOMP_HUD_TEXT_LEFT &&
          style.valign == RECOMP_HUD_TEXT_TOP && style.colour == 0u, "default style");

    /* A run reaches the binding with its position, edges and scale. */
    check(recomp_hud_text_draw("HOLD OK", 40, 50, NULL), "draw passes through");
    check(run_count == 1u && strcmp(runs[0].text, "HOLD OK") == 0, "the text arrives");
    check(runs[0].x == 40 && runs[0].y == 50, "x and y arrive");
    check(runs[0].align == RECOMP_HUD_TEXT_LEFT && runs[0].valign == RECOMP_HUD_TEXT_TOP, "left and top");
    check(runs[0].scale == recomp_hud_text_scale, "the game's scale");
    check(runs[0].colour == 0u, "the game's own colour");

    /* A colour the caller picks arrives as it is. */
    RecompHudTextStyle blue = {recomp_hud_text_scale, 0xff0071fdu, RECOMP_HUD_TEXT_LEFT, RECOMP_HUD_TEXT_TOP};
    reset_runs();
    check(recomp_hud_text_draw("+3", 0, 0, &blue), "a coloured run draws");
    check(runs[0].colour == 0xff0071fdu, "the colour arrives");

    /* An empty run is not prepared at all. */
    reset_runs();
    check(!recomp_hud_text_draw("", 0, 0, NULL), "empty text draws nothing");
    check(prepared_text[0] == '\0', "empty text is not prepared");

    /* The binding's refusals are the caller's. */
    reset_runs();
    guest_ready = false;
    check(!recomp_hud_text_draw("x", 0, 0, NULL), "a refused draw reports false");
    guest_ready = true;

    /* Out-of-range style fields are made usable, not passed through. */
    RecompHudTextStyle odd = {0.0f, 0u, 9u, 9u};
    reset_runs();
    check(recomp_hud_text_draw("x", 0, 0, &odd), "an odd style still draws");
    check(runs[0].scale == recomp_hud_text_scale, "zero scale is the game's");
    check(runs[0].align == RECOMP_HUD_TEXT_LEFT && runs[0].valign == RECOMP_HUD_TEXT_TOP,
          "odd edges are left and top");
    RecompHudTextStyle small = {0.01f, 0u, 0u, 0u};
    reset_runs();
    recomp_hud_text_draw("x", 0, 0, &small);
    check(runs[0].scale == 0.2f, "the scale floor");
    RecompHudTextStyle large = {9.0f, 0u, 0u, 0u};
    reset_runs();
    recomp_hud_text_draw("x", 0, 0, &large);
    check(runs[0].scale == 4.0f, "the scale ceiling");

    /* A row puts its label at the left edge and its value at the right. */
    reset_runs();
    check(recomp_hud_text_row("Startup", "13", 100, 200, 150, NULL), "a row draws");
    check(run_count == 2u, "two parts");
    check(strcmp(runs[0].text, "Startup") == 0 && runs[0].x == 100 &&
          runs[0].align == RECOMP_HUD_TEXT_LEFT, "the label at the left edge");
    check(strcmp(runs[1].text, "13") == 0 && runs[1].x == 250 &&
          runs[1].align == RECOMP_HUD_TEXT_RIGHT, "the value ends at the right edge");
    check(runs[0].y == 200 && runs[1].y == 200, "one line");

    /* The row's own align places the whole span. */
    RecompHudTextStyle centred = {1.0f, 0u, RECOMP_HUD_TEXT_CENTRE, RECOMP_HUD_TEXT_MIDDLE};
    reset_runs();
    recomp_hud_text_row("L", "V", 100, 200, 40, &centred);
    check(runs[0].x == 80 && runs[1].x == 120, "a centred row spans its width about x");
    check(runs[0].valign == RECOMP_HUD_TEXT_MIDDLE && runs[1].valign == RECOMP_HUD_TEXT_MIDDLE,
          "the row's vertical edge");

    RecompHudTextStyle right = {1.0f, 0u, RECOMP_HUD_TEXT_RIGHT, RECOMP_HUD_TEXT_BOTTOM};
    reset_runs();
    recomp_hud_text_row("L", "V", 100, 200, 40, &right);
    check(runs[0].x == 60 && runs[1].x == 100, "a right-aligned row ends at x");

    /* An empty part is left out; both empty draws nothing. */
    reset_runs();
    check(recomp_hud_text_row("Only", "", 0, 0, 80, NULL), "an empty value is left out");
    check(run_count == 1u && strcmp(runs[0].text, "Only") == 0, "the label alone");
    reset_runs();
    check(recomp_hud_text_row(NULL, "9", 0, 0, 80, NULL), "an empty label is left out");
    check(run_count == 1u && strcmp(runs[0].text, "9") == 0 && runs[0].x == 80, "the value alone");
    reset_runs();
    check(!recomp_hud_text_row("", NULL, 0, 0, 80, NULL), "an empty row draws nothing");

    /* A negative width is a zero-width row. */
    reset_runs();
    recomp_hud_text_row("L", "V", 10, 0, -5, NULL);
    check(runs[0].x == 10 && runs[1].x == 10, "a negative width is zero");

    /* Registration keeps one copy, drops NULL and stops at the limit. */
    check(!recomp_hud_text_add_draw(NULL), "NULL is not a callback");
    check(!recomp_hud_text_has_draws(), "nothing yet");
    check(recomp_hud_text_add_draw(callback_0), "the first callback");
    check(recomp_hud_text_add_draw(callback_0), "the same callback again");
    check(recomp_hud_text_run_draws() == 1u && calls[0] == 1u, "it runs once a frame");
    check(recomp_hud_text_add_draw(callback_1), "the second callback");
    check(recomp_hud_text_run_draws() == 2u && calls[1] == 1u, "both run");
    check(recomp_hud_text_add_draw(callback_2), "three");
    check(recomp_hud_text_add_draw(callback_3), "four");
    check(recomp_hud_text_add_draw(callback_4), "five");
    check(recomp_hud_text_add_draw(callback_5), "six");
    check(recomp_hud_text_add_draw(callback_6), "seven");
    check(recomp_hud_text_add_draw(callback_7), "the eighth");
    check(!recomp_hud_text_add_draw(callback_8), "a ninth is refused");
    check(recomp_hud_text_run_draws() == RECOMP_HUD_TEXT_MAX_DRAWS, "the full list runs");

    recomp_hud_text_remove_draw(callback_0);
    memset(calls, 0, sizeof calls);
    check(recomp_hud_text_run_draws() == RECOMP_HUD_TEXT_MAX_DRAWS - 1u, "a removed callback is gone");
    check(!calls[0], "and it did not run");
    static void (*const rest[RECOMP_HUD_TEXT_MAX_DRAWS - 1])(void) = {
        callback_1, callback_2, callback_3, callback_4, callback_5, callback_6, callback_7};
    for (unsigned i = 0u; i < RECOMP_HUD_TEXT_MAX_DRAWS - 1u; ++i) recomp_hud_text_remove_draw(rest[i]);
    check(!recomp_hud_text_has_draws(), "an empty list");
    check(recomp_hud_text_run_draws() == 0u, "nothing runs");

    if (failures != 0) fprintf(stderr, "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
