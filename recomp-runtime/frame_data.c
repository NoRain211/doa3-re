/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "frame_data.h"

#include <stdio.h>
#include <string.h>

/* The measurement of one attacker's move after it connects: each side's
   first free frame on the module's clock. */
typedef struct FrameWatch {
    bool active;
    bool attacker_done, defender_done;
    uint16_t defender_move;     /* the reaction the move caused */
    uint32_t attacker_free, defender_free;
} FrameWatch;

static struct {
    bool has_prev;
    RecompFrameFighter prev[2];
    RecompFrameDataMove move[2];
    FrameWatch watch[2];        /* per attacking side */
    uint32_t clock;
} fd;

bool recomp_frame_data_attacking(uint8_t motion)
{
    return motion == RECOMP_MOTION_STRIKE_MOVING || motion == RECOMP_MOTION_STRIKE || motion == RECOMP_MOTION_HOLD ||
        motion == RECOMP_MOTION_DOWN_ATTACK || motion == RECOMP_MOTION_THROW;
}

static bool reaction(uint8_t motion)
{
    return motion == RECOMP_MOTION_GUARD_STUN || motion == RECOMP_MOTION_CRITICAL ||
        motion == RECOMP_MOTION_HIT_STUN || motion == RECOMP_MOTION_THROWN_A || motion == RECOMP_MOTION_THROWN_B;
}

/* A stale actionable flag survives until the new reaction's script starts. */
static bool stun_over(const RecompFrameFighter *f)
{
    return f->actionable && !f->new_motion;
}

bool recomp_frame_data_free(const RecompFrameFighter *f)
{
    if (f->motion == RECOMP_MOTION_FREE) return true;
    return (f->motion == RECOMP_MOTION_GUARD_STUN || f->motion == RECOMP_MOTION_HIT_STUN) && stun_over(f);
}

RecompMeterPhase recomp_frame_data_phase(const RecompFrameFighter *f)
{
    switch (f->motion) {
    case RECOMP_MOTION_GUARD_STUN: return stun_over(f) ? RECOMP_METER_IDLE : RECOMP_METER_GUARD_STUN;
    case RECOMP_MOTION_HIT_STUN: return stun_over(f) ? RECOMP_METER_IDLE : RECOMP_METER_HIT_STUN;
    case RECOMP_MOTION_CRITICAL:
    case RECOMP_MOTION_THROWN_A:
    case RECOMP_MOTION_THROWN_B: return RECOMP_METER_HIT_STUN;
    case RECOMP_MOTION_THROW_HOLDER_A:
    case RECOMP_MOTION_THROW_HOLDER_B: return RECOMP_METER_RECOVERY;
    default: break;
    }
    if (!recomp_frame_data_attacking(f->motion)) return RECOMP_METER_IDLE;
    return f->phase == 0u ? RECOMP_METER_STARTUP : f->phase == 1u ? RECOMP_METER_ACTIVE : RECOMP_METER_RECOVERY;
}

void recomp_frame_data_reset(void)
{
    memset(&fd, 0, sizeof fd);
    recomp_frame_meter_reset();
}

/* A move begins: a phased class entered, another move id, or the phase
   running back to startup (the same move again). */
static bool move_started(unsigned side, const RecompFrameFighter *f)
{
    if (!recomp_frame_data_attacking(f->motion)) return false;
    if (!fd.has_prev) return true;
    const RecompFrameFighter *p = &fd.prev[side];
    return !recomp_frame_data_attacking(p->motion) || f->move != p->move || f->phase < p->phase ||
        (f->new_motion && !p->new_motion);
}

static void watch_update(unsigned a, const RecompFrameFighter f[2], const bool started[2])
{
    FrameWatch *w = &fd.watch[a];
    const unsigned d = 1u - a;
    if (!w->active) return;
    if (!w->defender_done) {
        if (recomp_frame_data_free(&f[d]) || recomp_frame_data_attacking(f[d].motion)) {
            w->defender_done = true;
            w->defender_free = fd.clock;
        } else if (!(reaction(f[d].motion) && f[d].move == w->defender_move)) {
            if (f[d].motion == RECOMP_MOTION_CRITICAL) fd.move[a].outcome = RECOMP_FRAME_DATA_CRITICAL;
            w->active = false; /* a new reaction, or one this module does not track */
            return;
        }
    }
    if (!w->attacker_done) {
        if (recomp_frame_data_free(&f[a])) {
            w->attacker_done = true;
            w->attacker_free = fd.clock;
        } else if (started[a] || !(recomp_frame_data_attacking(f[a].motion) ||
                       f[a].motion == RECOMP_MOTION_THROW_HOLDER_A || f[a].motion == RECOMP_MOTION_THROW_HOLDER_B)) {
            w->active = false; /* cancelled into another move, hit, or untracked */
            return;
        }
    } else if (started[a] && !w->defender_done) {
        w->active = false; /* a link while the defender is still stunned */
        return;
    }
    if (w->attacker_done && w->defender_done) {
        fd.move[a].has_advantage = true;
        fd.move[a].advantage = (int)w->defender_free - (int)w->attacker_free;
        w->active = false;
    }
}

