/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_CPU_COSTUME_H
#define DOA3_RECOMP_CPU_COSTUME_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The CPU opponent's costume pick (USA 0x00072130, Japan 0x00076B30, Europe
   0x000769B0), wrapped from each build's program_forwards file: with
   RECOMP_CPU_RANDOM_COSTUME=1 a default pick becomes a random costume from
   those the select screen offers. */
void recomp_cpu_costume_pick(void (*original)(void));
/* Reads RECOMP_CPU_RANDOM_COSTUME; online (a session, synctest or replay)
   keeps it off for that boot, as each machine would pick differently. */
void recomp_cpu_costume_install(bool online);

#ifdef __cplusplus
}
#endif

#endif
