/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_FRAME_DATA_H
#define DOA3_RECOMP_FRAME_DATA_H

#include "frame_meter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sparring's frame data, measured from each fighter's motion state once a
   game frame (ported from the DOA2U port's frame_data.c). Nothing here reads
   guest memory: frame_data_doa3.c fills a RecompFrameFighter per side and
   pushes it, and tests do the same by hand.

   Motion classes as the fight code tests them (docs/doa3-hud-text.md):
   0 free; 2 and 3 strikes; 5 hold attempt; 14 down attack; 16 throw attempt
   (these five carry the startup/active/recovery phase); 4 and 6 the attacker
   of a connected throw or hold; 7 guard stun; 8 critical stun; 9 hit stun;
   10 and 11 the defender of a connected throw or hold. Any other class is not
   tracked: it reads as idle on the meter and ends a measurement. */
enum {
    RECOMP_MOTION_FREE = 0,
    RECOMP_MOTION_STRIKE_MOVING = 2,
    RECOMP_MOTION_STRIKE = 3,
    RECOMP_MOTION_THROW_HOLDER_A = 4,
    RECOMP_MOTION_HOLD = 5,
    RECOMP_MOTION_THROW_HOLDER_B = 6,
    RECOMP_MOTION_GUARD_STUN = 7,
    RECOMP_MOTION_CRITICAL = 8,
    RECOMP_MOTION_HIT_STUN = 9,
    RECOMP_MOTION_THROWN_A = 10,
    RECOMP_MOTION_THROWN_B = 11,
    RECOMP_MOTION_DOWN_ATTACK = 14,
    RECOMP_MOTION_THROW = 16,
};

/* One side on one game frame. */
typedef struct RecompFrameFighter {
    uint16_t move;          /* fighter + 0x2e */
    uint8_t motion;         /* fighter + 0x33, the class above */
    uint8_t phase;          /* fighter + 0x39: 0 startup, 1 active, 2 recovery */
    bool new_motion;        /* fighter + 0x3c: a move started and its script has not */
    bool actionable;        /* fighter + 0x48: guard or hit stun has ended */
    bool has_record;        /* record holds the move's own frames */
    uint16_t record[3];     /* character data section 0x14: startup, active, recovery */
    bool has_priority;      /* strikes: section 2 + 0x1e of the move's hit slot */
    uint8_t priority;
} RecompFrameFighter;

/* The meter's phase for a fighter: its stun first (guard and hit stun end at
   the actionable flag, so a reaction's visual tail counts as free), then the
   phase of its own move, then busy (4 and 6) or idle. */
RecompMeterPhase recomp_frame_data_phase(const RecompFrameFighter *fighter);
/* Free to act, as the game's own test reads it: class 0, or guard or hit stun
   once actionable. */
bool recomp_frame_data_free(const RecompFrameFighter *fighter);
/* The class carries a phase (2, 3, 5, 14, 16). */
bool recomp_frame_data_attacking(uint8_t motion);

typedef enum RecompFrameDataOutcome {
    RECOMP_FRAME_DATA_NONE = 0,
    RECOMP_FRAME_DATA_HIT,
    RECOMP_FRAME_DATA_GUARD,
    RECOMP_FRAME_DATA_CRITICAL, /* a hit into critical stun: no advantage */
} RecompFrameDataOutcome;

/* A side's last move. The outcome is the defender's reaction to it; the
   advantage is the defender's first free frame less the attacker's, so
   positive favours the attacker. There is none when either side leaves for a
   class this module does not track (a knockdown, a jump), when the attacker
   starts another move before the defender is free (a string or a combo), or
   when the attacker is hit first. */
typedef struct RecompFrameDataMove {
    bool valid;
    uint16_t move;
    uint8_t motion;         /* the class the move started in */
    bool has_record;
    uint16_t startup, active, recovery;
    bool has_priority;
    uint8_t priority;
    RecompFrameDataOutcome outcome;
    bool has_advantage;
    int advantage;
} RecompFrameDataMove;

/* Forgets every move and the meter (leaving Sparring). */
void recomp_frame_data_reset(void);
/* One game frame: both sides. Also pushes the frame meter. */
void recomp_frame_data_push(const RecompFrameFighter fighters[2]);
const RecompFrameDataMove *recomp_frame_data_move(unsigned side);

/* "P1 STR 9 ACT 2 REC 18  ON HIT +3"; "P1 -" before any move. */
void recomp_frame_data_text(unsigned side, char *text, size_t size);
/* "P1 STRIKE 0x0090 PRI 3": the last move's kind, id and strike priority. */
void recomp_frame_data_skill_text(unsigned side, char *text, size_t size);
/* The meter's summary: "P1 STARTUP 9  TOTAL 29  ADV +3"; empty before an
   exchange. */
void recomp_frame_meter_text(char *text, size_t size);

#ifdef __cplusplus
}
#endif

#endif
