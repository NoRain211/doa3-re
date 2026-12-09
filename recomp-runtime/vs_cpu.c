/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vs_cpu.h"
#include "doa3_build.h"
#include "kernel_abi.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Versus against the CPU. Retail Versus needs two controllers: the main menu
   greys it out with fewer (0x000cfce0 fills the mode slots from the pads
   connected), and its Normal/Tag screen refuses a confirm with one pad
   (0x000d1d40 returns before the confirm when the mode is 5 and fewer than
   two pads are on).

   Sparring (frontend mode 6, game mode 7) already lets one pad pick both
   fighters: the Normal/Tag confirm of any mode but Versus joins only the
   owner pad (0x000d1820), and the hand-off (0x000ceb20) clears the other
   side's human flag for mode 7. So with one pad and Normal chosen, the
   confirm runs as Sparring's, and the character and stage selects are
   Sparring's. When the match starts the hand-off's game mode goes back to
   Versus (4), so the fight keeps Versus's rounds and result menu.

   Tag needs two pads still: Sparring's tag select picks for three fighters.

   Japan 3.1 and Europe 3.2 have every address below (docs/doa3-select.md),
   but their lifts merge the battle start and the match end into the fight's
   state dispatcher, so neither is a function to wrap there. Their forwards
   bind none of these hooks, and they keep retail Versus. */
enum {
    SLOTS = DOA3(0x008613a8u, 0x009b7c88u, 0x00972ce8u),       /* u32 per frontend mode, 2 when it can be chosen */
    PADS = DOA3(0x005e5ed0u, 0x0073c8c8u, 0x006f7928u),        /* bit per pad port that has a controller */
    GAME_MODE = DOA3(0x0047e723u, 0x00596a33u, 0x00597473u),  /* u8 */
    BATTLE_MODE = DOA3(0x0048a528u, 0x005a2858u, 0x005a3298u), /* u8: the fight's copy, made by the hand-off */
    PLAYERS = DOA3(0x0047e764u, 0x00596a74u, 0x005974b4u),     /* u8: 1 with two humans, 0 with one */
    DIFFICULTY = DOA3(0x00479d24u, 0x00591fa4u, 0x005929e4u),  /* u8: the CPU's, set per mode by the match setup */
    STORY_DIFFICULTY = DOA3(0x00484d78u, 0x0059d088u, 0x0059dac8u), /* u8: Options' Story Mode Difficulty */
    /* u8[10] each: five fighters per side and their costumes, and each
       side's fighter (u8 character, then costume) in its 0x68-byte record. */
    PICKS = DOA3(0x00484c34u, 0x0059cf44u, 0x0059d984u),
    COSTUMES = DOA3(0x0048a2f0u, 0x005a2620u, 0x005a3060u),
    FIGHTER = DOA3(0x00484c49u, 0x0059cf59u, 0x0059d999u),
    REMATCH = DOA3(0x0048a490u, 0x005a27c0u, 0x005a3200u),     /* u8: the result menu's choice, 1 AGAIN, 2 CHARACTER SELECT */
    MENU_STATE = DOA3(0x008610e0u, 0x009b79c0u, 0x00972a20u), /* the front end's state block */
    SIDE_MODES = DOA3(0x0048a2a4u, 0x005a25d4u, 0x005a3014u),  /* u8 per side: the game mode a character select returns to */
    OWNER = DOA3(0x0048899fu, 0x005a0cd7u, 0x005a1717u),       /* u8: the one human's side */
    HUMAN_SIDES = DOA3(0x00488984u, 0x005a0cbcu, 0x005a16fcu), /* u8: bit per side a human plays, set by the battle start */
    /* The battle start and the match end as functions to wrap; 0 where the
       lift merges them into the dispatcher (Japan 0x00072FE0 and 0x00073870,
       Europe 0x00072E20 and 0x000736F0). */
    BATTLE_START = DOA3(0x00077a30u, 0u, 0u),
    MATCH_END = DOA3(0x000711f0u, 0u, 0u),
    PICK_BYTES = 10u,
    SIDE_PICKS = 5u,
    SIDE_RECORD = 0x68u,

    /* The front end's state block ("this"). */
    MODE = 0x1d8u,        /* u32 frontend mode */
    TAG = 0x1e5u,         /* u8: the Normal/Tag screen's cursor, 1 for Tag */
    SCREEN_STATE = 0x124u, /* u16: 0 and 1 wait for a choice, 2 leaves */

