/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "menu_categories.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void expect(const char *what, int ok)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

static void set_env(const char *value)
{
#ifdef _WIN32
    char text[64];
    snprintf(text, sizeof text, "RECOMP_TITLE_CATEGORIES=%s", value);
    _putenv(text);
#else
    setenv("RECOMP_TITLE_CATEGORIES", value, 1);
#endif
}

/* The main menu's ten table indices by mode, as the game lists them. */
static const uint32_t MODES[10] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 8u, 0xau, 0xeu};

static bool is(const uint8_t *order, uint8_t count, const char *expected_list)
{
    char text[64] = "";
    for (unsigned i = 0u; i < count; ++i) {
        char piece[8];
        snprintf(piece, sizeof piece, "%s%u", i != 0u ? "," : "", order[i]);
        strcat(text, piece);
    }
    if (strcmp(text, expected_list) != 0) fprintf(stderr, "  got %s, want %s\n", text, expected_list);
    return strcmp(text, expected_list) == 0;
}

static void list_all(uint8_t *order, uint8_t *count)
{
    for (unsigned i = 0u; i < 10u; ++i) order[i] = (uint8_t)i;
    *count = 10u;
}

int main(void)
{
    uint8_t order[16], count;

    set_env("0");
    expect("off by default", !recomp_menu_categories_install());
    list_all(order, &count);
    recomp_menu_categories_build(MODES, 10u, order, &count);
    expect("off leaves the list as the game made it", is(order, count, "0,1,2,3,4,5,6,7,8,9"));
    expect("off cycles nothing", !recomp_menu_categories_cycle(order, count, 1u, 1));

    set_env("1");
    expect("on", recomp_menu_categories_install());
    list_all(order, &count);
    recomp_menu_categories_build(MODES, 10u, order, &count);
    /* Battle (indices 1-4, 6) takes position 1; Extras (7, 9) position 4 once
       Battle's other four are gone: Story, Battle, Versus, Extras, Options. */
    expect("condensed", is(order, count, "0,1,5,7,8"));
    expect("the first member is selected", order[1] == 1u && order[3] == 7u);

    expect("down is the next mode", recomp_menu_categories_cycle(order, count, 1u, 1) && order[1] == 2u);
    expect("again", recomp_menu_categories_cycle(order, count, 1u, 1) && order[1] == 3u);
    expect("up is the previous", recomp_menu_categories_cycle(order, count, 1u, -1) && order[1] == 2u);
    expect("wraps up", recomp_menu_categories_cycle(order, count, 1u, -1) && recomp_menu_categories_cycle(order, count, 1u, -1) && order[1] == 6u);
    expect("wraps down", recomp_menu_categories_cycle(order, count, 1u, 1) && order[1] == 1u);
    expect("a plain mode is no category", !recomp_menu_categories_cycle(order, count, 0u, 1) &&
        !recomp_menu_categories_cycle(order, count, 2u, 1) && order[0] == 0u && order[2] == 5u);
    expect("past the list", !recomp_menu_categories_cycle(order, count, 9u, 1));
    expect("the other category is its own", recomp_menu_categories_cycle(order, count, 3u, 1) && order[3] == 9u);

    /* The game lists again (a scene change): the selection stays. */
    recomp_menu_categories_cycle(order, count, 1u, 1); /* Battle on 2 */
    list_all(order, &count);
    recomp_menu_categories_build(MODES, 10u, order, &count);
    expect("a rebuild keeps the selections", is(order, count, "0,2,5,9,8"));

    /* Locked modes: only some members listed. */
    static const uint8_t locked[] = {0u, 3u, 4u, 5u, 8u};
    memcpy(order, locked, sizeof locked);
    count = (uint8_t)sizeof locked;
    recomp_menu_categories_build(MODES, 10u, order, &count);
    expect("the selected mode is gone: the first listed", is(order, count, "0,3,5,8"));
    expect("two listed members still cycle", recomp_menu_categories_cycle(order, count, 1u, 1) && order[1] == 4u);

    static const uint8_t lone[] = {0u, 1u, 5u, 7u, 8u};
    memcpy(order, lone, sizeof lone);
    count = (uint8_t)sizeof lone;
    recomp_menu_categories_build(MODES, 10u, order, &count);
    expect("a lone member is no category", is(order, count, "0,1,5,7,8") && !recomp_menu_categories_cycle(order, count, 1u, 1));

    /* An index past the mode table is left alone. */
    static const uint8_t odd[] = {0u, 12u, 1u, 2u};
    memcpy(order, odd, sizeof odd);
    count = (uint8_t)sizeof odd;
    recomp_menu_categories_build(MODES, 10u, order, &count);
    expect("an unknown index stays", is(order, count, "0,12,1"));

    if (failures == 0) puts("menu categories: ok");
    return failures == 0 ? 0 : 1;
}
