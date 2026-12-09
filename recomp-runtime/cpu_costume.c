/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cpu_costume.h"
#include "doa3_build.h"
#include "kernel_abi.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The CPU's costume (cdecl select slot, opponent index; costume in AL) gives
   Story (mode 2) its list's pick, and Time Attack (3) and Survival (5) the
   slot's first costume, or its second tier when the player's fighter of that
   slot wears the first. Only those plain picks change, so Story's own (a
   costume about to unlock) stay. Callers ask again during a run, with other
   indices, so a run's pick depends on the slot alone: a run starts over
   when its opponent list changes or its stage number goes back.
   USA 0x00072130 is the same function; its helpers take every argument on
   the stack, where Japan and Europe pass the slot and tier in registers. */
enum {
    PICK = DOA3(0x000c81b0u, 0x000cd870u, 0x000cd910u),   /* slot, tier, column; costume in AL */
    ROWS = DOA3(0x000c8140u, 0x000cd7c0u, 0x000cd860u),   /* slot: tiers, then extra costumes, the select offers */
    MODE = DOA3(0x0048a528u, 0x005a2858u, 0x005a3298u),
    SIDE = DOA3(0x00484c48u, 0x0059cf58u, 0x0059d998u),   /* 0x68 per side: +1 slot, +2 costume */
    TAG = DOA3(0x0048e612u, 0x00c59866u, 0x00c148deu),
    TAG_SLOTS = DOA3(0x00484c34u, 0x0059cf44u, 0x0059d984u),    /* 5 per side, two used */
    TAG_COSTUMES = DOA3(0x0048a2f0u, 0x005a2620u, 0x005a3060u),
    STAGE = DOA3(0x0047e7ccu, 0x00596adcu, 0x0059751cu),
    OPPONENTS = DOA3(0x00484d3cu, 0x0059d04cu, 0x0059da8cu),    /* the run's slots, up to 19 */
    EARNED = DOA3(0x00487806u, 0x0059fb16u, 0x005a0556u),       /* per character: tiers earned */
    SLOT_CHARACTER = DOA3(0x00309cb8u, 0x002ff868u, 0x00300268u),
    TIER_COUNT = DOA3(0x0036806cu, 0x0029c70cu, 0x0029d11cu),   /* per slot */
    COLUMNS = DOA3(0x003680f0u, 0x0029c790u, 0x0029d1a0u),      /* per slot: pointer to each tier's column count */
    STORY = 2u, TIME_ATTACK = 3u, SURVIVAL = 5u,        /* MODE values */
    SLOTS = 25u,
    MAX_COSTUMES = 64u,
};

static bool enabled;
static uint32_t seed, run_list;
static uint8_t run_stage, run_mode; /* run_mode 0 is no run, so the first pick starts one */

static uint8_t u8(uint32_t address) { return *recomp_memory(address, 1u); }

