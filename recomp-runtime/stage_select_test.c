/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stage_select.h"
#include "doa3_build.h"
#include "kernel_abi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Guest memory in 64 KiB pages, made on first touch. */
RecompRuntime recomp_runtime;
uint8_t *recomp_fast_ram;
static uint8_t *pages[0x4000000u >> 16];
uint8_t *recomp_memory(uint32_t address, size_t width)
{
    if (address >= 0x4000000u || width > 0x10000u || ((address + width - 1u) >> 16) != (address >> 16)) abort();
    uint8_t **page = &pages[address >> 16];
    if (*page == NULL) *page = calloc(1u, 0x10000u);
    return *page + (address & 0xffffu);
}
uint32_t *recomp_memory_u32_checked(uint32_t address) { return (uint32_t *)(void *)recomp_memory(address, 4u); }

enum {
    KEEP_RETURN = DOA3(0x000c6e22u, 0x000cadbau, 0x000cae5au),
    LISTS = DOA3(0x003683b4u, 0x0029ca54u, 0x0029d464u),
    TAG = DOA3(0x0048e612u, 0x00c59866u, 0x00c148deu),
    GAME_MODE = DOA3(0x0047e723u, 0x00596a33u, 0x00597473u),
    MENU = DOA3(0x008610e0u, 0x009b79c0u, 0x00972a20u),
    CURSOR = MENU + 0x1eau, SCREEN_STATE = MENU + 0x14cu, RANDOM_PICKED = MENU + DOA3(0x226u, 0x22au, 0x22au),
    STACK = 0x00100f00u, FRESH_RETURN = 0x000c59e9u,
};

static uint8_t *b(uint32_t address) { return recomp_memory(address, 1u); }
static void w16(uint32_t address, uint16_t v) { memcpy(recomp_memory(address, 2u), &v, 2u); }

static int failures;
static void expect(const char *what, int ok)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

/* The open: the row it was given. */
static uint32_t opened_row;
static void open_original(void) { opened_row = kernel_arg(1u); }
static uint32_t open(uint32_t return_address, uint32_t row)
{
    *recomp_memory_u32(STACK) = return_address;
    *recomp_memory_u32(STACK + 4u) = row;
    recomp_runtime.registers.esp = STACK;
    recomp_stage_select_open(open_original);
    return opened_row;
}

/* The input: confirms the row under the cursor. */
static void input_original(void) { w16(SCREEN_STATE, 2u); }
static int confirmed_entry, confirmed_variant;
static void confirmed(uint8_t entry, uint8_t variant) { confirmed_entry = entry; confirmed_variant = variant; }
static int confirm(uint8_t row, uint16_t state, uint8_t random)
{
    *b(CURSOR) = row;
    w16(SCREEN_STATE, state);
    *b(RANDOM_PICKED) = random;
    confirmed_entry = -1;
    recomp_stage_select_input(input_original);
    return confirmed_entry;
}

static uint8_t hook_seen;
static uint8_t hook(uint8_t row) { hook_seen = row; return 3u; }

static void set_default(const char *value)
{
#ifdef _WIN32
    _putenv_s("RECOMP_RANDOM_STAGE_DEFAULT", value);
#else
    if (*value) setenv("RECOMP_RANDOM_STAGE_DEFAULT", value, 1); else unsetenv("RECOMP_RANDOM_STAGE_DEFAULT");
#endif
}

int main(void)
{
    static const uint8_t lists[6] = {0u, 9u, 9u, 5u, 0u, 14u};
    memcpy(recomp_memory(LISTS, sizeof lists), lists, sizeof lists);
    *b(GAME_MODE) = 4u;

    expect("not installed: the game's row", open(FRESH_RETURN, 2u) == 2u);

    set_default("");
    recomp_stage_select_install(false);
    expect("every stage: Random is row 14", open(FRESH_RETURN, 2u) == 14u);
    expect("the return from a match keeps its row", open(KEEP_RETURN, 7u) == 7u);
    *b(TAG) = 1u;
    expect("tag match: Random is row 5", open(FRESH_RETURN, 2u) == 5u);
    *b(TAG) = 0u;
    *b(GAME_MODE) = 0xau;
    expect("game mode 0xa takes the tag list", open(FRESH_RETURN, 2u) == 5u);
    *b(GAME_MODE) = 4u;

    expect("row for an entry", recomp_stage_select_row_for_entry(13u) == 13u);
    *b(TAG) = 1u;
    expect("a stage the tag list lacks", recomp_stage_select_row_for_entry(3u) == 0xffu);
    expect("a tag stage's row", recomp_stage_select_row_for_entry(10u) == 1u);
    *b(TAG) = 0u;

    recomp_stage_select_set_open_hook(hook);
    expect("the hook picks the row", open(FRESH_RETURN, 2u) == 3u && hook_seen == 14u);
    set_default("0");
    recomp_stage_select_install(false);
    expect("default off: the hook sees row 2", open(FRESH_RETURN, 2u) == 3u && hook_seen == 2u);
    recomp_stage_select_set_open_hook(NULL);
    expect("default off: the game's row", open(FRESH_RETURN, 2u) == 2u);

    recomp_stage_select_set_confirm_hook(confirmed);
    *b(MENU + 4u) = 1u;
    expect("a confirmed row's entry", confirm(4u, 1u, 0u) == 4 && confirmed_variant == 1);
    *b(TAG) = 1u;
    *b(MENU + 2u) = 0u;
    expect("a tag row's entry", confirm(2u, 1u, 0u) == 11 && confirmed_variant == 0);
    *b(TAG) = 0u;
    expect("Random is not told", confirm(14u, 1u, 1u) == -1);
    expect("frames after the confirm are not told", confirm(4u, 2u, 0u) == -1);

    set_default("");
    recomp_stage_select_install(true);
    expect("online: the game's row", open(FRESH_RETURN, 2u) == 2u);
    expect("online: nothing told", confirm(4u, 1u, 0u) == -1);

    if (failures == 0) puts("stage select: ok");
    return failures == 0 ? 0 : 1;
}
