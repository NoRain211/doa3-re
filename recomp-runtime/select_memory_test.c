/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Built for USA (thiscall reset) and with RECOMP_DOA3_JP_BINDINGS (the reset
   takes the record in ESI and the cursor in AL). */
#include "select_memory.h"
#include "doa3_build.h"
#include "kernel_abi.h"
#include "stage_select.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    MENU = DOA3(0x008610e0u, 0x009b79c0u, 0x00972a20u),
    GRID_INDEX = DOA3(0x00860d54u, 0x009b7688u, 0x009726e8u),
    GRID_COUNT = DOA3(0x00368474u, 0x0029cb14u, 0x0029d524u),
    GRID_ORDER = DOA3(0x00860d7cu, 0x009b76b0u, 0x00972710u),
    GRID_CHARACTER = DOA3(0x003683c0u, 0x0029ca60u, 0x0029d470u),
    TIER_COUNT = DOA3(0x0036806cu, 0x0029c70cu, 0x0029d11cu),
    SLOT_CHARACTER = DOA3(0x00309cb8u, 0x002ff868u, 0x00300268u),
    EARNED = DOA3(0x00487806u, 0x0059fb16u, 0x005a0556u),
    LISTS = DOA3(0x003683b4u, 0x0029ca54u, 0x0029d464u),
    STACK = 0x00100f00u,
    FIGHTER = 5u, CURSOR = 7u, ROW = 2u, DEFAULT_CHARACTER = 9u,
};

static uint8_t *b(uint32_t address) { return recomp_memory(address, 1u); }
static uint32_t record(unsigned pad) { return MENU + 0x10u + 0x38u * pad; }

static int failures;
static void expect(const char *what, int ok)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

/* The game's reset: the default character, and its costume rows cleared. */
static uint32_t reset_record;
static void reset_original(void)
{
    memset(recomp_memory(reset_record, 0x12u), 0, 0x12u);
    *b(reset_record + 0x16u) = 0u;
    *b(reset_record + 0x14u) = DEFAULT_CHARACTER;
    *b(reset_record + 0x19u) = 0u;
    recomp_runtime.registers.ecx = recomp_runtime.registers.esi = 0xdeadu; /* clobbered */
}
static void reset(unsigned pad, uint8_t cursor)
{
    reset_record = record(pad);
    *recomp_memory_u32(STACK) = 0u;
#ifdef RECOMP_DOA3_JP_BINDINGS
    recomp_runtime.registers.esi = reset_record;
    recomp_runtime.registers.eax = 0x1200u | cursor;
#else
    recomp_runtime.registers.ecx = reset_record;
    *recomp_memory_u32(STACK + 4u) = cursor;
#endif
    recomp_runtime.registers.esp = STACK;
    recomp_select_memory_reset(reset_original);
}
static void init_original(void) { for (unsigned pad = 0u; pad < 4u; ++pad) { reset_record = record(pad); reset_original(); } }

/* The costume confirm: the pad's character, cursor and costume row. */
static uint8_t pick_character, pick_cursor, pick_row;
static uint32_t confirm_record;
static void confirm_original(void)
{
    *b(confirm_record + 0x14u) = pick_character;
    *b(confirm_record + 0x16u) = pick_cursor;
    *b(confirm_record + pick_cursor) = pick_row;
    ++*b(confirm_record + 0x19u);
}
static void confirm(unsigned pad, uint8_t character, uint8_t cursor, uint8_t row)
{
    confirm_record = record(pad);
    pick_character = character, pick_cursor = cursor, pick_row = row;
    recomp_runtime.registers.eax = 0x3400u | pad;
    recomp_select_memory_confirm(confirm_original);
}

static void stage_input_original(void) { uint16_t two = 2u; memcpy(recomp_memory(MENU + 0x14cu, 2u), &two, 2u); }
static uint32_t opened_row;
static void open_original(void) { opened_row = kernel_arg(1u); }

