#include "cpu_costume.h"
#include "doa3_build.h"
#include "kernel_abi.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef RECOMP_DOA3_JP_BINDINGS
/* The CPU's costume (cdecl select slot, opponent index; costume in AL) gives
   Story (mode 2) its list's pick, and Time Attack (3) and Survival (5) the
   slot's first costume, or its second tier when the player's fighter of that
   slot wears the first. Only those plain picks change, so Story's own (a
   costume about to unlock) stay. Callers ask again during a run, with other
   indices, so a run's pick depends on the slot alone: a run starts over
   when its opponent list changes or its stage number goes back. */
enum {
    PICK = DOA3_4134(0x000cd870u, 0x000cd910u),   /* AL slot, DL tier, stack column; costume in AL */
    ROWS = DOA3_4134(0x000cd7c0u, 0x000cd860u),   /* EAX slot: tiers, then extra costumes, the select offers */
    MODE = DOA3_4134(0x005a2858u, 0x005a3298u),
    SIDE = DOA3_4134(0x0059cf58u, 0x0059d998u),   /* 0x68 per side: +1 slot, +2 costume */
    TAG = DOA3_4134(0x00c59866u, 0x00c148deu),
    TAG_SLOTS = DOA3_4134(0x0059cf44u, 0x0059d984u),    /* 5 per side, two used */
    TAG_COSTUMES = DOA3_4134(0x005a2620u, 0x005a3060u),
    STAGE = DOA3_4134(0x00596adcu, 0x0059751cu),
    OPPONENTS = DOA3_4134(0x0059d04cu, 0x0059da8cu),    /* the run's slots, up to 19 */
    EARNED = DOA3_4134(0x0059fb16u, 0x005a0556u),       /* per character: tiers earned */
    SLOT_CHARACTER = DOA3_4134(0x002ff868u, 0x00300268u),
    TIER_COUNT = DOA3_4134(0x0029c70cu, 0x0029d11cu),   /* per slot */
    COLUMNS = DOA3_4134(0x0029c790u, 0x0029d1a0u),      /* per slot: pointer to each tier's column count */
    SLOTS = 25u,
    MAX_COSTUMES = 64u,
};

static bool enabled;
static uint32_t seed, run_seed, run_list;
static uint8_t run_stage = 0xffu, run_mode;

static uint8_t u8(uint32_t address) { return *recomp_memory(address, 1u); }

static uint32_t fnv(uint32_t hash, const uint8_t *bytes, uint32_t size)
{
    for (uint32_t i = 0u; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static uint8_t pick(uint8_t slot, uint8_t tier, uint8_t column)
{
    recomp_runtime.registers.eax = slot;
    recomp_runtime.registers.edx = tier;
    const uint32_t argument = column;
    kernel_call_guest(PICK, &argument, 1u);
    return (uint8_t)recomp_runtime.registers.eax;
}

static uint8_t rows(uint8_t slot)
{
    recomp_runtime.registers.eax = slot;
    kernel_call_guest(ROWS, NULL, 0u);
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
        run_seed = seed;
    }
    run_mode = mode;
    run_list = list;
    run_stage = stage;
    return run_seed;
}

void recomp_cpu_costume_pick(void (*original)(void))
{
    const uint8_t slot = (uint8_t)kernel_arg(1u);
    original();
    const uint8_t mode = u8(MODE);
    if (!enabled || slot >= SLOTS || (mode != 2u && mode != 3u && mode != 5u)) return;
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
    const unsigned players = player_costumes(slot, worn);
    bool skip[MAX_COSTUMES] = {false};
    unsigned left = count;
    for (unsigned p = 0u; p < players; ++p) {
        for (unsigned i = 0u; i < count; ++i) {
            if (costume[i] != worn[p]) continue;
            for (unsigned k = 0u; k < count; ++k)
                if (tier[k] == tier[i] && !skip[k]) { skip[k] = true; --left; }
        }
    }

    recomp_runtime.registers.eax = result;
    if (left == 0u) return;
    const uint32_t key = fnv(run_key(mode), &slot, 1u);
    unsigned chosen = key % left;
    for (unsigned i = 0u; i < count; ++i) {
        if (skip[i]) continue;
        if (chosen-- == 0u) {
            recomp_runtime.registers.eax = (result & ~0xffu) | costume[i];
            return;
        }
    }
}
#else
void recomp_cpu_costume_pick(void (*original)(void)) { original(); }
#endif

void recomp_cpu_costume_install(bool online)
{
    const char *value = getenv("RECOMP_RANDOM_CPU_COSTUMES");
    if (value == NULL || strcmp(value, "1") != 0) return;
#ifdef RECOMP_DOA3_JP_BINDINGS
    if (online) {
        fprintf(stderr, "recomp cpu costumes: off for this session\n");
        return;
    }
    struct timespec now;
    timespec_get(&now, TIME_UTC); /* nanoseconds, so quick reboots still differ */
    seed = ((uint32_t)now.tv_sec * 2654435761u ^ (uint32_t)now.tv_nsec) | 1u;
    enabled = true;
#else
    (void)online;
    fprintf(stderr, "recomp cpu costumes: not available on USA 3.0\n");
#endif
}
