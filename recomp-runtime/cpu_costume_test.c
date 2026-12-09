/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Built twice: with RECOMP_DOA3_JP_BINDINGS (Japan 3.1 addresses, slot and
   tier in registers) and without (USA 3.0, every argument on the stack). */
#include "cpu_costume.h"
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
    if (address >= 0x4000000u || width > 0x10000u || ((address + width - 1u) >> 16) != (address >> 16)) {
        fprintf(stderr, "bad access %08x+%zu\n", address, width);
        abort();
    }
    uint8_t **page = &pages[address >> 16];
    if (*page == NULL) *page = calloc(1u, 0x10000u);
    return *page + (address & 0xffffu);
}
uint32_t *recomp_memory_u32_checked(uint32_t address) { return (uint32_t *)(void *)recomp_memory(address, 4u); }
static void wr8(uint32_t a, uint8_t v) { *recomp_memory(a, 1u) = v; }
static void wr32(uint32_t a, uint32_t v) { *recomp_memory_u32(a) = v; }

#ifdef RECOMP_DOA3_JP_BINDINGS
enum {
    PICK = 0x000cd870u, ROWS = 0x000cd7c0u, MODE = 0x005a2858u, SIDE = 0x0059cf58u, STAGE = 0x00596adcu,
    OPPONENTS = 0x0059d04cu, EARNED = 0x0059fb16u, SLOT_CHARACTER = 0x002ff868u, TIER_COUNT = 0x0029c70cu,
    COLUMNS = 0x0029c790u,
};
#else
enum {
    PICK = 0x000c81b0u, ROWS = 0x000c8140u, MODE = 0x0048a528u, SIDE = 0x00484c48u, STAGE = 0x0047e7ccu,
    OPPONENTS = 0x00484d3cu, EARNED = 0x00487806u, SLOT_CHARACTER = 0x00309cb8u, TIER_COUNT = 0x0036806cu,
    COLUMNS = 0x003680f0u,
};
#endif
enum { COLUMN_COUNTS = 0x00300000u, SLOT = 3u, TIERS = 3u };
static const uint8_t columns[TIERS] = {2u, 1u, 3u};

/* The game's pick and row count: tier t column c is 0x10 * t + c, and the
   one extra costume (row 3) is 0x40. */
void recomp_dispatch_indirect_site(uint32_t address, uint32_t saved_esp, const char *member, int line)
{
    (void)member; (void)line; (void)saved_esp;
    const uint32_t esp = recomp_runtime.registers.esp; /* the return address, then the stack arguments */
#ifdef RECOMP_DOA3_JP_BINDINGS
    const uint8_t slot = (uint8_t)recomp_runtime.registers.eax, tier = (uint8_t)recomp_runtime.registers.edx;
    const uint32_t column = *recomp_memory_u32(esp + 4u);
#else
    const uint8_t slot = (uint8_t)*recomp_memory_u32(esp + 4u), tier = (uint8_t)*recomp_memory_u32(esp + 8u);
    const uint32_t column = *recomp_memory_u32(esp + 12u);
#endif
    if (slot != SLOT) { fprintf(stderr, "unexpected slot %u\n", slot); abort(); }
    if (address == ROWS) {
        recomp_runtime.registers.eax = TIERS + 1u;
    } else if (address == PICK) {
        recomp_runtime.registers.eax = tier >= TIERS ? 0x40u : 0x10u * tier + column;
    } else {
        fprintf(stderr, "unexpected call %08x\n", address);
        abort();
    }
}

static int failures;
static void expect(const char *what, int ok)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

static uint32_t game_pick;
static void original(void) { recomp_runtime.registers.esp += 4u; recomp_runtime.registers.eax = 0xabcd00u | game_pick; }
static uint8_t call(uint8_t picked, uint8_t index)
{
    const uint32_t esp = 0x00100f00u;
    wr32(esp, 0u);
    wr32(esp + 4u, SLOT);
    wr32(esp + 8u, index);
    recomp_runtime.registers.esp = esp;
    game_pick = picked;
    recomp_cpu_costume_pick(original);
    expect("the wrapper pops its return address", recomp_runtime.registers.esp == esp + 4u);
    expect("the high bytes stay", (recomp_runtime.registers.eax & ~0xffu) == 0xabcd00u);
    return (uint8_t)recomp_runtime.registers.eax;
}

int main(void)
{
    wr8(SLOT_CHARACTER + SLOT, 7u);
    wr8(EARNED + 7u, TIERS);
    wr8(TIER_COUNT + SLOT, TIERS);
    wr32(COLUMNS + 4u * SLOT, COLUMN_COUNTS);
    memcpy(recomp_memory(COLUMN_COUNTS, TIERS), columns, TIERS);
    wr8(MODE, 3u);
    /* The player (side 0) is the same slot in tier 0's second colour. */
    wr8(SIDE, 1u);
    wr8(SIDE + 1u, SLOT);
    wr8(SIDE + 2u, 0x01u);

    expect("off: the game's pick stays", call(0x00u, 0u) == 0x00u);

#ifdef _WIN32
    _putenv("RECOMP_CPU_RANDOM_COSTUME=1");
#else
    setenv("RECOMP_CPU_RANDOM_COSTUME", "1", 1);
#endif
    recomp_cpu_costume_install(false);

    unsigned seen = 0u;
    for (uint8_t run = 0u; run < 64u; ++run) {
        wr8(OPPONENTS, run);
        wr8(STAGE, 0u);
        const uint8_t costume = call(0x00u, 0u);
        expect("a costume the select offers, not the player's tier",
            costume == 0x10u || costume == 0x20u || costume == 0x21u || costume == 0x22u || costume == 0x40u);
        expect("the second tier's plain pick changes too", call(0x10u, 1u) == costume);
        wr8(STAGE, 3u);
        expect("the run keeps its pick", call(0x00u, 5u) == costume);
        seen |= 1u << (costume >> 4);
    }
    expect("runs pick different costumes", seen != 0u && (seen & (seen - 1u)) != 0u);

    expect("Story's own picks stay", (wr8(MODE, 2u), call(0x21u, 0u)) == 0x21u);
    expect("other modes keep the game's pick", (wr8(MODE, 4u), call(0x00u, 0u)) == 0x00u);

    if (failures == 0) puts("cpu costume: ok");
    return failures == 0 ? 0 : 1;
}
