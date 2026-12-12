/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ko_replay.h"

#include "doa3_build.h"
#include "kernel_abi.h"
#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Europe 3.2 has no verified addresses yet: its builds use Japan's, which are
   never applied because install() declines there. */
#define KO_DOA3(usa, japan) DOA3(usa, japan, japan)

/* DOA3's KO replay, ported from DOA2U's (doa2u-re 749d186fa). Addresses are
   USA 1.0 and Japan 3.1 (KO_DOA3(usa, japan)); Japan inlines the round's stages
   into one function, so both builds enter the replay through the round's
   state machine rather than the replay stage itself.

   The round runs in a task (USA 0x79ce0, Japan 0x72070) that yields a frame
   (0x9e562 -> SwitchToFiber) and then steps the round's state machine (USA
   0x79c50, Japan 0x72f50) on ROUND_STAGE: 1 is the fight; a KO moves it to 2,
   which waits out the KO's slow motion (at least 120 frames) in a loop of
   yields, then picks 3, the replay (USA 0x71960), or 4 when there is none.
   Stage functions copy ROUND_STAGE to STAGE as they begin, and the world
   reads that copy: while it is 3 it plays the snapshot ring instead of the
   fight, and when it leaves 3 it puts the live fight back.

   The replay plays the ring back, POSITION the frame shown (0 oldest .. 299
   newest). Its multi-angle mode needs a human winner (the fighter's first
   byte 1), the KO move on the attacker's list (MOVE_LISTS by KO_CHARACTER,
   16-bit moves ending 0xffff) and a KO kind other than 3. It plays three
   passes, each from a camera of its own: pass i starts at START_TABLE[i] * 60
   + 180 (START_TABLE_ZERO and SINCE for KO kind 0) and its pass step (USA
   0x70900, Japan 0x7e040) adds a frame until it reaches END_TABLE[i] * 60 +
   180, or 299 for the last.

   Dynamic does it all from data and the fiber switch hook, without lifting
   anything again:
   - A side's life falling to 0 in the fight notes the ring's write index.
   - Once the ring has recorded `cut` frames past it, as the round's task
     yields in stage 2's wait (its return address on the stack), the hook
     runs the state machine there with the stage set to 3, a listed KO move
     and the winner marked human, and the pass tables rewritten for the
     timing. The round's task waits on it while the world plays the ring.
     The hook nudges POSITION at each of the replay's own yields for the
     slower last pass. FADE_STAGE 0xff keeps the replay's end from fading.
   - Then the stage, the tables and the bytes go back: the world puts the
     fight back and the fall plays live as stage 2's wait goes on. While the
     round's task runs the rest of stage 2, REPLAY_OFF (a flag only stage 2's
     choice reads) is 1, so the game picks stage 4 without its own replay.
   - A KO of the stage's (KO kind 3: hazards, fences, falls into another
     area) gets no replay at all: neither ours nor the game's.

   Fast game speed (FAST, 250-frame ring timing) keeps the game's own replay.
   shortcut: Dynamic covers normal speed only; derive the fast pass timing
   from 0x70900's scaling if players ask for it. */