    FRONTEND_VERSUS = 5u,
    FRONTEND_SPARRING = 6u,
    GAME_VERSUS = 4u,
    GAME_SPARRING = 7u,
    SLOT_OPEN = 2u,
    CHARACTER_SELECT = 2u,
    LEAVING = 2u,
};

static bool active;      /* the one-pad Versus is on the way to its fight */
static bool fighting;    /* its fight has started */
static uint8_t picks[PICK_BYTES], costumes[PICK_BYTES]; /* as the hand-off set them */

/* The front end's state block comes in ESI for the help line, and as the
   first argument of the Normal/Tag input on Japan and Europe (USA keeps it
   in ESI). */
static uint32_t menu_in_esi(void) { return recomp_runtime.registers.esi; }
static uint32_t menu_in_input(void) { return DOA3(recomp_runtime.registers.esi, kernel_arg(1u), kernel_arg(1u)); }
static uint8_t byte_at(uint32_t address) { return *recomp_memory(address, 1u); }
static uint16_t word_at(uint32_t address) { uint16_t v; memcpy(&v, recomp_memory(address, 2u), 2u); return v; }
static void set_byte(uint32_t address, uint8_t v) { *recomp_memory(address, 1u) = v; }

/* An address missing for this build is 0. The hooks need every one, so
   with any missing (Japan and Europe today) they pass straight through. */
bool recomp_vs_cpu_available(void)
{
    static const uint32_t addresses[] = {
        SLOTS, PADS, GAME_MODE, BATTLE_MODE, PLAYERS, DIFFICULTY, STORY_DIFFICULTY,
        PICKS, COSTUMES, FIGHTER, REMATCH, MENU_STATE, SIDE_MODES, OWNER, HUMAN_SIDES,
        BATTLE_START, MATCH_END,
    };
    for (size_t i = 0u; i < sizeof addresses / sizeof addresses[0]; ++i)
        if (addresses[i] == 0u) return false;
    return true;
}

static unsigned pads(void)
{
    unsigned count = 0u;
    for (uint32_t mask = *recomp_memory_u32(PADS) & 0xfu; mask != 0u; mask >>= 1) count += mask & 1u;
    return count;
}

/* Versus on a one-pad Normal/Tag screen: Normal chosen, and nobody else to
   fight. */
static bool alone(uint32_t m)
{
    return *recomp_memory_u32(m + MODE) == FRONTEND_VERSUS && byte_at(m + TAG) == 0u && pads() < 2u;
}

void recomp_vs_cpu_slots(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    original();
    *recomp_memory_u32(SLOTS + 4u * FRONTEND_VERSUS) = SLOT_OPEN;
    active = false;
    fighting = false;
}

void recomp_vs_cpu_battle_type(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const uint32_t m = menu_in_input();
    uint32_t *mode = recomp_memory_u32(m + MODE);
    const uint16_t before = word_at(m + SCREEN_STATE);
    /* Leaving for the select: the screen keeps running its frames. */
    if (active && before == LEAVING) {
        original();
        return;
    }
    /* Back from the select: the screen is Versus's again. */
    if (active && *mode == FRONTEND_SPARRING) *mode = FRONTEND_VERSUS;
    active = false;
    if (!alone(m)) {
        original();
        return;
    }
    *mode = FRONTEND_SPARRING;
    original();
    active = before != LEAVING && word_at(m + SCREEN_STATE) == LEAVING;
    if (!active) *mode = FRONTEND_VERSUS;
    else fprintf(stderr, "recomp vs cpu: one controller, the CPU takes the other side\n");
}

/* The screen warns "two controllers" under Versus; Normal needs one now. */
void recomp_vs_cpu_banner(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const uint32_t m = menu_in_esi();
    uint32_t *mode = recomp_memory_u32(m + MODE);
    const bool shown = alone(m);
    if (shown) *mode = FRONTEND_SPARRING;
    original();
    if (shown) *mode = FRONTEND_VERSUS;
}

