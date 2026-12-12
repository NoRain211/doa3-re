/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_KO_REPLAY_H
#define DOA3_RECOMP_KO_REPLAY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The Dynamic KO replay (opt-in, RECOMP_KO_REPLAY=1), ported
   from DOA2U: in the manner of Tekken Tag Tournament, a few frames after the
   KO hit lands the game stands still and DOA3's own multi-angle replay
   (which it otherwise keeps for a human winner's few special moves) shows the
   hit three times, each from a camera of its own, the last at 85% speed;
   then the fall plays out live and the round moves on without the game's
   usual replay. Offline only.

   Reads RECOMP_KO_REPLAY (1 or dynamic turns it on; anything else keeps the
   game's replay) and returns whether the fiber switch hook should be
   installed: never online, and not on the Europe build (unverified). */
bool recomp_ko_replay_install(bool online);
/* The fiber adapter's switch hook (RECOMP_FIBER_SWITCH_KO_REPLAY). It never
   declines a switch; it may run the replay before the round's task yields. */
bool recomp_ko_replay_switch(uint32_t outgoing_handle, uint32_t target_handle);

/* The replay's timing, in frames of the fight (60 a second). */
typedef struct RecompKoReplayTiming {
    unsigned cut;           /* frames recorded past the KO when the replay starts (16) */
    unsigned before;        /* frames each earlier shot shows before the hit (8) */
    unsigned after;         /* and after it (13) */
    unsigned last_before;   /* frames the last shot shows before the hit (10) */
    unsigned shots;         /* 1 to 3, the last running on to the newest frame (3) */
    float speed;            /* the earlier shots' speed (1.0) */
    float last_speed;       /* the last shot's (0.85) */
} RecompKoReplayTiming;

void recomp_ko_replay_default_timing(RecompKoReplayTiming *timing);

/* The first move of a character's multi-angle list, or -1. */
int recomp_ko_replay_listed_move(uint8_t character);

#ifdef __cplusplus
}
#endif

#endif