enum {
    ROUND_STAGE = KO_DOA3(0x004a0474u, 0x005b1424u),
    STAGE = KO_DOA3(0x0047e727u, 0x00596a37u),
    POSITION = KO_DOA3(0x0048a300u, 0x005a2630u),
    SHOWN = KO_DOA3(0x00484c40u, 0x0059cf50u),
    WINNER = KO_DOA3(0x0048a2ceu, 0x005a25feu),
    FIGHTERS = KO_DOA3(0x00484c48u, 0x0059cf58u), /* +0 1 when human, +0x20 life */
    SIDE_STRIDE = 0x68u,
    LIFE = 0x20u,
    REPLAYS = KO_DOA3(0x00484c33u, 0x0059cf43u),
    REPLAYS_TOO = KO_DOA3(0x0048a3f4u, 0x005a2724u),
    KO_KIND = KO_DOA3(0x0047adb0u, 0x00593030u),
    KO_CHARACTER = KO_DOA3(0x0047ad95u, 0x00593015u),
    KO_MOVE = KO_DOA3(0x0048a5b8u, 0x005a28e8u),
    MOVE_LISTS = KO_DOA3(0x00306d20u, 0x00303748u),
    SINCE = KO_DOA3(0x0048a498u, 0x005a27c8u),
    FAST = KO_DOA3(0x0048e613u, 0x00c59867u),
    START_TABLE = KO_DOA3(0x0030737cu, 0x00303c84u),
    START_TABLE_ZERO = KO_DOA3(0x00307388u, 0x00303c90u),
    END_TABLE = KO_DOA3(0x00307394u, 0x00303c9cu),
    RING_WRITE = KO_DOA3(0x004bc6a4u, 0x005cd574u),
    RING_LENGTH = KO_DOA3(0x004bc698u, 0x005cd568u),
    /* What stage 2 checks before it picks the replay. */
    GAME_MODE = KO_DOA3(0x0048a528u, 0x005a2858u),
    MODE_FLAG = KO_DOA3(0x0047e764u, 0x00596a74u),
    PROGRESS = KO_DOA3(0x0047e7ccu, 0x00596adcu),
    SKIP_A = KO_DOA3(0x0047ad58u, 0x00592fd8u),
    SKIP_B = KO_DOA3(0x00868858u, 0x009bf5f4u),
    REPLAY_OFF = KO_DOA3(0x00868859u, 0x009bf5f5u),
    /* The stage whose end fades the screen (0xff none), and a byte the replay sets. */
    FADE_STAGE = KO_DOA3(0x004a04b4u, 0x005b1464u),
    REPLAY_BYTE = KO_DOA3(0x004705c2u, 0x00588836u),
    /* The task table, as scene_freeze_adapter.c reads it. */
    TASK_TABLE = KO_DOA3(0x005e5a08u, 0x0073c400u),
    TASK_CURRENT = KO_DOA3(0x005e5c4cu, 0x0073c644u),
    TASK_COUNT = 17u,
    TASK_RECORD_SIZE = 0x20u,
    TASK_FIBER = 0x08u,
    TASK_FUNCTION = 0x0cu,
    ROUND_TASK = KO_DOA3(0x00079ce0u, 0x00072070u),
    ROUND_STATES = KO_DOA3(0x00079c50u, 0x00072f50u),
    /* Stage 2's wait loop: the return address of its yield, 28 bytes above
       SwitchToFiber's entry as the fiber adapter sees it. */
    KO_WAIT_RETURN = KO_DOA3(0x00071714u, 0x00073d5eu),

    FIGHT_STAGE = 1u,
    KO_STAGE = 2u,
    REPLAY_STAGE = 3u,
    PASSES = 3u,
    NEWEST = 299u,
    RING_FRAMES = 300u,
    CHARACTERS = 24u,
};
_Static_assert(START_TABLE_ZERO == START_TABLE + 12u && END_TABLE == START_TABLE + 24u,
    "the pass tables are saved as one block");

static struct {
    bool enabled;
    bool pending;            /* a KO this round, its replay to come */
    uint16_t ko_write;       /* the ring's write index at the KO */
    uint16_t lives[2];
    bool nested;             /* our replay is running */
    bool first;              /* its first yield is still to come */
    unsigned pass;
    float last_at;
    float starts[PASSES];
    bool replayed;           /* ours ran (or a stage KO): the game's is skipped */
    bool off_set;            /* REPLAY_OFF is ours while the round's task runs */
    uint8_t off_saved;
    RecompKoReplayTiming timing;
} state;

void recomp_ko_replay_default_timing(RecompKoReplayTiming *timing)
{
    *timing = (RecompKoReplayTiming){16u, 8u, 13u, 10u, 3u, 1.0f, 0.85f};
}

static uint8_t u8(uint32_t at) { return *recomp_memory(at, 1u); }
static uint16_t u16(uint32_t at) { return *recomp_memory_u16(at); }
static float f32(uint32_t at)
{
    float value;
    memcpy(&value, recomp_memory(at, 4u), 4u);
    return value;
}
static void put_f32(uint32_t at, float value) { memcpy(recomp_memory(at, 4u), &value, 4u); }

int recomp_ko_replay_listed_move(uint8_t character)
{
    if (character >= CHARACTERS) return -1;
    const uint32_t list = *recomp_memory_u32(MOVE_LISTS + 4u * character);
    if (list == 0u) return -1;
    const uint16_t move = u16(list);
    return move == 0xffffu ? -1 : (int)move;
}

static unsigned recorded_since_ko(void)
{
    const uint16_t length = u16(RING_LENGTH);
    if (length == 0u) return 0u;
    return (unsigned)((u16(RING_WRITE) + length - state.ko_write % length) % length);
}

