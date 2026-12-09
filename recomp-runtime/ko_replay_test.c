/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ko_replay.h"
#include "runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* USA addresses, as ko_replay.c names them. */
enum {
    ROUND_STAGE = 0x004a0474u, STAGE = 0x0047e727u, POSITION = 0x0048a300u, SHOWN = 0x00484c40u,
    WINNER = 0x0048a2ceu, FIGHTERS = 0x00484c48u, STRIDE = 0x68u, LIFE = 0x20u, REPLAYS = 0x00484c33u,
    KO_KIND = 0x0047adb0u, KO_CHARACTER = 0x0047ad95u, KO_MOVE = 0x0048a5b8u, MOVE_LISTS = 0x00306d20u,
    SINCE = 0x0048a498u, FAST = 0x0048e613u, START_TABLE = 0x0030737cu, START_TABLE_ZERO = 0x00307388u,
    END_TABLE = 0x00307394u, RING_WRITE = 0x004bc6a4u, RING_LENGTH = 0x004bc698u, REPLAY_OFF = 0x00868859u,
    FADE_STAGE = 0x004a04b4u, TASK_TABLE = 0x005e5a08u, TASK_CURRENT = 0x005e5c4cu, ROUND_TASK = 0x00079ce0u,
    ROUND_STATES = 0x00079c50u, KO_WAIT_RETURN = 0x00071714u,
    ROUND_FIBER = 0x1111u, SCHEDULER = 0x2222u, STACK = 0x00700000u,
};

static uint8_t ram[0x01000000];
RecompRuntime recomp_runtime;
uint8_t *recomp_fast_ram;
static int failures;

static void expect(const char *name, int ok)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    }
}

uint8_t *recomp_memory(uint32_t address, size_t size)
{
    if (address > sizeof ram || size > sizeof ram - address) {
        fprintf(stderr, "unexpected access %08x\n", address);
        abort();
    }
    return ram + address;
}
uint32_t *recomp_memory_u32_checked(uint32_t address) { return (uint32_t *)(void *)recomp_memory(address, 4u); }
void recomp_fpu_context_save(RecompFpuContext *context) { memset(context, 0, sizeof *context); }
void recomp_fpu_context_restore(const RecompFpuContext *context) { (void)context; }

static void put8(uint32_t at, unsigned v) { *recomp_memory(at, 1u) = (uint8_t)v; }
static void put16(uint32_t at, unsigned v) { uint16_t x = (uint16_t)v; memcpy(recomp_memory(at, 2u), &x, 2u); }
static void put32(uint32_t at, uint32_t v) { memcpy(recomp_memory(at, 4u), &v, 4u); }
static void putf(uint32_t at, float v) { memcpy(recomp_memory(at, 4u), &v, 4u); }
static unsigned get8(uint32_t at) { return *recomp_memory(at, 1u); }
static unsigned get16(uint32_t at) { uint16_t x; memcpy(&x, recomp_memory(at, 2u), 2u); return x; }
static uint32_t get32(uint32_t at) { uint32_t x; memcpy(&x, recomp_memory(at, 4u), 4u); return x; }
static float getf(uint32_t at) { float v; memcpy(&v, recomp_memory(at, 4u), 4u); return v; }

/* The round's task gives up its turn and gets it back, as the scheduler does. */
static void yield(void)
{
    recomp_ko_replay_switch(ROUND_FIBER, SCHEDULER);
    recomp_ko_replay_switch(SCHEDULER, ROUND_FIBER);
}

/* A yield in stage 2's KO wait: its return address 28 bytes up. */
static void ko_wait_yield(void)
{
    recomp_runtime.registers.esp = STACK;
    put32(STACK + 28u, KO_WAIT_RETURN);
    yield();
}

/* The round's state machine at stage 3, as USA 0x71960 plays it: the mode
   it picks, each pass from its tables through the pass step, then its end. */
static unsigned task_runs, task_stage, task_human, task_move, task_mode, poses, fades, passes;
static float pass_first[4], pass_last[4], last_steps[64];
static unsigned last_count;

