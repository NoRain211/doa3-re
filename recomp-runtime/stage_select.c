/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stage_select.h"
#include "doa3_build.h"
#include "kernel_abi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Stage Select (docs/doa3-select.md); USA addresses, with Japan's and
   Europe's in the table. Every mode opens it through 0x000d0d60(row) with
   row 2, the third stage; the one other caller, the character select's
   return from a match (0x000c6b90), passes the cursor it kept. The open builds the list (0x000c7990): list 1, the tag stages, in a
   tag match or game mode 0xa, else list 2, every stage; each list's rows come
   from a (first entry, row count) pair and end in entry 14, Random. So
   Random's row is the list's row count, and a fresh open starts there
   (DOA2U #474) unless the open hook gives another row.

   The row input (0x000d0ec0) confirms by moving the screen state (+0x14c)
   from 1 to 2, and marks Random in +0x226 (+0x22a on Japan and Europe). A row's
   environment, one of the entry's three ids (+1 to +3), is the context byte
   at the row's index. */
enum {
    KEEP_RETURN = DOA3(0x000c6e22u, 0x000cadbau, 0x000cae5au), /* return address of the keeping open */
    LISTS = DOA3(0x003683b4u, 0x0029ca54u, 0x0029d464u),       /* u8 first entry, u8 row count, per list */
    TAG = DOA3(0x0048e612u, 0x00c59866u, 0x00c148deu),
    GAME_MODE = DOA3(0x0047e723u, 0x00596a33u, 0x00597473u),
    MENU = DOA3(0x008610e0u, 0x009b79c0u, 0x00972a20u),        /* the front end's context */
    CURSOR = 0x1eau,                                           /* u8 row */
    SCREEN_STATE = 0x14cu,                                     /* u16: 1 choosing, 2 once a row is confirmed */
    RANDOM_PICKED = DOA3(0x226u, 0x22au, 0x22au),              /* u8 */
    TAG_LIST = 1u,
    ALL_LIST = 2u,
    TAG_GAME_MODE = 0xau,
    VARIANTS = 3u,
    ENTRIES = 14u,                           /* without Random */
    CHOOSING = 1u,
    CONFIRMED = 2u,
};

static bool installed;
static bool random_default = true;
static RecompStageOpenHook open_hook;
static RecompStageConfirmHook confirm_hook;

static uint8_t byte_at(uint32_t address) { return *recomp_memory(address, 1u); }
static uint16_t word_at(uint32_t address) { uint16_t v; memcpy(&v, recomp_memory(address, 2u), 2u); return v; }

void recomp_stage_select_install(bool online)
{
    const char *value = getenv("RECOMP_RANDOM_STAGE_DEFAULT");
    random_default = value == NULL || strcmp(value, "0") != 0;
    installed = !online;
    if (online) fprintf(stderr, "recomp stage select: the game's row for this session\n");
}

void recomp_stage_select_set_open_hook(RecompStageOpenHook hook) { open_hook = hook; }
void recomp_stage_select_set_confirm_hook(RecompStageConfirmHook hook) { confirm_hook = hook; }

static uint32_t list(void)
{
    return byte_at(TAG) != 0u || byte_at(GAME_MODE) == TAG_GAME_MODE ? TAG_LIST : ALL_LIST;
}

uint8_t recomp_stage_select_row_for_entry(uint8_t entry)
{
    const uint32_t l = list();
    const uint8_t first = byte_at(LISTS + 2u * l), count = byte_at(LISTS + 2u * l + 1u);
    return entry >= first && entry - first < count ? (uint8_t)(entry - first) : 0xffu;
}

void recomp_stage_select_show_variant(uint8_t row, uint8_t variant)
{
    if (variant < VARIANTS && row < ENTRIES) *recomp_memory(MENU + row, 1u) = variant;
}

void recomp_stage_select_open(RecompFunction original)
{
    if (installed && kernel_arg(0u) != KEEP_RETURN) {
        uint8_t row = (uint8_t)kernel_arg(1u);
        if (random_default) row = byte_at(LISTS + 2u * list() + 1u);
        if (open_hook != NULL) row = open_hook(row);
        *recomp_memory_u32(recomp_runtime.registers.esp + 4u) = row;
    }
    original();
}

void recomp_stage_select_input(RecompFunction original)
{
    const uint16_t before = word_at(MENU + SCREEN_STATE);
    original();
    if (!installed || confirm_hook == NULL || before != CHOOSING || word_at(MENU + SCREEN_STATE) != CONFIRMED ||
        byte_at(MENU + RANDOM_PICKED) != 0u)
        return;
    const uint8_t row = byte_at(MENU + CURSOR);
    const uint32_t l = list();
    if (row >= byte_at(LISTS + 2u * l + 1u)) return;
    confirm_hook((uint8_t)(byte_at(LISTS + 2u * l) + row), byte_at(MENU + row));
}
