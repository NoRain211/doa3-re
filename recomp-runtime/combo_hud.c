/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "combo_hud.h"
#include "combo_hud_model.h"
#include "d3d_frame_adapter.h"
#include "doa3_build.h"
#include "kernel_abi.h"
#include "overlay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The DOA2U port's fight HUD additions on DOA3 (doa2u-re fc91170, eb3a74c,
   29f0abc). Addresses are USA 3.0, Japan 3.1 and Europe 3.2 (Europe's
   record layout and code match Japan's; docs/doa3-hud-text.md).

   Hit counter (USA 0x000528E0, Japan 0x000559A0), per attacking side s:
   hits at COUNTER + 16 s, a frame timer at COUNTER + 12 + 16 s (64 when a
   hit lands). It draws at y HUD_Y + 0x48, the first digit at x 48 from the
   side's origin (side 1: 491, read from COUNTER_ORIGIN; a tens digit sits
   one DIGIT_STEP left of it). The hit popups (USA 0x00054940 on) stack from
   y HUD_Y + 0x60, 19 apart, in nine slots per side (SLOTS: 0 free, 2 a
   popup); the counter holds one too (1, USA 0x00051EF0) and draws nothing
   there.

   Combo damage (USA 0x000B91E0, Japan 0x000BEDE0): while the attacker's
   combo flag (fighter + 0x5C) is set, each hit's damage is added to the
   defender's COMBO_DAMAGE + 4 d instead of the life bar's draining
   segment; the combo's end (USA 0x000BA030) moves it there and clears it.

   Sparring and its Training are battle modes 7 and 11: the HUD draws
   Sparring's own panel, with its damage, in place of the life bars.

   The damage line is read from guest RAM and drawn by the host, so it
   changes nothing the game sees and stays on online. The game calls the
   counter and popups directly, so drawing it with the game's sprites would
   need the lifter to wrap them, which changes the authenticated generated
   program (tools/build_game.py VERSIONS).

   Life bars (USA 0x00066350, Japan 0x0006A870) store each bar's fill in a
   record: its two edges at + 0x28 (Japan + 0x2C), {x, y, dx, dy} each, the
   extent toward the draining end; its four vertex colours at + 0x68
   (Japan + 0x8C), lerped from the game's five health colours; the damage
   trail's four vertex colours at + 0x78 to + 0x84 (Japan + 0x9C to + 0xA8):
   0x80FFFFFF at the fill's end (+ 0x78, + 0x80) fading to the fill's colour
   at 20% alpha at the far end (+ 0x7C, + 0x84); the fighter at + 0x88 (Japan + 0xBC). The fill is untextured. A draw-list
   callback (USA 0x00067110 and 0x00067140 for Tag's partner bars, Japan
   0x0006B180 and 0x0006B1C0, Europe 0x0006AFB0 and 0x0006AFF0) draws both sides' fills later, through
   0x00066B70 (USA: ECX the record, EAX a byte, 1). The game calls it
   through a pointer, so the lifted program reaches it through
   recomp_lookup_manual with no change to the generated code.

   Critical stun (USA 0x000B2BD0): CRITICAL + d is 1 while fighter d is in
   one, CRITICAL_ALLOWS + 2 d the damage it allows (60, 40, 20, the opening
   hit's damage + 20, or 25 for one character) and CRITICAL_TAKEN + 2 d the
   damage taken in it; past the allowance it breaks. USA 1.0 shows none of
   it. Japan 3.1 draws the share left as a blinking segment of its own
   (0x0006A870, from 0x009B2434, 0x009B2740, 0x009B28A4), so this adds the
   segment on USA only. */
enum {
    FIGHTERS = DOA3(0x00484c48u, 0x0059cf58u, 0x0059d998u),
    FIGHTER_STRIDE = 0x68u,
    FIGHTER_LIFE = 0x20u,
    FIGHTER_INCOMING = 0x22u,                    /* u16: damage taken this frame */
    FIGHTER_CLASS = 0x33u,                       /* motion class: 0 free; 2, 3, 5, 14, 16 its own move */
    FIGHTER_COMBO = 0x5cu,                       /* 1 from an attack's first hit to its combo's end */
    BATTLE_MODE = DOA3(0x0048a528u, 0x005a2858u, 0x005a3298u),
    MODE_SPARRING = 7u,
    MODE_SPARRING_TRAINING = 11u,
    HUD_Y = DOA3(0x00491a54u, 0x00c59448u, 0x00c144c0u),
    HUD_FRAMES = DOA3(0x00491d74u, 0x005a8a8cu, 0x005a94ccu), /* counts while the life bars show */
    COUNTER = DOA3(0x004917e0u, 0x005a8570u, 0x005a8fb0u),
    COUNTER_TIMER = 0x0cu,
    COUNTER_STRIDE = 0x10u,
    COUNTER_ORIGIN = DOA3(0x00305874u, 0x00304754u, 0x00305154u),
    DIGIT_STEP = DOA3(0x00305870u, 0x00304750u, 0x00305150u),
    COUNTER_FIRST_X = 48u,
    SLOTS = DOA3(0x00491940u, 0x005a86d0u, 0x005a9110u),
    SLOT_COUNT = 9u,
    POPUP_Y = 0x60u,
    POPUP_STEP = 19u,
    COMBO_DAMAGE = DOA3(0x0085ce88u, 0x009b3788u, 0x0096e7e8u),

    BAR_CALLBACK = 0x00067110u,                 /* USA keys; Japan and Europe map in program_forwards_jp.c / _eur.c */
    PARTNER_BAR_CALLBACK = 0x00067140u,
    BAR_RECORD = DOA3(0x00491e50u, 0x00c6b250u, 0x00c262c0u),
    BAR_RECORD_SIDE = DOA3(0x130u, 0x198u, 0x198u),
    BAR_RECORD_PARTNER = DOA3(0x98u, 0xccu, 0xccu),
    BAR_FILL = DOA3(0x28u, 0x2cu, 0x2cu),
    BAR_COLOURS = DOA3(0x68u, 0x8cu, 0x8cu),
    BAR_TRAIL_COLOUR = DOA3(0x7cu, 0xa0u, 0xa0u), /* the trail's far end, bar-coloured at 20% alpha */
    BAR_FIGHTER = 0x88u,                         /* USA */
    BAR_RECORD_SIZE = 0x8cu,                     /* USA, up to the fighter */

    FILL_DRAW = 0x00066b70u,                     /* USA */
    CRITICAL = 0x0085ba78u,                      /* USA */
    CRITICAL_TAKEN = 0x0085ba98u,
    CRITICAL_ALLOWS = 0x0085bd88u,
    CRITICAL_COLOUR = 0x60000000u,               /* black at 38%, as the DOA2U port */
};

extern void sub_00067110(void);
extern void sub_00067140(void);
extern void sub_0006B180(void);
extern void sub_0006B1C0(void);
extern void sub_0006AFB0(void);
extern void sub_0006AFF0(void);

static struct {
    bool online;
    bool damage_shown;
    bool critical_shown;
    uint32_t life_rgb;                           /* 0: the game's own colours */
    RecompComboLatch latch[2];
    RecompComboSingle single[2];                 /* per attacking side */
    unsigned single_added[2];                    /* damage the side dealt since the last present */
    bool single_attack[2];
    uint32_t hud_frames;
    unsigned stale;                              /* presents since HUD_FRAMES moved */
} hud;

static bool env_flag(const char *name, bool fallback)
{
    const char *text = getenv(name);
    return text == NULL || *text == '\0' ? fallback : strcmp(text, "0") != 0;
}

void recomp_combo_hud_install(bool online)
{
    hud.online = online;
    hud.damage_shown = env_flag("RECOMP_COMBO_DAMAGE", true);
    hud.critical_shown = env_flag("RECOMP_CRITICAL_STUN", true);
    uint32_t custom = 0xffffffu;
    recomp_life_bar_parse_custom(getenv("RECOMP_LIFE_BAR_CUSTOM"), &custom);
    hud.life_rgb = recomp_life_bar_rgb(recomp_life_bar_colour_index(getenv("RECOMP_LIFE_BAR_COLOUR")), custom);
    memset(hud.latch, 0, sizeof hud.latch);
    memset(hud.single, 0, sizeof hud.single);
    memset(hud.single_added, 0, sizeof hud.single_added);
    memset(hud.single_attack, 0, sizeof hud.single_attack);
    hud.hud_frames = 0u;
    hud.stale = 0u;
}

/* ---- Combo damage ------------------------------------------------------ */

static bool fight_hud(void)
{
    const uint8_t mode = *recomp_memory(BATTLE_MODE, 1u);
    return mode != MODE_SPARRING && mode != MODE_SPARRING_TRAINING;
}

/* Lone hits (doa2u-re a4f0387): every hit's damage waits in the defender's
   FIGHTER_INCOMING until the combo damage pass (USA 0x000B91E0, Japan
   0x000BEDE0, Europe 0x000BF020) consumes it, once a frame. The attacker's
   FIGHTER_COMBO is 1 for an attack's damage (the strike, throw and hold hits
   set it with the first hit) and 0 for damage no attack claims, such as a
   wall, a fall or a stage hazard. Read before the pass, never written. Online
   a rollback runs frames again, so the readout stays off there. */
void recomp_combo_hud_damage_pass(RecompFunction original)
{
    if (!hud.online && hud.damage_shown) {
        for (unsigned d = 0u; d < 2u; ++d) {
            const uint32_t defender = FIGHTERS + FIGHTER_STRIDE * d, attacker = FIGHTERS + FIGHTER_STRIDE * (1u - d);
            const unsigned incoming = *recomp_memory_u16(defender + FIGHTER_INCOMING);
            if (incoming == 0u) continue;
            hud.single_added[1u - d] += incoming;
            if (*recomp_memory(attacker + FIGHTER_COMBO, 1u) == 1u) hud.single_attack[1u - d] = true;
        }
    }
    original();
}

/* Out of its reaction: free (class 0) or in a move of its own. */
static bool fighter_free(unsigned side)
{
    const uint8_t motion = *recomp_memory(FIGHTERS + FIGHTER_STRIDE * side + FIGHTER_CLASS, 1u);
    return motion == 0u || motion == 2u || motion == 3u || motion == 5u || motion == 14u || motion == 16u;
}

/* "N DAMAGE" in the popup slot side s's counter holds, else the first free
   one: the first digits line up on side 0, the right ends on side 1. */
static void draw_damage(unsigned side, unsigned damage, unsigned hits)
{
    int32_t slots[SLOT_COUNT];
    recomp_guest_load(slots, SLOTS + 4u * SLOT_COUNT * side, sizeof slots);
    const int slot = recomp_combo_damage_slot(slots, SLOT_COUNT);
    if (slot < 0) return;
    char text[24];
    snprintf(text, sizeof text, "%u DAMAGE", damage > 9999u ? 9999u : damage);
    const float scale = 2.0f;
    const float width = recomp_overlay_text_width(text, scale);
    const float y = (float)(*recomp_memory_u16(HUD_Y) + POPUP_Y + POPUP_STEP * (unsigned)slot);
    float x = (float)COUNTER_FIRST_X;
    if (side == 1u) {
        const float first = (float)(*recomp_memory_u16(COUNTER_ORIGIN) + COUNTER_FIRST_X) -
            (hits >= 10u ? (float)*recomp_memory_u16(DIGIT_STEP) : 0.0f);
        x = first + width > 628.0f ? 628.0f - width : first;
    }
    recomp_overlay_text(x + 1.0f, y + 1.0f, scale, 0xc0000000u, text);
    recomp_overlay_text(x, y, scale, 0xffffffffu, text);
}

void recomp_combo_hud_overlay(const RecompD3dPresenterTarget *target)
{
    if (!hud.damage_shown) return;
    /* A HUD that stops being drawn keeps its counter's timer: show only
       while the HUD advances HUD_FRAMES, allowing a repeated present. */
    const uint32_t frames = *recomp_memory_u32(HUD_FRAMES);
    hud.stale = frames != hud.hud_frames ? 0u : hud.stale < 255u ? hud.stale + 1u : hud.stale;
    hud.hud_frames = frames;
    const bool drawn = frames != 0u && hud.stale < 3u && fight_hud();
    bool any = false;
    for (unsigned side = 0u; side < 2u; ++side) {
        const uint32_t counter = COUNTER + COUNTER_STRIDE * side;
        const unsigned hits = *recomp_memory_u32(counter);
        const bool shown = drawn && (int32_t)*recomp_memory_u32(counter + COUNTER_TIMER) > 0 && hits >= 2u;
        const unsigned damage = recomp_combo_latch(&hud.latch[side], shown, hits,
            *recomp_memory_u32(COMBO_DAMAGE + 4u * (1u - side)));
        const unsigned single = recomp_combo_single(&hud.single[side], drawn ? hud.single_added[side] : 0u,
            hud.single_attack[side], shown, !drawn || fighter_free(1u - side));
        hud.single_added[side] = 0u;
        hud.single_attack[side] = false;
        if (damage != 0u) draw_damage(side, damage, hits);
        else if (single != 0u) draw_damage(side, single, 1u);
        else continue;
        any = true;
    }
    if (any) recomp_overlay_submit(target, recomp_overlay_display_aspect());
}

/* ---- Life bars --------------------------------------------------------- */

static uint32_t bar_record(unsigned side, unsigned partner)
{
    return BAR_RECORD + BAR_RECORD_SIDE * side + BAR_RECORD_PARTNER * partner;
}

/* The bar's colours, in the order they are recoloured and put back. */
static uint32_t bar_colour_at(uint32_t record, unsigned i)
{
    static const uint32_t offsets[6] = {BAR_COLOURS, BAR_COLOURS + 4u, BAR_COLOURS + 8u, BAR_COLOURS + 12u,
        BAR_TRAIL_COLOUR, BAR_TRAIL_COLOUR + 8u};
    return record + offsets[i];
}

#ifndef RECOMP_DOA3_JP_BINDINGS
/* After the fills, the critical stun's damage left as a darker segment at
   the draining end of the fighter's fill, drawn as the game draws a fill. */
static void critical_segment(uint32_t record)
{
    const uint32_t fighter = *recomp_memory_u32(record + BAR_FIGHTER);
    if (fighter < FIGHTERS || (fighter - FIGHTERS) % FIGHTER_STRIDE != 0u) return;
    const unsigned d = (fighter - FIGHTERS) / FIGHTER_STRIDE;
    if (d > 1u || *recomp_memory(CRITICAL + d, 1u) != 1u) return;
    const float share = recomp_critical_share(*recomp_memory_u16(CRITICAL_ALLOWS + 2u * d),
        *recomp_memory_u16(CRITICAL_TAKEN + 2u * d), *recomp_memory_u16(fighter + FIGHTER_LIFE));
    if (!(share > 0.0f)) return;
    float fill[8], segment[8];
    recomp_guest_load(fill, record + BAR_FILL, sizeof fill);
    recomp_critical_segment(fill, share, segment);

    /* A copy of the record on the guest stack: the segment, four dark
       colours, and a fighter whose trail is empty (a zero at + 0x28). */
    const uint32_t saved_esp = recomp_runtime.registers.esp;
    recomp_runtime.registers.esp -= 0x100u;
    const uint32_t copy = recomp_runtime.registers.esp, empty = copy + 0xa0u, mode = copy + 0xe0u;
    memcpy(recomp_memory(copy, BAR_RECORD_SIZE), recomp_memory(record, BAR_RECORD_SIZE), BAR_RECORD_SIZE);
    recomp_guest_store(copy + BAR_FILL, segment, sizeof segment);
    for (unsigned i = 0u; i < 4u; ++i) *recomp_memory_u32(copy + BAR_COLOURS + 4u * i) = CRITICAL_COLOUR;
    memset(recomp_memory(empty, 0x30u), 0, 0x30u);
    *recomp_memory_u32(copy + BAR_FIGHTER) = empty;
    *recomp_memory(mode, 1u) = 1u;
    recomp_runtime.registers.ecx = copy;
    recomp_runtime.registers.eax = mode;
    kernel_call_guest(FILL_DRAW, NULL, 0u);
    recomp_runtime.registers.esp = saved_esp;
}
#endif

/* Recolours both sides' fills for the game's draw, then puts the game's
   colours back. A reddish fill would hide the trail's far end, so the trail
   fades to gold there instead (doa2u-re 9da3a29). */
static void draw_bars(unsigned partner, void (*original)(void))
{
    const bool colour = !hud.online && hud.life_rgb != 0u;
    const uint32_t drain = recomp_life_bar_drain_rgb(hud.life_rgb);
    const uint32_t trail_rgb = drain != 0u ? drain : hud.life_rgb;
    uint32_t saved[2][6];
    for (unsigned side = 0u; colour && side < 2u; ++side) {
        for (unsigned i = 0u; i < 6u; ++i) {
            uint32_t *at = recomp_memory_u32(bar_colour_at(bar_record(side, partner), i));
            saved[side][i] = *at;
            *at = recomp_life_bar_recolour(*at, i < 4u ? hud.life_rgb : trail_rgb);
        }
    }
    original();
    for (unsigned side = 0u; colour && side < 2u; ++side)
        for (unsigned i = 0u; i < 6u; ++i) *recomp_memory_u32(bar_colour_at(bar_record(side, partner), i)) = saved[side][i];
#ifndef RECOMP_DOA3_JP_BINDINGS
    if (partner == 0u && hud.critical_shown && !hud.online) {
        const RecompRegisters registers = recomp_runtime.registers;
        critical_segment(bar_record(0u, 0u));
        critical_segment(bar_record(1u, 0u));
        recomp_runtime.registers = registers;
    }
#endif
}

static void bars(void) { draw_bars(0u, DOA3(sub_00067110, sub_0006B180, sub_0006AFB0)); }
static void partner_bars(void) { draw_bars(1u, DOA3(sub_00067140, sub_0006B1C0, sub_0006AFF0)); }

RecompFunction recomp_combo_hud_lookup_manual(uint32_t guest_address)
{
    /* Temporary game seam: the life bar draw callbacks, wrapped (not
       replaced) for the colour and the critical segment. */
    switch (guest_address) {
    case BAR_CALLBACK: return bars;
    case PARTNER_BAR_CALLBACK: return partner_bars;
    default: return NULL;
    }
}
