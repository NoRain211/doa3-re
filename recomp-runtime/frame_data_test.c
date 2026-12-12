/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "frame_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void expect(const char *name, int ok)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    }
}

static RecompFrameFighter idle(void)
{
    RecompFrameFighter f;
    memset(&f, 0, sizeof f);
    return f;
}

static RecompFrameFighter strike(uint16_t move, uint8_t phase)
{
    RecompFrameFighter f = idle();
    f.move = move;
    f.motion = RECOMP_MOTION_STRIKE;
    f.phase = phase;
    f.has_record = true;
    f.record[0] = 4u;
    f.record[1] = 2u;
    f.record[2] = 7u;
    f.has_priority = true;
    f.priority = 3u;
    return f;
}

static RecompFrameFighter stun(uint8_t motion, uint16_t reaction, bool actionable)
{
    RecompFrameFighter f = idle();
    f.move = reaction;
    f.motion = motion;
    f.actionable = actionable;
    return f;
}

static void push(RecompFrameFighter a, RecompFrameFighter b)
{
    const RecompFrameFighter f[2] = {a, b};
    recomp_frame_data_push(f);
}

/* P1's 4/2/7 strike (move 0x90) meets P2 on its first active frame; P2 is in
   the given reaction for stun_frames, then free. */
static void exchange(uint8_t reaction, unsigned stun_frames)
{
    for (unsigned f = 1u; f <= 13u; ++f) {
        const uint8_t phase = f <= 4u ? 0u : f <= 6u ? 1u : 2u;
        push(strike(0x90u, phase), f >= 5u && f - 5u < stun_frames ? stun(reaction, 0x4100u, false) : idle());
    }
    for (unsigned f = 14u; f < 5u + stun_frames; ++f) push(idle(), stun(reaction, 0x4100u, false));
    push(idle(), idle());
    push(idle(), idle());
}