void recomp_vs_cpu_handoff(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const bool fight = active && byte_at(GAME_MODE) == GAME_SPARRING;
    original();
    /* A character select from the result menu hands off again, as Versus. */
    if (fight || fighting) {
        memcpy(picks, recomp_memory(PICKS, PICK_BYTES), PICK_BYTES);
        memcpy(costumes, recomp_memory(COSTUMES, PICK_BYTES), PICK_BYTES);
    }
    if (!fight) return;
    set_byte(GAME_MODE, GAME_VERSUS);
    set_byte(BATTLE_MODE, GAME_VERSUS);
    /* One human makes the hand-off write 0, and the battle start then sets
       up the arcade ladder: a random opponent and the ladder's stage. */
    set_byte(PLAYERS, 1u);
    /* Versus has no CPU, so its setup leaves the difficulty as the last mode
       left it. The CPU plays at Story's. */
    set_byte(DIFFICULTY, byte_at(STORY_DIFFICULTY));
    fighting = true;
}

/* The fight keeps the game's one-human value, 0: the CPU side's AI runs
   only then. With 0 the battle start (0x00077a30) sets up the arcade ladder
   on AGAIN or a new character select, the stage label (0x00052c20)
   shows the ladder's stage, the match end (0x000711f0) sends a win on to
   the next ladder match, and the round end (0x00077ff0) runs the arcade's
   ending, so these run with Versus's 1. */
void recomp_vs_cpu_versus(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const bool versus = fighting && byte_at(PLAYERS) == 0u;
    if (versus) set_byte(PLAYERS, 1u);
    original();
    if (versus && byte_at(PLAYERS) == 1u) set_byte(PLAYERS, 0u);
}

/* After the hand-off the main loop writes random fighters over the picks
   (0x0006ec80, 0x000500b0's preload), and the battle start loads what is
   there: on the first match, AGAIN or a new character select. It runs with
   the hand-off's picks, as Versus's 1. */
void recomp_vs_cpu_start(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    if (fighting) {
        memcpy(recomp_memory(PICKS, PICK_BYTES), picks, PICK_BYTES);
        memcpy(recomp_memory(COSTUMES, PICK_BYTES), costumes, PICK_BYTES);
        for (uint32_t side = 0u; side < 2u; ++side) {
            set_byte(FIGHTER + side * SIDE_RECORD, picks[side * SIDE_PICKS]);
            set_byte(FIGHTER + side * SIDE_RECORD + 1u, costumes[side * SIDE_PICKS]);
        }
    }
    recomp_vs_cpu_versus(original);
}

/* The result menu's CHARACTER SELECT goes back to Versus's select, where one
   pad has no P2 to pick and the CPU side is random. It goes to Sparring's, as
   the Normal/Tag confirm did, and the hand-off makes the fight Versus again.
   The front end's entry (0x000cf500) takes the game mode from the owner's
   side, and the match may have left the owner at the CPU's side. */
void recomp_vs_cpu_rematch(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const bool select = fighting && byte_at(REMATCH) == CHARACTER_SELECT;
    original();
    if (!select) return;
    set_byte(OWNER, byte_at(FIGHTER - 1u) == 1u ? 0u : 1u);
    set_byte(SIDE_MODES + byte_at(OWNER), GAME_SPARRING);
    *recomp_memory_u32(MENU_STATE + MODE) = FRONTEND_SPARRING;
    active = true;
}

/* AGAIN re-rolls the picks (0x000ce2c0, from the result menu's 0x00082780):
   each side without its human bit gets its select picks wiped, so the CPU
   draws a new random fighter as in the arcade, then 0x000c6100 re-rolls every
   pick the select flagged Random (0x0048a5c0) in Versus's game mode. With
   both bits set for the call, as with two players, a fixed pick stays and a
   Random one cycles; the battle start then loads the re-rolled picks. */
void recomp_vs_cpu_rematch_picks(RecompFunction original)
{
    if (!recomp_vs_cpu_available()) {
        original();
        return;
    }
    const bool again = fighting && byte_at(GAME_MODE) == GAME_VERSUS;
    const uint8_t sides = byte_at(HUMAN_SIDES);
    if (again) set_byte(HUMAN_SIDES, 3u);
    original();
    if (!again) return;
    set_byte(HUMAN_SIDES, sides);
    memcpy(picks, recomp_memory(PICKS, PICK_BYTES), PICK_BYTES);
    memcpy(costumes, recomp_memory(COSTUMES, PICK_BYTES), PICK_BYTES);
}
