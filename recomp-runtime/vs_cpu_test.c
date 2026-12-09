/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vs_cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Synthetic guest RAM. The stand-ins for the game's functions record the
   modes they ran under, as the game's own code reads them. */
RecompRuntime recomp_runtime;
uint8_t *recomp_fast_ram;

uint8_t *recomp_memory(uint32_t address, size_t width)
{
    if (address + width > RECOMP_XBOX_RAM_SIZE) abort();
    return recomp_fast_ram + address;
}
uint32_t *recomp_memory_u32_checked(uint32_t address)
{
    return (uint32_t *)(void *)recomp_memory(address, 4u);
}

enum {
    SLOTS = 0x008613a8u, PADS = 0x005e5ed0u, GAME_MODE = 0x0047e723u, BATTLE_MODE = 0x0048a528u,
    PLAYERS = 0x0047e764u, DIFFICULTY = 0x00479d24u, STORY_DIFFICULTY = 0x00484d78u,
    PICKS = 0x00484c34u, COSTUMES = 0x0048a2f0u, FIGHTER = 0x00484c49u, REMATCH = 0x0048a490u,
    HUMAN_SIDES = 0x00488984u, RANDOM_FLAGS = 0x0048a5c0u,
    MENU = 0x00861000u, MODE = MENU + 0x1d8u, TAG = MENU + 0x1e5u, SCREEN_STATE = MENU + 0x124u,
};

static uint8_t *b(uint32_t address) { return recomp_memory(address, 1u); }
static uint32_t *u(uint32_t address) { return recomp_memory_u32_checked(address); }
static uint16_t *w(uint32_t address) { return (uint16_t *)(void *)recomp_memory(address, 2u); }

static uint32_t slot_mode, input_mode, banner_mode, hand_mode;
static unsigned slot_calls, input_calls;

/* The slot fill: Versus is closed with fewer than two pads. */
static void slots(void) { ++slot_calls; *u(SLOTS + 20u) = 0u; }
/* The Normal/Tag input: a confirm leaves, and Versus refuses one pad. */
static void input(void)
{
    ++input_calls;
    input_mode = *u(MODE);
    if (input_mode == 5u && (*u(PADS) == 1u || *u(PADS) == 2u || *u(PADS) == 4u || *u(PADS) == 8u)) return;
    if (*b(TAG) == 0u) *w(SCREEN_STATE) = 2u;
}
static void banner(void) { banner_mode = *u(MODE); }
/* A fight function that reads the players byte; the round end may set 3. */
static uint8_t seen_players, end_players;
static void fight(void) { seen_players = *b(PLAYERS); if (end_players != 0u) *b(PLAYERS) = end_players; }
/* The hand-off: the fight's mode is the game's. */
static void hand_off(void)
{
    hand_mode = *b(GAME_MODE);
    *b(BATTLE_MODE) = hand_mode;
    *b(PICKS + 5u) = 5u;
    *b(COSTUMES + 5u) = 1u;
}
/* The battle start loads each side's fighter. */
static uint8_t start_pick, start_costume;
static void start(void) { start_pick = *b(FIGHTER + 0x68u); start_costume = *b(FIGHTER + 0x69u); fight(); }
/* AGAIN's re-roll: a side without its human bit draws a new fighter, and a
   pick flagged Random draws another. */
static uint8_t reroll_sides;
static void reroll(void)
{
    reroll_sides = *b(HUMAN_SIDES);
    for (uint32_t side = 0u; side < 2u; ++side) {
        if ((reroll_sides & (1u << side)) == 0u) *b(PICKS + side * 5u) = 9u;
        if (*b(RANDOM_FLAGS + side * 5u) != 0u) *b(PICKS + side * 5u) = 11u;
    }
}

static int failures;
static void expect(const char *name, int ok)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    }
}