static void setenv_value(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

static const char *const path = "select_memory_test.json";

int main(void)
{
    remove(path);
    *recomp_memory_u32(GRID_COUNT) = 16u;
    *b(GRID_INDEX + FIGHTER) = CURSOR;
    *b(GRID_ORDER + CURSOR) = 3u;
    *b(GRID_CHARACTER + 10u * 3u) = FIGHTER;
    *b(SLOT_CHARACTER + FIGHTER) = 2u;
    *b(EARNED + 2u) = 3u;
    *b(TIER_COUNT + FIGHTER) = 4u;
    static const uint8_t lists[6] = {0u, 9u, 9u, 5u, 0u, 14u};
    memcpy(recomp_memory(LISTS, sizeof lists), lists, sizeof lists);

    /* Off by default: nothing is kept or applied. */
    recomp_select_memory_install(path, false);
    confirm(1u, FIGHTER, CURSOR, ROW);
    FILE *file = fopen(path, "rb");
    expect("off: no file", file == NULL);
    if (file) fclose(file);

    setenv_value("RECOMP_REMEMBER_PICKS", "1");
    recomp_select_memory_install(path, false);
    *b(record(1u) + 0x19u) = 0u;
    confirm(1u, FIGHTER, CURSOR, ROW);
    confirm(1u, 4u, 2u, 0u);              /* the CPU side's pick in Sparring */
    *b(record(2u) + 0x19u) = 0u;
    confirm(2u, 0xffu, 15u, 0u);          /* Random */

    /* A new boot reads the file; a fresh reset starts on the pick. */
    recomp_select_memory_install(path, false);
    reset(1u, 0xffu);
    expect("reset on the remembered character", *b(record(1u) + 0x16u) == CURSOR && *b(record(1u) + 0x14u) == FIGHTER);
    expect("and its costume row", *b(record(1u) + CURSOR) == ROW);
    reset(2u, 0xffu);
    expect("Random is not remembered", *b(record(2u) + 0x14u) == DEFAULT_CHARACTER);
    reset(1u, 4u);
    expect("a kept cursor stays", *b(record(1u) + 0x14u) == DEFAULT_CHARACTER);

    /* USA's select init resets every pad inline. */
    init_original();
    recomp_select_memory_init(init_original);
    expect("init: the pad's pick", *b(record(1u) + 0x16u) == CURSOR && *b(record(0u) + 0x14u) == DEFAULT_CHARACTER);

    /* A costume row the profile has not earned, and a locked character. */
    *b(EARNED + 2u) = 2u;
    reset(1u, 0xffu);
    expect("unearned row: the character only", *b(record(1u) + 0x16u) == CURSOR && *b(record(1u) + CURSOR) == 0u);
    *b(GRID_CHARACTER + 10u * 3u) = 6u;
    reset(1u, 0xffu);
    expect("locked character: the default", *b(record(1u) + 0x14u) == DEFAULT_CHARACTER);
    *b(GRID_CHARACTER + 10u * 3u) = FIGHTER;

    /* The stage: a confirmed row, then the next open starts on it. */
    *b(MENU + 0x1eau) = 6u;
    *b(MENU + 6u) = 2u;
    uint16_t one = 1u;
    memcpy(recomp_memory(MENU + 0x14cu, 2u), &one, 2u);
    recomp_stage_select_install(false);
    recomp_stage_select_input(stage_input_original);
    recomp_select_memory_install(path, false);
    *b(MENU + 6u) = 0u;
    *recomp_memory_u32(STACK) = 0u;
    *recomp_memory_u32(STACK + 4u) = 2u;
    recomp_runtime.registers.esp = STACK;
    recomp_stage_select_open(open_original);
    expect("the remembered stage's row and environment", opened_row == 6u && *b(MENU + 6u) == 2u);

    /* Online: the game's defaults. */
    recomp_select_memory_install(path, true);
    reset(1u, 0xffu);
    expect("online: the default", *b(record(1u) + 0x14u) == DEFAULT_CHARACTER);
    recomp_stage_select_open(open_original);
    expect("online: Random, not the remembered stage", opened_row == 14u);

    remove(path);
    if (failures == 0) puts("select memory: ok");
    return failures == 0 ? 0 : 1;
}
