/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hud_text.h"

#include <stddef.h>

/* The composition half of the HUD text: style resolution, the row layout and
   the draw callbacks. The game's text engine arrives through the binding, so
   nothing here names a guest address. See hud_text.h. */

const float recomp_hud_text_scale = 1.0f;

static RecompHudTextDrawFn draws[RECOMP_HUD_TEXT_MAX_DRAWS];
static size_t draw_count;
static RecompHudTextGuest guest;

void recomp_hud_text_style(RecompHudTextStyle *style)
{
    if (style == NULL) return;
    *style = (RecompHudTextStyle){recomp_hud_text_scale, 0u, RECOMP_HUD_TEXT_LEFT, RECOMP_HUD_TEXT_TOP};
}

/* A style with every field usable: a scale inside the range the engine keeps,
   and an alignment it has. */
static void resolved_style(const RecompHudTextStyle *in, RecompHudTextStyle *out)
{
    if (in == NULL) {
        recomp_hud_text_style(out);
        return;
    }
    *out = *in;
    if (!(out->scale > 0.0f)) out->scale = recomp_hud_text_scale;
    if (out->scale < 0.2f) out->scale = 0.2f;
    if (out->scale > 4.0f) out->scale = 4.0f;
    if (out->align > RECOMP_HUD_TEXT_RIGHT) out->align = RECOMP_HUD_TEXT_LEFT;
    if (out->valign > RECOMP_HUD_TEXT_BOTTOM) out->valign = RECOMP_HUD_TEXT_TOP;
}

bool recomp_hud_text_add_draw(RecompHudTextDrawFn draw)
{
    if (draw == NULL) return false;
    for (size_t i = 0u; i < draw_count; ++i)
        if (draws[i] == draw) return true;
    if (draw_count == RECOMP_HUD_TEXT_MAX_DRAWS) return false;
    draws[draw_count++] = draw;
    return true;
}

void recomp_hud_text_remove_draw(RecompHudTextDrawFn draw)
{
    for (size_t i = 0u; i < draw_count; ++i) {
        if (draws[i] != draw) continue;
        for (; i + 1u < draw_count; ++i) draws[i] = draws[i + 1u];
        --draw_count;
        return;
    }
}

bool recomp_hud_text_has_draws(void)
{
    return draw_count != 0u;
}

unsigned recomp_hud_text_run_draws(void)
{
    for (size_t i = 0u; i < draw_count; ++i) draws[i]();
    return (unsigned)draw_count;
}

void recomp_hud_text_bind(const RecompHudTextGuest *binding)
{
    if (binding != NULL && binding->prepare != NULL && binding->draw != NULL) guest = *binding;
    else guest = (RecompHudTextGuest){NULL, NULL};
}

/* One prepared run at the position and edges the style gives. */
static bool draw_run(const char *text, int x, int y, unsigned align, unsigned valign,
    const RecompHudTextStyle *style)
{
    if (guest.draw == NULL || guest.prepare == NULL) return false;
    if (text == NULL || *text == '\0') return false;
    if (!guest.prepare(text)) return false;
    return guest.draw(x, y, align, valign, style->scale, style->colour);
}

bool recomp_hud_text_draw(const char *text, int x, int y, const RecompHudTextStyle *style)
{
    RecompHudTextStyle resolved;

    resolved_style(style, &resolved);
    return draw_run(text, x, y, resolved.align, resolved.valign, &resolved);
}

bool recomp_hud_text_row(const char *label, const char *value, int x, int y, int width,
    const RecompHudTextStyle *style)
{
    RecompHudTextStyle resolved;
    const bool has_label = label != NULL && *label != '\0';
    const bool has_value = value != NULL && *value != '\0';

    if (!has_label && !has_value) return false;
    resolved_style(style, &resolved);
    if (width < 0) width = 0;

    /* The row's own align moves the whole span, and each part keeps the edge
       it belongs to inside it. */
    const int shift = resolved.align == RECOMP_HUD_TEXT_CENTRE ? width / 2
                    : resolved.align == RECOMP_HUD_TEXT_RIGHT ? width : 0;
    const int left = x - shift, right = left + width;

    bool drawn = true;
    if (has_label)
        drawn = draw_run(label, left, y, RECOMP_HUD_TEXT_LEFT, resolved.valign, &resolved) && drawn;
    if (has_value)
        drawn = draw_run(value, right, y, RECOMP_HUD_TEXT_RIGHT, resolved.valign, &resolved) && drawn;
    return drawn;
}