/* As stage 2 decides (USA 0x711f0's end, Japan 0x72f50 case 2): a KO the
   game would replay. */
static bool game_would_replay(void)
{
    const uint8_t winner = u8(WINNER), mode = u8(GAME_MODE);
    const bool would = winner < 2u && u16(FIGHTERS + SIDE_STRIDE * (winner ^ 1u) + LIFE) == 0u &&
        (u8(REPLAYS) != 0u || u8(REPLAYS_TOO) != 0u) && mode != 10u &&
        !(mode == 5u && u8(MODE_FLAG) == 0u) && u8(SKIP_A) != 1u && u8(SKIP_B) != 1u && u8(REPLAY_OFF) != 1u &&
        !(mode == 2u && u8(MODE_FLAG) == 0u && u8(PROGRESS) >= 6u);
    if (!would)
        fprintf(stderr, "recomp ko replay: the game's own (winner %u, replays %u/%u, mode %u)\n", winner,
            u8(REPLAYS), u8(REPLAYS_TOO), mode);
    return would;
}

static void run_replay(void)
{
    const RecompKoReplayTiming *timing = &state.timing;
    const unsigned last = timing->shots - 1u;
    const float ko = (float)NEWEST - (float)recorded_since_ko();
    float ends[PASSES];
    for (unsigned i = 0u; i < PASSES; ++i) {
        state.starts[i] = ko - (float)(i >= last ? timing->last_before : timing->before);
        if (state.starts[i] < 0.0f) state.starts[i] = 0.0f;
        /* The pass step shows its end frame, then ends at the next step; the
           half keeps the table's rounding off that frame. The last runs on
           to 299, where the replay ends. */
        ends[i] = i >= last ? 1000.0f : ko + (float)timing->after - 0.5f;
    }
    const uint32_t human = FIGHTERS + SIDE_STRIDE * u8(WINNER);
    const uint32_t round_stage = *recomp_memory_u32(ROUND_STAGE);
    const uint8_t stage = u8(STAGE), was_human = u8(human), fade = u8(FADE_STAGE), replay_byte = u8(REPLAY_BYTE);
    const uint16_t old_move = u16(KO_MOVE), shown = u16(SHOWN);
    const float position = f32(POSITION);
    float tables[3 * PASSES];
    memcpy(tables, recomp_memory(START_TABLE, sizeof tables), sizeof tables);
    const int move = recomp_ko_replay_listed_move(u8(KO_CHARACTER));
    const float since = (float)u16(SINCE);
    for (unsigned i = 0u; i < PASSES; ++i) {
        put_f32(START_TABLE + 4u * i, (state.starts[i] - 180.0f) / 60.0f);
        put_f32(START_TABLE_ZERO + 4u * i, (state.starts[i] - 180.0f + since) / 60.0f);
        put_f32(END_TABLE + 4u * i, (ends[i] - 180.0f) / 60.0f);
    }
    *recomp_memory(human, 1u) = 1u;
    if (move >= 0) *recomp_memory_u16(KO_MOVE) = (uint16_t)move;
    *recomp_memory_u32(ROUND_STAGE) = REPLAY_STAGE;
    *recomp_memory(FADE_STAGE, 1u) = 0xffu;
    fprintf(stderr, "recomp ko replay: replaying side %u's KO now (move %d, KO kind %u)\n", u8(WINNER) ^ 1u, move,
        u8(KO_KIND));

    const RecompRegisters registers = recomp_runtime.registers;
    RecompFpuContext fpu;
    recomp_fpu_context_save(&fpu);
    state.nested = state.first = true;
    kernel_call_guest(ROUND_STATES, NULL, 0u);
    state.nested = false;
    recomp_fpu_context_restore(&fpu);
    recomp_runtime.registers = registers;

    memcpy(recomp_memory(START_TABLE, sizeof tables), tables, sizeof tables);
    *recomp_memory(human, 1u) = was_human;
    *recomp_memory_u16(KO_MOVE) = old_move;
    *recomp_memory_u16(SHOWN) = shown;
    put_f32(POSITION, position);
    *recomp_memory(FADE_STAGE, 1u) = fade;
    *recomp_memory(REPLAY_BYTE, 1u) = replay_byte;
    *recomp_memory_u32(ROUND_STAGE) = round_stage;
    *recomp_memory(STAGE, 1u) = stage;
    state.replayed = true;
    fprintf(stderr, "recomp ko replay: back to the fight\n");
}

