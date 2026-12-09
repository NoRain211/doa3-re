/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "combo_hud_model.h"

#include <math.h>
#include <stdio.h>

static int failures;

static void check(bool condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "combo hud model test failed: %s\n", what);
        ++failures;
    }
}

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

int main(void)
{
    /* Settings: names and the custom colour. */
    check(recomp_life_bar_colour_index("blue") == 10u, "blue by name");
    check(recomp_life_bar_colour_index("custom") == RECOMP_LIFE_BAR_CUSTOM, "custom by name");
    check(recomp_life_bar_colour_index("Blue") == RECOMP_LIFE_BAR_DEFAULT, "names are lower case");
    check(recomp_life_bar_colour_index(NULL) == RECOMP_LIFE_BAR_DEFAULT, "no name is the default");
    uint32_t rgb = 0x123456u;
    check(recomp_life_bar_parse_custom("#a0B1c2", &rgb) && rgb == 0xa0b1c2u, "custom with '#'");
    check(recomp_life_bar_parse_custom("00ff00", &rgb) && rgb == 0x00ff00u, "custom without '#'");
    check(!recomp_life_bar_parse_custom("00ff0", &rgb) && rgb == 0x00ff00u, "short custom refused");
    check(!recomp_life_bar_parse_custom("00fg00", &rgb), "non-hex custom refused");
    check(!recomp_life_bar_parse_custom(NULL, &rgb), "missing custom refused");

    /* The colour drawn. */
    check(recomp_life_bar_rgb(RECOMP_LIFE_BAR_DEFAULT, 0x123456u) == 0u, "default keeps the game's");
    check(recomp_life_bar_rgb(1u, 0x123456u) == 0xff2a2au, "red from the table");
    check(recomp_life_bar_rgb(RECOMP_LIFE_BAR_CUSTOM, 0x123456u) == 0x123456u, "custom colour");
    check(recomp_life_bar_rgb(RECOMP_LIFE_BAR_CUSTOM, 0u) == 0x010101u, "custom black is not the default");
    check(recomp_life_bar_rgb(99u, 0u) == 0u, "out of range keeps the game's");

    /* Recolouring keeps alpha and the game's shading. */
    check(recomp_life_bar_recolour(0xffffff6du, 0x2e62ffu) == 0xff2e62ffu, "full brightness takes the colour");
    check(recomp_life_bar_recolour(0x32ffa43cu, 0xff0000u) == 0x32ff0000u, "trail alpha kept");
    check(recomp_life_bar_recolour(0xff3f80e7u, 0xffffffu) == 0xffe7e7e7u, "brightest channel scales");
    check(recomp_life_bar_recolour(0x80000000u, 0xffffffu) == 0x80000000u, "black stays black");

    /* Combo damage under the counter. */
    RecompComboLatch latch = {0u, 0u};
    check(recomp_combo_latch(&latch, false, 0u, 0u) == 0u, "nothing before a combo");
    check(recomp_combo_latch(&latch, true, 2u, 18u) == 18u, "a two-hit combo's damage");
    check(recomp_combo_latch(&latch, true, 3u, 31u) == 31u, "it grows with the combo");
    check(recomp_combo_latch(&latch, true, 3u, 0u) == 31u, "kept after the combo ends");
    check(recomp_combo_latch(&latch, false, 3u, 0u) == 0u, "gone with the counter");
    check(recomp_combo_latch(&latch, true, 5u, 40u) == 40u, "a later combo");
    check(recomp_combo_latch(&latch, true, 2u, 0u) == 0u, "a new combo drops the old damage");
    check(recomp_combo_latch(&latch, false, 0u, 25u) == 0u, "damage without a counter is not shown");

    /* The drain trail turns gold against reddish fills only. */
    check(recomp_life_bar_drain_rgb(0u) == 0u, "default keeps the game's trail");
    check(recomp_life_bar_drain_rgb(recomp_life_bar_rgb(1u, 0u)) == 0xffc21eu, "red fill: gold trail");
    check(recomp_life_bar_drain_rgb(0x800000u) == 0xffc21eu, "dark red custom: gold trail");
    check(recomp_life_bar_drain_rgb(0xff3cf0u) == 0u, "magenta keeps the game's trail");
    check(recomp_life_bar_drain_rgb(0xff8a1eu) == 0u, "orange keeps the game's trail");
    check(recomp_life_bar_drain_rgb(0x500000u) == 0u, "near-black keeps the game's trail");
    check(recomp_life_bar_drain_rgb(0x2e62ffu) == 0u, "blue keeps the game's trail");

    /* A lone hit's damage, and what lands after it before the defender recovers. */
    RecompComboSingle single = {0u, 0u, false};
    check(recomp_combo_single(&single, 0u, false, false, true) == 0u, "nothing before a hit");
    check(recomp_combo_single(&single, 9u, false, false, true) == 0u, "a hazard on a free fighter shows nothing");
    check(recomp_combo_single(&single, 30u, true, false, false) == 30u, "a lone hit");
    check(recomp_combo_single(&single, 10u, false, false, false) == 40u, "a wall after it adds");
    check(recomp_combo_single(&single, 0u, false, false, false) == 40u, "kept while shown");
    check(recomp_combo_single(&single, 0u, false, false, true) == 40u, "kept after the defender recovers");
    check(recomp_combo_single(&single, 3u, false, false, true) == 40u, "no addition once the defender is free");
    check(recomp_combo_single(&single, 15u, true, false, true) == 15u, "the next hit on a free defender starts over");
    check(recomp_combo_single(&single, 15u, true, false, false) == 30u, "a throw's later part adds");
    check(recomp_combo_single(&single, 0u, false, true, false) == 0u, "the counter takes over");
    check(recomp_combo_single(&single, 4u, false, false, false) == 0u, "a fall after the combo is not a lone hit");
    check(recomp_combo_single(&single, 5u, true, false, false) == 5u, "a hit after the counter starts over");
    for (unsigned i = 1u; i < RECOMP_COMBO_SINGLE_FRAMES; ++i) recomp_combo_single(&single, 0u, false, false, false);
    check(recomp_combo_single(&single, 0u, false, false, false) == 0u, "gone after its frames");
    check(recomp_combo_single(&single, 7u, false, false, false) == 12u, "still open: a later fall adds to it");

    /* The line takes the counter's own slot, else the first free one. */
    const int32_t counter_slot[4] = {2, 0, 1, 0};
    const int32_t free_slot[4] = {2, 2, 0, 0};
    const int32_t full[2] = {2, 2};
    check(recomp_combo_damage_slot(counter_slot, 4u) == 2, "the counter's slot");
    check(recomp_combo_damage_slot(free_slot, 4u) == 2, "the first free slot");
    check(recomp_combo_damage_slot(full, 2u) == -1, "popups hold every slot");

    /* Critical stun share and segment. */
    check(near(recomp_critical_share(40u, 10u, 120u), 0.25f), "30 of 120 life");
    check(near(recomp_critical_share(60u, 0u, 30u), 1.0f), "more than the life left fills the bar");
    check(recomp_critical_share(40u, 40u, 120u) == 0.0f, "nothing left once it breaks");
    check(recomp_critical_share(40u, 10u, 0u) == 0.0f, "no life, no share");
    const float fill[8] = {267.0f, 4.0f, -132.0f, -1.5f, 276.0f, 20.0f, -132.5f, -4.0f};
    float segment[8];
    recomp_critical_segment(fill, 0.25f, segment);
    check(near(segment[0], 168.0f) && near(segment[1], 2.875f), "top edge starts three quarters out");
    check(near(segment[2], -33.0f) && near(segment[3], -0.375f), "top edge spans the last quarter");
    check(near(segment[0] + segment[2], fill[0] + fill[2]), "top edge ends at the draining end");
    check(near(segment[4] + segment[6], fill[4] + fill[6]) && near(segment[5] + segment[7], fill[5] + fill[7]),
        "bottom edge ends at the draining end");
    recomp_critical_segment(fill, 1.0f, segment);
    check(near(segment[0], fill[0]) && near(segment[6], fill[6]), "a full share is the whole fill");

    if (failures == 0) printf("combo hud model test passed\n");
    return failures == 0 ? 0 : 1;
}