static void replay_stage(void)
{
    ++task_runs;
    task_stage = get32(ROUND_STAGE);
    put8(STAGE, task_stage);
    if (task_stage != 3u) return;
    const unsigned winner = get8(WINNER), kind = get8(KO_KIND);
    task_human = get8(FIGHTERS + STRIDE * winner);
    task_move = get16(KO_MOVE);
    const uint32_t list = get32(MOVE_LISTS + 4u * get8(KO_CHARACTER));
    bool listed = false;
    for (uint32_t at = list; get16(at) != 0xffffu; at += 2u) listed |= get16(at) == task_move;
    task_mode = task_human == 1u && get16(FIGHTERS + STRIDE * (winner ^ 1u) + LIFE) == 0u && kind != 3u && listed;
    unsigned repeat = 0u;
    const float since = (float)(int)(180u - get16(SINCE));
    float pos = !task_mode ? 60.0f
        : kind == 0u ? since + getf(START_TABLE_ZERO) * 60.0f : 180.0f + getf(START_TABLE) * 60.0f;
    putf(POSITION, pos);
    passes = 0u;
    last_count = 0u;
    for (unsigned frame = 0u; frame < 600u; ++frame) {
        recomp_runtime.registers.esp = STACK - 0x100u;
        yield();
        pos = getf(POSITION);
        if (repeat < 4u) {
            if (passes <= repeat) { pass_first[repeat] = pos; passes = repeat + 1u; }
            pass_last[repeat] = pos;
        }
        if (repeat == 2u && last_count < 64u) last_steps[last_count++] = pos;
        if (task_mode) {
            const float end = repeat < 2u ? 180.0f + getf(END_TABLE + 4u * repeat) * 60.0f : 299.0f;
            if (end <= pos) {
                ++repeat;
                pos = kind == 0u ? since + getf(START_TABLE_ZERO + 4u * repeat) * 60.0f
                    : 180.0f + getf(START_TABLE + 4u * repeat) * 60.0f;
            } else {
                pos += 1.0f;
            }
        } else {
            pos += 1.0f;
        }
        putf(POSITION, pos);
        if (pos >= 299.0f) break;
    }
    put16(SHOWN, 299u);
    putf(POSITION, 299.0f);
    put32(ROUND_STAGE, 4u);
    ++poses;
    if (get8(STAGE) == get8(FADE_STAGE)) ++fades;
}

void recomp_dispatch_indirect_site(uint32_t address, uint32_t saved_esp, const char *file, int line)
{
    (void)saved_esp; (void)file; (void)line;
    if (address != ROUND_STATES) {
        fprintf(stderr, "unexpected call %08x\n", address);
        abort();
    }
    recomp_runtime.registers.ebx = 0xdeadu;
    replay_stage();
    recomp_runtime.registers.esp += 4u;
}

static void set_env(const char *value)
{
#ifdef _WIN32
    char text[64];
    snprintf(text, sizeof text, "RECOMP_KO_REPLAY=%s", value);
    _putenv(text);
#else
    setenv("RECOMP_KO_REPLAY", value, 1);
#endif
}

static bool near(float a, float b) { return fabsf(a - b) < 0.01f; }

/* A round from the fight to the KO: side `loser` falls, then `frames` are recorded. */
static void knock_out(unsigned loser, unsigned frames, unsigned write)
{
    put32(ROUND_STAGE, 1u);
    put8(STAGE, 1u);
    put16(FIGHTERS + LIFE, 60u);
    put16(FIGHTERS + STRIDE + LIFE, 60u);
    put16(RING_WRITE, write);
    yield();
    put16(FIGHTERS + STRIDE * loser + LIFE, 0u);
    put8(WINNER, loser ^ 1u);
    yield();
    put32(ROUND_STAGE, 2u);
    put8(STAGE, 2u);
    for (unsigned i = 1u; i <= frames; ++i) {
        put16(RING_WRITE, (write + i) % 300u);
        ko_wait_yield();
    }
}

/* Stage 2 picks: no replay (stage 4) or the game's own. */
static void stage_two_ends(void)
{
    put32(ROUND_STAGE, 4u);
    put8(STAGE, 4u);
    yield();
}