/* One of our replay's own yields: the frame it will show next. */
static void steer(void)
{
    const unsigned last = state.timing.shots - 1u;
    float at = f32(POSITION);
    if (state.first) {
        state.first = false;
        state.pass = 0u;
    } else if (at < state.last_at) {
        ++state.pass; /* the task moved on to the next pass and its camera */
    } else {
        at += (state.pass >= last ? state.timing.last_speed : state.timing.speed) - 1.0f;
    }
    if (at < state.starts[last]) at = state.starts[last]; /* the single-pass mode: start as the last pass */
    put_f32(POSITION, at);
    state.last_at = at;
}

static void decide(void)
{
    state.pending = false;
    if (u8(FAST) != 0u) {
        fprintf(stderr, "recomp ko replay: the game's own (fast speed)\n");
    } else if (u16(RING_LENGTH) != RING_FRAMES) {
        fprintf(stderr, "recomp ko replay: the game's own (ring of %u)\n", u16(RING_LENGTH));
    } else if (u8(KO_KIND) == 3u) {
        state.replayed = true;
        fprintf(stderr, "recomp ko replay: a KO of the stage's: no replay\n");
    } else if (game_would_replay()) {
        run_replay();
    }
}

/* The round's task gives up its turn. */
static void round_yields(void)
{
    if (state.off_set) {
        *recomp_memory(REPLAY_OFF, 1u) = state.off_saved;
        state.off_set = false;
    }
    if (state.nested) {
        steer();
        return;
    }
    const uint32_t stage = *recomp_memory_u32(ROUND_STAGE);
    const bool fight = stage == FIGHT_STAGE || stage == KO_STAGE;
    for (unsigned side = 0u; side < 2u; ++side) {
        const uint16_t life = u16(FIGHTERS + SIDE_STRIDE * side + LIFE);
        if (fight && life == 0u && state.lives[side] != 0u && !state.pending && !state.replayed) {
            state.pending = true;
            state.ko_write = u16(RING_WRITE);
            fprintf(stderr, "recomp ko replay: side %u KO'd\n", side);
        }
        state.lives[side] = life;
    }
    if (!fight) {
        state.pending = state.replayed = false;
        return;
    }
    const uint32_t esp = recomp_runtime.registers.esp;
    if (state.pending && stage == KO_STAGE && esp <= UINT32_MAX - 32u &&
        *recomp_memory_u32(esp + 28u) == KO_WAIT_RETURN && recorded_since_ko() >= state.timing.cut)
        decide();
}

/* The round's task gets its turn: after ours, stage 2 picks no replay. */
static void round_resumes(void)
{
    if (state.nested || !state.replayed || state.off_set || *recomp_memory_u32(ROUND_STAGE) != KO_STAGE) return;
    state.off_saved = u8(REPLAY_OFF);
    state.off_set = true;
    *recomp_memory(REPLAY_OFF, 1u) = 1u;
}

bool recomp_ko_replay_switch(uint32_t outgoing_handle, uint32_t target_handle)
{
    const uint32_t slot = *recomp_memory_u32(TASK_CURRENT);
    if (!state.enabled || slot >= TASK_COUNT) return false;
    const uint32_t record = TASK_TABLE + slot * TASK_RECORD_SIZE;
    if (*recomp_memory_u32(record + TASK_FUNCTION) != ROUND_TASK) return false;
    const uint32_t fiber = *recomp_memory_u32(record + TASK_FIBER);
    if (outgoing_handle == fiber && target_handle != fiber) round_yields();
    else if (target_handle == fiber && outgoing_handle != fiber) round_resumes();
    return false;
}

bool recomp_ko_replay_install(bool online)
{
    const char *choice = getenv("RECOMP_KO_REPLAY");
    memset(&state, 0, sizeof state);
    recomp_ko_replay_default_timing(&state.timing);
    /* Opt-in: RECOMP_KO_REPLAY=1 (or dynamic). Europe has no verified addresses. */
#ifdef RECOMP_DOA3_EUR_BINDINGS
    const bool supported = false;
#else
    const bool supported = true;
#endif
    state.enabled = supported && !online && choice != NULL &&
        (strcmp(choice, "1") == 0 || strcmp(choice, "dynamic") == 0);
    if (!state.enabled)
        fprintf(stderr, "recomp ko replay: original%s\n", online ? " (online, replay or deterministic run)" : "");
    return state.enabled;
}