static uint32_t fnv(uint32_t hash, const uint8_t *bytes, uint32_t size)
{
    for (uint32_t i = 0u; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static uint8_t pick(uint8_t slot, uint8_t tier, uint8_t column)
{
#ifdef RECOMP_DOA3_JP_BINDINGS
    recomp_runtime.registers.eax = slot;
    recomp_runtime.registers.edx = tier;
    const uint32_t argument = column;
    kernel_call_guest(PICK, &argument, 1u);
#else
    const uint32_t arguments[3] = {slot, tier, column};
    kernel_call_guest(PICK, arguments, 3u);
#endif
    return (uint8_t)recomp_runtime.registers.eax;
}

static uint8_t rows(uint8_t slot)
{
#ifdef RECOMP_DOA3_JP_BINDINGS
    recomp_runtime.registers.eax = slot;
    kernel_call_guest(ROWS, NULL, 0u);
#else
    const uint32_t argument = slot;
    kernel_call_guest(ROWS, &argument, 1u);
#endif
    return (uint8_t)recomp_runtime.registers.eax;
}

/* The player's fighters of this slot, as the game finds them. */
static unsigned player_costumes(uint8_t slot, uint8_t out[2])
{
    const uint32_t side = u8(SIDE) != 1u;
    unsigned count = 0u;
    if (u8(TAG) == 0u) {
        if (u8(SIDE + side * 0x68u + 1u) == slot) out[count++] = u8(SIDE + side * 0x68u + 2u);
        return count;
    }
    for (uint32_t i = 0u; i < 2u; ++i)
        if (u8(TAG_SLOTS + side * 5u + i) == slot) out[count++] = u8(TAG_COSTUMES + side * 5u + i);
    return count;
}

static uint32_t run_key(uint8_t mode)
{
    const uint8_t stage = u8(STAGE);
    const uint32_t list = fnv(2166136261u, recomp_memory(OPPONENTS, 19u), 19u);
    if (mode != run_mode || list != run_list || stage < run_stage) {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; /* xorshift32 */
    }
    run_mode = mode;
    run_list = list;
    run_stage = stage;
    return seed;
}

void recomp_cpu_costume_pick(void (*original)(void))
{
    const uint8_t slot = (uint8_t)kernel_arg(1u);
    original();
    const uint8_t mode = u8(MODE);
    if (!enabled || slot >= SLOTS || (mode != STORY && mode != TIME_ATTACK && mode != SURVIVAL)) return;
    const uint32_t result = recomp_runtime.registers.eax;
    const uint8_t picked = (uint8_t)result;
    if (picked != pick(slot, 0u, 0u) && picked != pick(slot, 1u, 0u)) {
        recomp_runtime.registers.eax = result;
        return;
    }

    /* Every costume the select screen offers: each earned tier's columns,
       then the extra costumes, one per row. */
    uint8_t costume[MAX_COSTUMES], tier[MAX_COSTUMES];
    unsigned count = 0u;
    const uint8_t earned = u8(EARNED + u8(SLOT_CHARACTER + slot)), tiers = u8(TIER_COUNT + slot);
    const uint8_t unlocked = earned < tiers ? earned : tiers, offered = rows(slot);
    const uint32_t columns = *recomp_memory_u32(COLUMNS + 4u * slot);
    for (uint8_t t = 0u; t < offered; ++t) {
        const uint8_t n = t < unlocked ? u8(columns + t) : 1u;
        for (uint8_t c = 0u; c < n && count < MAX_COSTUMES; ++c) {
            costume[count] = pick(slot, t, c);
            tier[count++] = t;
        }
    }

    /* Leave out the tiers the player's fighters of this slot wear. */
    uint8_t worn[2];
    bool worn_tier[256] = {false};
    for (unsigned p = player_costumes(slot, worn); p-- > 0u;)
        for (unsigned i = 0u; i < count; ++i)
            if (costume[i] == worn[p]) worn_tier[tier[i]] = true;
    unsigned left = 0u;
    for (unsigned i = 0u; i < count; ++i)
        if (!worn_tier[tier[i]]) costume[left++] = costume[i];

    recomp_runtime.registers.eax = result;
    if (left == 0u) return;
    uint32_t key = fnv(run_key(mode), &slot, 1u);
    key ^= key >> 16; key *= 0x7feb352du; key ^= key >> 15; /* fnv's low bits see only the input's low bits */
    recomp_runtime.registers.eax = (result & ~0xffu) | costume[key % left];
}

void recomp_cpu_costume_install(bool online)
{
    const char *value = getenv("RECOMP_CPU_RANDOM_COSTUME");
    if (value == NULL || strcmp(value, "1") != 0) return;
    if (online) {
        fprintf(stderr, "recomp cpu costumes: off for this session\n");
        return;
    }
    struct timespec now;
    timespec_get(&now, TIME_UTC); /* nanoseconds, so quick reboots still differ */
    seed = ((uint32_t)now.tv_sec * 2654435761u ^ (uint32_t)now.tv_nsec) | 1u;
    enabled = true;
}