int main(void)
{
    /* Kasumi's list holds move 270; another character's list is empty. */
    put32(MOVE_LISTS + 4u * 5u, 0x00306b10u);
    put16(0x00306b10u, 270u);
    put16(0x00306b12u, 0xffffu);
    put32(MOVE_LISTS + 4u * 10u, 0x00306b0cu);
    put16(0x00306b0cu, 0xffffu);
    expect("listed move", recomp_ko_replay_listed_move(5u) == 270 && recomp_ko_replay_listed_move(10u) == -1 &&
        recomp_ko_replay_listed_move(200u) == -1);

    RecompKoReplayTiming timing;
    recomp_ko_replay_default_timing(&timing);
    expect("defaults", timing.cut == 16u && timing.before == 8u && timing.after == 13u && timing.last_before == 10u &&
        timing.shots == 3u && timing.speed == 1.0f && timing.last_speed == 0.85f);

    /* The game's tables. */
    const float tables[9] = {-0.5f, -0.4f, -0.3f, -0.1f, 0.0f, 0.0f, 0.3f, 0.2f, 0.2f};
    memcpy(recomp_memory(START_TABLE, sizeof tables), tables, sizeof tables);
    put32(TASK_CURRENT, 2u);
    put32(TASK_TABLE + 2u * 0x20u + 0x08u, ROUND_FIBER);
    put32(TASK_TABLE + 2u * 0x20u + 0x0cu, ROUND_TASK);
    put16(RING_LENGTH, 300u);
    put8(REPLAYS, 1u);
    put8(FADE_STAGE, 2u);
    put8(KO_KIND, 1u);
    put8(KO_CHARACTER, 5u);
    put16(KO_MOVE, 999u);
    put16(SINCE, 40u);
    put8(FIGHTERS, 1u); /* side 0 human, side 1 the CPU */

    set_env("1");
    expect("1 is dynamic offline", recomp_ko_replay_install(false));
    set_env("dynamic");
    expect("online is original", !recomp_ko_replay_install(true));
    expect("offline dynamic", recomp_ko_replay_install(false));
    recomp_runtime.registers.ebx = 0x1234u;

    /* The CPU KOs side 0 with an unlisted move; 15 frames are not enough. */
    knock_out(0u, 15u, 290u);
    expect("not yet", task_runs == 0u);
    /* Another task's yield, or a yield outside the KO wait, does nothing. */
    put16(RING_WRITE, 6u);
    put32(TASK_CURRENT, 3u);
    ko_wait_yield();
    put32(TASK_CURRENT, 2u);
    recomp_runtime.registers.esp = STACK;
    put32(STACK + 28u, 0x00071000u);
    yield();
    expect("only in the KO wait of the round's task", task_runs == 0u);
    ko_wait_yield();
    expect("the replay runs as the round's task waits", task_runs == 1u && recomp_runtime.registers.esp == STACK &&
        recomp_runtime.registers.ebx == 0x1234u);
    expect("the task saw stage 3, a human winner and a listed move",
        task_stage == 3u && task_human == 1u && task_move == 270u && task_mode == 1u);
    /* 16 recorded past the KO: the hit is frame 283. */
    expect("three passes from their leads", passes == 3u && near(pass_first[0], 275.0f) &&
        near(pass_first[1], 275.0f) && near(pass_first[2], 273.0f));
    expect("the first passes end 13 past the hit", near(pass_last[0], 296.0f) && near(pass_last[1], 296.0f));
    expect("the last pass slowed", last_count > 2u && near(last_steps[2] - last_steps[1], 0.85f) &&
        pass_last[2] >= 298.0f);
    expect("its end does not fade", fades == 0u && poses == 1u);
    expect("back to the fight", get32(ROUND_STAGE) == 2u && get8(STAGE) == 2u && get8(FIGHTERS + STRIDE) == 0u &&
        get16(KO_MOVE) == 999u && get8(FADE_STAGE) == 2u &&
        memcmp(recomp_memory(START_TABLE, sizeof tables), tables, sizeof tables) == 0);

    /* The rest of stage 2 sees replays off only while the round's task runs. */
    ko_wait_yield();
    recomp_ko_replay_switch(SCHEDULER, ROUND_FIBER);
    expect("stage 2 picks no replay", get8(REPLAY_OFF) == 1u);
    recomp_ko_replay_switch(ROUND_FIBER, SCHEDULER);
    expect("others never see it", get8(REPLAY_OFF) == 0u && task_runs == 1u);
    stage_two_ends();
    recomp_ko_replay_switch(SCHEDULER, ROUND_FIBER);
    expect("the next stage left alone", get8(REPLAY_OFF) == 0u);

    /* A human win with a listed move of a character whose list is empty: the single pass starts as the last. */
    put8(KO_CHARACTER, 10u);
    knock_out(1u, 16u, 100u);
    expect("single pass", task_runs == 2u && task_mode == 0u && near(pass_first[0], 273.0f));
    stage_two_ends();
    put8(KO_CHARACTER, 5u);

    /* A stage KO: neither replay. */
    put8(KO_KIND, 3u);
    knock_out(0u, 17u, 10u);
    recomp_ko_replay_switch(SCHEDULER, ROUND_FIBER);
    expect("a stage KO replayed by neither", task_runs == 2u && get8(REPLAY_OFF) == 1u);
    recomp_ko_replay_switch(ROUND_FIBER, SCHEDULER);
    stage_two_ends();
    put8(KO_KIND, 1u);

    /* A double KO: the game's own (none). */
    put32(ROUND_STAGE, 1u);
    yield();
    put16(FIGHTERS + LIFE, 0u);
    put16(FIGHTERS + STRIDE + LIFE, 0u);
    put8(WINNER, 2u);
    put32(ROUND_STAGE, 2u);
    for (unsigned i = 1u; i <= 17u; ++i) {
        put16(RING_WRITE, 200u + i);
        ko_wait_yield();
    }
    recomp_ko_replay_switch(SCHEDULER, ROUND_FIBER);
    expect("double KO left to the game", task_runs == 2u && get8(REPLAY_OFF) == 0u);
    stage_two_ends();

    /* Fast speed: the game's own. */
    put8(FAST, 1u);
    knock_out(0u, 17u, 40u);
    expect("fast speed left to the game", task_runs == 2u);
    stage_two_ends();
    put8(FAST, 0u);

    /* Original: the game's own. */
    set_env("original");
    expect("original", !recomp_ko_replay_install(false));
    set_env("");
    expect("off unless asked for", !recomp_ko_replay_install(false));
    knock_out(0u, 17u, 60u);
    expect("original left alone", task_runs == 2u);

    if (failures == 0) puts("ko replay tests passed");
    return failures != 0;
}
