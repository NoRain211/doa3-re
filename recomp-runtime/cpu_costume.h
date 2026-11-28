#ifndef DOA3_RECOMP_CPU_COSTUME_H
#define DOA3_RECOMP_CPU_COSTUME_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The CPU opponent's costume pick (Japan 0x00076B30, Europe 0x000769B0),
   wrapped from program_forwards_jp.c and program_forwards_eur.c: with
   RECOMP_RANDOM_CPU_COSTUMES=1 a default pick becomes a random costume from
   those the select screen offers. USA 3.0 has no wrapper yet. */
void recomp_cpu_costume_pick(void (*original)(void));
/* Reads RECOMP_RANDOM_CPU_COSTUMES; online (a session, synctest or replay)
   keeps it off for that boot, as each machine would pick differently. */
void recomp_cpu_costume_install(bool online);

#ifdef __cplusplus
}
#endif

#endif
