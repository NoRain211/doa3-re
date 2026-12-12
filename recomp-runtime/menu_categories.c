/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "menu_categories.h"

#include <stdlib.h>
#include <string.h>

/* The groups, by the main menu's modes (docs/doa3-select.md: 0 Story, 1 Time
   Attack, 2 Survival, 3 Tag Battle, 4 Team Battle, 5 Versus, 6 Sparring,
   8 Watch, 0xa Options). Story, Versus and Options stay on the bar of their
   own. Mode 0xe is the table's tenth mode; its entry is not named in the
   notes, so it only joins Watch where the game lists both.
   shortcut: two groups; split Extras or add one when 0xe is identified. */
enum { MAX_MEMBERS = 5u, CATEGORIES = 2u };
static const struct { uint8_t count; uint8_t modes[MAX_MEMBERS]; } GROUPS[CATEGORIES] = {
    {5u, {1u, 2u, 3u, 4u, 6u}}, /* Battle */
    {2u, {8u, 0xeu}},           /* Extras */
};

typedef struct Category {
    uint8_t selected_table;     /* table index; survives a rebuild */
    uint8_t members[MAX_MEMBERS]; /* listed table indices, in list order */
    uint8_t count;              /* 0 when not a category in this list */
    uint8_t selected;           /* index into members */
    int position;               /* carousel position, -1 when none */
} Category;

static bool enabled;
static Category categories[CATEGORIES];

bool recomp_menu_categories_install(void)
{
    const char *choice = getenv("RECOMP_TITLE_CATEGORIES");
    memset(categories, 0, sizeof categories);
    for (unsigned c = 0u; c < CATEGORIES; ++c) {
        categories[c].selected_table = 0xffu;
        categories[c].position = -1;
    }
    enabled = choice != NULL && strcmp(choice, "1") == 0;
    return enabled;
}

static int group_of(uint32_t mode)
{
    for (unsigned c = 0u; c < CATEGORIES; ++c)
        for (unsigned m = 0u; m < GROUPS[c].count; ++m)
            if (GROUPS[c].modes[m] == mode) return (int)c;
    return -1;
}

void recomp_menu_categories_build(const uint32_t *modes, unsigned tables, uint8_t *order, uint8_t *count)
{
    if (!enabled) return;
    uint8_t condensed[RECOMP_MENU_CATEGORY_MAX_POSITIONS];
    const unsigned listed = *count;
    if (listed > RECOMP_MENU_CATEGORY_MAX_POSITIONS) return;

    for (unsigned c = 0u; c < CATEGORIES; ++c) {
        categories[c].count = 0u;
        categories[c].position = -1;
    }
    for (unsigned i = 0u; i < listed; ++i) {
        const int c = order[i] < tables ? group_of(modes[order[i]]) : -1;
        if (c >= 0 && categories[c].count < MAX_MEMBERS) categories[c].members[categories[c].count++] = order[i];
    }
    /* A lone member is no category. Otherwise keep the selection if it is
       still listed, else the first. */
    for (unsigned c = 0u; c < CATEGORIES; ++c) {
        Category *category = &categories[c];
        if (category->count < 2u) {
            category->count = 0u;
            continue;
        }
        category->selected = 0u;
        for (unsigned m = 0u; m < category->count; ++m)
            if (category->members[m] == category->selected_table) category->selected = (uint8_t)m;
        category->selected_table = category->members[category->selected];
    }

    unsigned out = 0u;
    for (unsigned i = 0u; i < listed; ++i) {
        const int c = order[i] < tables ? group_of(modes[order[i]]) : -1;
        Category *category = c >= 0 && categories[c].count != 0u ? &categories[c] : NULL;
        if (category == NULL) {
            condensed[out++] = order[i];
        } else if (category->position < 0) {
            category->position = (int)out;
            condensed[out++] = category->members[category->selected];
        }
    }
    memcpy(order, condensed, out);
    *count = (uint8_t)out;
}

bool recomp_menu_categories_cycle(uint8_t *order, unsigned count, unsigned position, int step)
{
    if (!enabled || position >= count) return false;
    for (unsigned c = 0u; c < CATEGORIES; ++c) {
        Category *category = &categories[c];
        if (category->count == 0u || category->position != (int)position) continue;
        const int next = ((int)category->selected + step % (int)category->count + (int)category->count) %
            (int)category->count;
        category->selected = (uint8_t)next;
        category->selected_table = category->members[next];
        order[position] = category->members[next];
        return true;
    }
    return false;
}
