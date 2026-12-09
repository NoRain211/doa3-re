/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_HOLD_FEEDBACK_H
#define DOA3_RECOMP_HOLD_FEEDBACK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Hold feedback in Sparring (ported from the DOA2U port's hold_feedback.c):
   after P1 tries a hold against an active attack, says whether it caught it
   and, on a miss, which hold the attack needed. Game-independent: the binding
   (frame_data_doa3.c) reads the holder's catch rows and hands them over.

   The game decides a catch by the holder's catch row for the hold motion:
   one u16 per attack category, 0xFFFF meaning no catch. So the hold an attack
   needs comes from the holder's own rows, in the order of the game's four
   holds (Sparring's own COM action list names them). */
enum {
    RECOMP_HOLD_NONE = 0,
    RECOMP_HOLD_HIGH,           /* motion 0x72 */
    RECOMP_HOLD_MIDDLE_PUNCH,   /* motion 0x74 */
    RECOMP_HOLD_MIDDLE_KICK,    /* motion 0x75 */
    RECOMP_HOLD_LOW,            /* motion 0x76 */
    RECOMP_HOLD_KINDS = 4,
};

/* The row entry of a catch: anything but 0xFFFF. */
bool recomp_hold_feedback_catches(uint16_t entry);
/* entries[i]: the holder's row entry for the attack's category under hold
   kind i + 1. The first kind that catches, or RECOMP_HOLD_NONE. */
unsigned recomp_hold_feedback_expected(const uint16_t entries[RECOMP_HOLD_KINDS]);
/* The two lines of an outcome, or false when it shows nothing. grade is the
   game's hold timing grade: 1 late (x1.5 damage), 2 (x1.25), 3 early (x1). */
bool recomp_hold_feedback_message(bool caught, unsigned expected, int grade, const char *lines[2]);

#ifdef __cplusplus
}
#endif

#endif