int main(void)
{
    recomp_fast_ram = calloc(1u, RECOMP_XBOX_RAM_SIZE);
    if (recomp_fast_ram == NULL) return 1;
    recomp_runtime.registers.esi = MENU;

    expect("usa addresses", recomp_vs_cpu_available());

    /* The slot: Versus opens with one pad. */
    *u(PADS) = 1u;
    recomp_vs_cpu_slots(slots);
    expect("versus open", slot_calls == 1u && *u(SLOTS + 20u) == 2u);

    /* Normal with one pad confirms as Sparring and the screen is Versus's after a refusal. */
    *u(MODE) = 5u;
    *b(TAG) = 0u;
    recomp_vs_cpu_banner(banner);
    expect("warning off", banner_mode == 6u && *u(MODE) == 5u);
    recomp_vs_cpu_battle_type(input);
    expect("sparring confirm", input_mode == 6u && *u(MODE) == 6u && *w(SCREEN_STATE) == 2u);

    /* The screen's later frames leave the mode as it is. */
    recomp_vs_cpu_battle_type(input);
    expect("leaving frames", *u(MODE) == 6u && *w(SCREEN_STATE) == 2u);

    /* The hand-off puts Versus's game mode back. */
    *b(GAME_MODE) = 7u;
    *b(STORY_DIFFICULTY) = 2u;
    recomp_vs_cpu_handoff(hand_off);
    expect("versus fight", hand_mode == 7u && *b(GAME_MODE) == 4u && *b(BATTLE_MODE) == 4u && *b(PLAYERS) == 1u);
    expect("story difficulty", *b(DIFFICULTY) == 2u);

    /* The fight keeps 0 for the AI; the label and round end see Versus's 1. */
    *b(PLAYERS) = 0u;
    recomp_vs_cpu_versus(fight);
    expect("versus label", seen_players == 1u && *b(PLAYERS) == 0u);
    end_players = 3u;
    recomp_vs_cpu_versus(fight);
    expect("versus ending", seen_players == 1u && *b(PLAYERS) == 3u);
    end_players = 0u;

    /* The battle start loads the hand-off's pick, not what the main loop left. */
    *b(PICKS + 5u) = 2u;
    *b(FIGHTER + 0x68u) = 2u;
    *b(PLAYERS) = 0u;
    recomp_vs_cpu_start(start);
    expect("start picks", start_pick == 5u && start_costume == 1u && *b(PICKS + 5u) == 5u && seen_players == 1u);

    /* AGAIN: the CPU's fixed pick stays, the human's Random pick cycles, and
       the battle start loads the re-rolled picks. */
    *b(HUMAN_SIDES) = 1u;
    *b(PICKS) = 3u;
    *b(RANDOM_FLAGS) = 1u;
    recomp_vs_cpu_rematch_picks(reroll);
    expect("again as two players", reroll_sides == 3u && *b(HUMAN_SIDES) == 1u);
    expect("again re-rolls random", *b(PICKS) == 11u && *b(PICKS + 5u) == 5u);
    *b(PICKS) = 2u;
    recomp_vs_cpu_start(start);
    expect("again loads re-roll", *b(FIGHTER) == 11u && start_pick == 5u);
    *b(RANDOM_FLAGS) = 0u;

    /* The result menu's CHARACTER SELECT goes to Sparring's select, and its
       hand-off makes a Versus fight again. */
    *b(REMATCH) = 2u;
    *b(FIGHTER - 1u) = 1u;
    *b(0x0048899fu) = 1u;
    *u(MODE) = 5u;
    recomp_vs_cpu_rematch(banner);
    expect("rematch select", *b(0x0048899fu) == 0u && *b(0x0048a2a4u) == 7u && *u(0x008610e0u + 0x1d8u) == 6u);
    *b(GAME_MODE) = 7u; /* as the front end's entry sets it from the owner's side */
    recomp_vs_cpu_handoff(hand_off);
    expect("rematch fight", hand_mode == 7u && *b(GAME_MODE) == 4u);
    *b(REMATCH) = 1u;
    *b(GAME_MODE) = 4u;
    recomp_vs_cpu_rematch(banner);
    expect("again stays", *b(GAME_MODE) == 4u);

    /* Back at the Normal/Tag screen from the select: Versus's again. */
    *w(SCREEN_STATE) = 0u;
    recomp_vs_cpu_battle_type(input);
    expect("back at screen", input_mode == 6u && *u(MODE) == 6u && *w(SCREEN_STATE) == 2u);
    *w(SCREEN_STATE) = 0u;
    *b(TAG) = 1u;
    recomp_vs_cpu_battle_type(input);
    expect("tag refused", input_mode == 5u && *u(MODE) == 5u && *w(SCREEN_STATE) == 0u);
    recomp_vs_cpu_banner(banner);
    expect("tag warned", banner_mode == 5u);

    /* Two pads and real Sparring pass through. */
    *b(TAG) = 0u;
    *u(PADS) = 3u;
    recomp_vs_cpu_battle_type(input);
    expect("two pads", input_mode == 5u && *u(MODE) == 5u);
    *w(SCREEN_STATE) = 0u;
    *u(MODE) = 6u;
    *u(PADS) = 1u;
    recomp_vs_cpu_battle_type(input);
    expect("real sparring", input_mode == 6u);
    *b(GAME_MODE) = 7u;
    recomp_vs_cpu_slots(slots);
    recomp_vs_cpu_handoff(hand_off);
    expect("sparring fight", *b(GAME_MODE) == 7u);
    *b(GAME_MODE) = 4u;
    *b(HUMAN_SIDES) = 1u;
    recomp_vs_cpu_rematch_picks(reroll);
    expect("other rematches keep the bits", reroll_sides == 1u && *b(PICKS + 5u) == 9u);
    *b(PLAYERS) = 0u;
    recomp_vs_cpu_versus(fight);
    expect("sparring players", seen_players == 0u);

    free(recomp_fast_ram);
    return failures == 0 ? 0 : 1;
}
