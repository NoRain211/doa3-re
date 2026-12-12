/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "combo_hud_model.h"

#include <ctype.h>
#include <string.h>

const char *const recomp_life_bar_names[RECOMP_LIFE_BAR_COLOURS] = {
    "default", "red", "orange", "gold", "yellow", "lime", "green", "teal", "cyan",
    "sky", "blue", "indigo", "purple", "magenta", "pink", "white", "silver", "custom",
};

const uint32_t recomp_life_bar_rgb_table[RECOMP_LIFE_BAR_COLOURS] = {
    0u, 0xff2a2au, 0xff8a1eu, 0xffc21eu, 0xfff23au, 0xa6ff2eu, 0x2ee05au, 0x1ec8aau, 0x2ee6ffu,
    0x6ab8ffu, 0x2e62ffu, 0x6a3cf0u, 0xa64cffu, 0xff3cf0u, 0xff7ac8u, 0xffffffu, 0xb4b8c8u, 0u,
};

unsigned recomp_life_bar_colour_index(const char *name)
{
    for (unsigned i = 0u; name != NULL && i < RECOMP_LIFE_BAR_COLOURS; ++i)
        if (strcmp(name, recomp_life_bar_names[i]) == 0) return i;
    return RECOMP_LIFE_BAR_DEFAULT;
}

bool recomp_life_bar_parse_custom(const char *text, uint32_t *rgb)
{
    if (text == NULL) return false;
    if (*text == '#') ++text;
    if (strlen(text) != 6u) return false;
    uint32_t value = 0u;
    for (unsigned i = 0u; i < 6u; ++i) {
        const int c = tolower((unsigned char)text[i]);
        if (!isxdigit(c)) return false;
        value = value << 4 | (uint32_t)(isdigit(c) ? c - '0' : c - 'a' + 10);
    }
    *rgb = value;
    return true;
}

uint32_t recomp_life_bar_rgb(unsigned colour, uint32_t custom_rgb)
{
    if (colour >= RECOMP_LIFE_BAR_COLOURS) return 0u;
    if (colour != RECOMP_LIFE_BAR_CUSTOM) return recomp_life_bar_rgb_table[colour];
    custom_rgb &= 0xffffffu;
    return custom_rgb != 0u ? custom_rgb : 0x010101u; /* black, not the game's own */
}

uint32_t recomp_life_bar_drain_rgb(uint32_t life_rgb)
{
    const unsigned r = life_rgb >> 16 & 255u, g = life_rgb >> 8 & 255u, b = life_rgb & 255u;
    return r >= 0x60u && 2u * g < r && 2u * b < r ? 0xffc21eu : 0u;
}

uint32_t recomp_life_bar_recolour(uint32_t argb, uint32_t rgb)
{
    const uint32_t r = argb >> 16 & 255u, g = argb >> 8 & 255u, b = argb & 255u;
    const uint32_t v = r > g ? (r > b ? r : b) : (g > b ? g : b);
    return (argb & 0xff000000u) | ((rgb >> 16 & 255u) * v / 255u) << 16 |
        ((rgb >> 8 & 255u) * v / 255u) << 8 | (rgb & 255u) * v / 255u;
}

unsigned recomp_combo_latch(RecompComboLatch *latch, bool shown, unsigned hits, unsigned now)
{
    if (!shown || hits < latch->hits) latch->damage = 0u;
    latch->hits = shown ? hits : 0u;
    if (shown && now > 0u) latch->damage = now;
    return latch->damage;
}

unsigned recomp_combo_single(RecompComboSingle *single, unsigned added, bool attack, bool counter_shown,
    bool defender_free)
{
    if (defender_free) single->open = false;
    if (added > 0u && !counter_shown && (attack || single->open)) {
        if (!single->open) single->damage = 0u;
        single->damage += added;
        single->open = true;
        single->frames = RECOMP_COMBO_SINGLE_FRAMES;
    } else if (single->frames > 0u) {
        --single->frames;
    }
    if (counter_shown) {
        single->frames = 0u;
        single->open = false;
    }
    return single->frames > 0u ? single->damage : 0u;
}

int recomp_combo_damage_slot(const int32_t *slots, unsigned count)
{
    int free_slot = -1;
    for (unsigned i = 0u; i < count; ++i) {
        if (slots[i] == 1) return (int)i;
        if (slots[i] == 0 && free_slot < 0) free_slot = (int)i;
    }
    return free_slot;
}

float recomp_critical_share(unsigned allows, unsigned taken, unsigned life)
{
    if (allows <= taken || life == 0u) return 0.0f;
    const float share = (float)(allows - taken) / (float)life;
    return share > 1.0f ? 1.0f : share;
}

void recomp_critical_segment(const float fill[8], float share, float out[8])
{
    for (unsigned edge = 0u; edge < 8u; edge += 4u) {
        out[edge + 0u] = fill[edge + 0u] + fill[edge + 2u] * (1.0f - share);
        out[edge + 1u] = fill[edge + 1u] + fill[edge + 3u] * (1.0f - share);
        out[edge + 2u] = fill[edge + 2u] * share;
        out[edge + 3u] = fill[edge + 3u] * share;
    }
}