int main(void)
{
    /* Phases. */
    RecompFrameFighter f = strike(0x90u, 0u);
    expect("startup", recomp_frame_data_phase(&f) == RECOMP_METER_STARTUP);
    f.phase = 1u;
    expect("active", recomp_frame_data_phase(&f) == RECOMP_METER_ACTIVE);
    f.phase = 2u;
    expect("recovery", recomp_frame_data_phase(&f) == RECOMP_METER_RECOVERY);
    f = stun(RECOMP_MOTION_GUARD_STUN, 0x42cbu, false);
    expect("guard stun", recomp_frame_data_phase(&f) == RECOMP_METER_GUARD_STUN && !recomp_frame_data_free(&f));
    f.actionable = true;
    expect("guard stun's tail is free", recomp_frame_data_phase(&f) == RECOMP_METER_IDLE && recomp_frame_data_free(&f));
    f.new_motion = true;
    expect("a stale actionable flag", recomp_frame_data_phase(&f) == RECOMP_METER_GUARD_STUN);
    f = stun(RECOMP_MOTION_CRITICAL, 0x4100u, true);
    expect("critical stun", recomp_frame_data_phase(&f) == RECOMP_METER_HIT_STUN && !recomp_frame_data_free(&f));
    f = stun(RECOMP_MOTION_THROWN_A, 0x4200u, false);
    expect("thrown", recomp_frame_data_phase(&f) == RECOMP_METER_HIT_STUN);
    f = stun(RECOMP_MOTION_THROW_HOLDER_B, 0x200u, false);
    expect("throwing is busy", recomp_frame_data_phase(&f) == RECOMP_METER_RECOVERY);
    f = stun(12u, 0x4300u, false);
    expect("an untracked class is idle on the meter", recomp_frame_data_phase(&f) == RECOMP_METER_IDLE &&
        !recomp_frame_data_free(&f));

    char text[96];
    recomp_frame_data_reset();
    recomp_frame_data_text(0u, text, sizeof text);
    expect("nothing yet", strcmp(text, "P1 -") == 0);
    recomp_frame_meter_text(text, sizeof text);
    expect("no summary yet", text[0] == '\0');

    /* On hit: P2 free on frame 19, P1 on frame 14: +5. */
    exchange(RECOMP_MOTION_HIT_STUN, 14u);
    const RecompFrameDataMove *m = recomp_frame_data_move(0u);
    expect("the move", m->valid && m->move == 0x90u && m->startup == 4u && m->active == 2u && m->recovery == 7u);
    expect("on hit", m->outcome == RECOMP_FRAME_DATA_HIT && m->has_advantage && m->advantage == 5);
    recomp_frame_data_text(0u, text, sizeof text);
    expect("hit text", strcmp(text, "P1 STR 4 ACT 2 REC 7  ON HIT +5") == 0);
    recomp_frame_data_skill_text(0u, text, sizeof text);
    expect("skill text", strcmp(text, "P1 STRIKE 0x0090 PRI 3") == 0);
    recomp_frame_meter_text(text, sizeof text);
    expect("meter agrees", strcmp(text, "P1 STARTUP 4  TOTAL 13  ADV +5") == 0);

    /* On guard: P2 free three frames before P1: -3. */
    recomp_frame_data_reset();
    exchange(RECOMP_MOTION_GUARD_STUN, 6u);
    m = recomp_frame_data_move(0u);
    expect("on guard", m->outcome == RECOMP_FRAME_DATA_GUARD && m->has_advantage && m->advantage == -3);
    recomp_frame_data_text(0u, text, sizeof text);
    expect("guard text", strcmp(text, "P1 STR 4 ACT 2 REC 7  ON GUARD -3") == 0);

    /* Guard stun that ends at the actionable flag while its reaction plays on. */
    recomp_frame_data_reset();
    for (unsigned i = 1u; i <= 13u; ++i) {
        const uint8_t phase = i <= 4u ? 0u : i <= 6u ? 1u : 2u;
        push(strike(0x90u, phase), i >= 5u ? stun(RECOMP_MOTION_GUARD_STUN, 0x42cbu, i >= 12u) : idle());
    }
    push(idle(), stun(RECOMP_MOTION_GUARD_STUN, 0x42cbu, true));
    m = recomp_frame_data_move(0u);
    expect("actionable ends guard stun", m->has_advantage && m->advantage == -2);

    /* A critical stun has no advantage. */
    recomp_frame_data_reset();
    exchange(RECOMP_MOTION_CRITICAL, 20u);
    m = recomp_frame_data_move(0u);
    expect("critical", m->outcome == RECOMP_FRAME_DATA_CRITICAL && !m->has_advantage);
    recomp_frame_data_text(0u, text, sizeof text);
    expect("critical text", strcmp(text, "P1 STR 4 ACT 2 REC 7  CRITICAL") == 0);

    /* Hit stun into an untracked class (a knockdown): the hit, no number. */
    recomp_frame_data_reset();
    for (unsigned i = 1u; i <= 13u; ++i) {
        const uint8_t phase = i <= 4u ? 0u : i <= 6u ? 1u : 2u;
        push(strike(0x90u, phase), i >= 5u ? stun(i < 9u ? RECOMP_MOTION_HIT_STUN : 12u, 0x4100u, false) : idle());
    }
    push(idle(), idle());
    m = recomp_frame_data_move(0u);
    expect("knockdown", m->outcome == RECOMP_FRAME_DATA_HIT && !m->has_advantage);

    /* A whiff: the move, no outcome. */
    recomp_frame_data_reset();
    exchange(RECOMP_MOTION_HIT_STUN, 0u);
    m = recomp_frame_data_move(0u);
    expect("whiff", m->valid && m->outcome == RECOMP_FRAME_DATA_NONE && !m->has_advantage);

    /* A link while P2 is still stunned: the second move, no advantage. */
    recomp_frame_data_reset();
    for (unsigned i = 1u; i <= 13u; ++i) {
        const uint8_t phase = i <= 4u ? 0u : i <= 6u ? 1u : 2u;
        push(strike(0x90u, phase), i >= 5u ? stun(RECOMP_MOTION_HIT_STUN, 0x4100u, false) : idle());
    }
    push(idle(), stun(RECOMP_MOTION_HIT_STUN, 0x4100u, false));
    push(strike(0x91u, 0u), stun(RECOMP_MOTION_HIT_STUN, 0x4100u, false));
    m = recomp_frame_data_move(0u);
    expect("the link is the last move", m->move == 0x91u && m->outcome == RECOMP_FRAME_DATA_NONE);
    for (unsigned i = 0u; i < 10u; ++i) push(strike(0x91u, i < 3u ? 0u : 2u), idle());
    push(idle(), idle());
    m = recomp_frame_data_move(0u);
    expect("a link has no advantage", !m->has_advantage);

    /* The same move again restarts the measurement. */
    recomp_frame_data_reset();
    push(strike(0x90u, 0u), idle());
    push(strike(0x90u, 2u), idle());
    push(strike(0x90u, 0u), idle());
    push(strike(0x90u, 1u), stun(RECOMP_MOTION_GUARD_STUN, 0x42cbu, false));
    m = recomp_frame_data_move(0u);
    expect("a repeated move is a new move", m->valid && m->outcome == RECOMP_FRAME_DATA_GUARD);

    /* P2 attacks: its own row. */
    recomp_frame_data_reset();
    push(idle(), strike(0x93u, 0u));
    push(stun(RECOMP_MOTION_GUARD_STUN, 0x42ccu, false), strike(0x93u, 1u));
    push(idle(), idle());
    push(idle(), idle());
    m = recomp_frame_data_move(1u);
    expect("p2's move", m->valid && m->move == 0x93u && m->outcome == RECOMP_FRAME_DATA_GUARD &&
        m->has_advantage && m->advantage == 0);
    recomp_frame_data_text(1u, text, sizeof text);
    expect("zero has no sign", strcmp(text, "P2 STR 4 ACT 2 REC 7  ON GUARD 0") == 0);

    if (failures != 0) return EXIT_FAILURE;
    puts("frame data ok");
    return EXIT_SUCCESS;
}