static void contact(unsigned a, const RecompFrameFighter f[2])
{
    const unsigned d = 1u - a;
    RecompFrameDataMove *m = &fd.move[a];
    if (!m->valid || !recomp_frame_data_attacking(f[a].motion) || f[a].move != m->move || f[a].phase == 0u) return;
    if (!reaction(f[d].motion)) return;
    if (fd.has_prev && reaction(fd.prev[d].motion) && fd.prev[d].move == f[d].move) return;
    m->outcome = f[d].motion == RECOMP_MOTION_GUARD_STUN ? RECOMP_FRAME_DATA_GUARD
               : f[d].motion == RECOMP_MOTION_CRITICAL ? RECOMP_FRAME_DATA_CRITICAL : RECOMP_FRAME_DATA_HIT;
    m->has_advantage = false;
    FrameWatch *w = &fd.watch[a];
    memset(w, 0, sizeof *w);
    w->active = m->outcome != RECOMP_FRAME_DATA_CRITICAL;
    w->defender_move = f[d].move;
}

void recomp_frame_data_push(const RecompFrameFighter fighters[2])
{
    ++fd.clock;
    const bool started[2] = {move_started(0u, &fighters[0]), move_started(1u, &fighters[1])};
    watch_update(0u, fighters, started);
    watch_update(1u, fighters, started);
    for (unsigned s = 0u; s < 2u; ++s) {
        if (!started[s]) continue;
        const RecompFrameFighter *f = &fighters[s];
        RecompFrameDataMove *m = &fd.move[s];
        memset(m, 0, sizeof *m);
        m->valid = true;
        m->move = f->move;
        m->motion = f->motion;
        m->has_record = f->has_record;
        m->startup = f->record[0];
        m->active = f->record[1];
        m->recovery = f->record[2];
        m->has_priority = f->has_priority;
        m->priority = f->priority;
        fd.watch[s].active = false;
    }
    contact(0u, fighters);
    contact(1u, fighters);
    recomp_frame_meter_push(recomp_frame_data_phase(&fighters[0]), recomp_frame_data_phase(&fighters[1]));
    fd.prev[0] = fighters[0];
    fd.prev[1] = fighters[1];
    fd.has_prev = true;
}

const RecompFrameDataMove *recomp_frame_data_move(unsigned side)
{
    return side < 2u ? &fd.move[side] : NULL;
}

void recomp_frame_data_text(unsigned side, char *text, size_t size)
{
    if (text == NULL || size == 0u) return;
    const RecompFrameDataMove *m = recomp_frame_data_move(side);
    if (m == NULL || !m->valid) {
        snprintf(text, size, "P%u -", side + 1u);
        return;
    }
    char frames[40] = "";
    if (m->has_record)
        snprintf(frames, sizeof frames, " STR %u ACT %u REC %u", m->startup, m->active, m->recovery);
    const char *outcome = m->outcome == RECOMP_FRAME_DATA_HIT ? "  ON HIT"
                        : m->outcome == RECOMP_FRAME_DATA_GUARD ? "  ON GUARD"
                        : m->outcome == RECOMP_FRAME_DATA_CRITICAL ? "  CRITICAL" : "";
    char advantage[16] = "";
    if (m->has_advantage) snprintf(advantage, sizeof advantage, m->advantage > 0 ? " +%d" : " %d", m->advantage);
    snprintf(text, size, "P%u%s%s%s", side + 1u, frames, outcome, advantage);
}

static const char *kind_text(uint8_t motion)
{
    switch (motion) {
    case RECOMP_MOTION_STRIKE_MOVING:
    case RECOMP_MOTION_STRIKE: return "STRIKE";
    case RECOMP_MOTION_HOLD: return "HOLD";
    case RECOMP_MOTION_DOWN_ATTACK: return "DOWN ATTACK";
    case RECOMP_MOTION_THROW: return "THROW";
    default: return "MOVE";
    }
}

void recomp_frame_data_skill_text(unsigned side, char *text, size_t size)
{
    if (text == NULL || size == 0u) return;
    const RecompFrameDataMove *m = recomp_frame_data_move(side);
    if (m == NULL || !m->valid) {
        snprintf(text, size, "P%u -", side + 1u);
        return;
    }
    char priority[12] = "";
    if (m->has_priority) snprintf(priority, sizeof priority, " PRI %u", m->priority);
    snprintf(text, size, "P%u %s 0x%04X%s", side + 1u, kind_text(m->motion), m->move, priority);
}

void recomp_frame_meter_text(char *text, size_t size)
{
    if (text == NULL || size == 0u) return;
    text[0] = '\0';
    RecompFrameMeterSummary s;
    if (!recomp_frame_meter_summary(&s)) return;
    int n = snprintf(text, size, "P%u STARTUP %u", s.attacker + 1u, s.startup);
    if (n < 0 || (size_t)n >= size) return;
    if (s.has_total) {
        const int m = snprintf(text + n, size - (size_t)n, "  TOTAL %u", s.total);
        if (m < 0 || (size_t)(n + m) >= size) return;
        n += m;
    }
    if (s.has_advantage)
        snprintf(text + n, size - (size_t)n, s.advantage > 0 ? "  ADV +%d" : "  ADV %d", s.advantage);
}
