/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_INPUT_BINDINGS_H
#define DOA3_RECOMP_INPUT_BINDINGS_H

#include "input_host_win32.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Host pad button sources a binding can take, in private/controller.json
   order. input_host_win32.c's pad_sources maps each to its SDL button or axis
   in this same order. */
enum {
    RECOMP_INPUT_PAD_SOURCE_A, RECOMP_INPUT_PAD_SOURCE_B, RECOMP_INPUT_PAD_SOURCE_X, RECOMP_INPUT_PAD_SOURCE_Y,
    RECOMP_INPUT_PAD_SOURCE_BACK, RECOMP_INPUT_PAD_SOURCE_START, RECOMP_INPUT_PAD_SOURCE_LB, RECOMP_INPUT_PAD_SOURCE_RB,
    RECOMP_INPUT_PAD_SOURCE_LT, RECOMP_INPUT_PAD_SOURCE_RT, RECOMP_INPUT_PAD_SOURCE_LS, RECOMP_INPUT_PAD_SOURCE_RS,
    RECOMP_INPUT_PAD_SOURCE_UP, RECOMP_INPUT_PAD_SOURCE_DOWN, RECOMP_INPUT_PAD_SOURCE_LEFT, RECOMP_INPUT_PAD_SOURCE_RIGHT,
    RECOMP_INPUT_PAD_SOURCE_MISC, RECOMP_INPUT_PAD_SOURCE_P1, RECOMP_INPUT_PAD_SOURCE_P2, RECOMP_INPUT_PAD_SOURCE_P3,
    RECOMP_INPUT_PAD_SOURCE_P4, RECOMP_INPUT_PAD_SOURCE_TOUCHPAD, RECOMP_INPUT_PAD_SOURCE_COUNT
};

typedef enum RecompInputPadFamily {
    RECOMP_INPUT_PAD_FAMILY_XBOX = 0,
    RECOMP_INPUT_PAD_FAMILY_PS3 = 3,
    RECOMP_INPUT_PAD_FAMILY_PS4 = 4,
    RECOMP_INPUT_PAD_FAMILY_PS5 = 5,
} RecompInputPadFamily;

/* What one binding presses: its current source on the keyboard or the pad, and
   the pad button bit (button != 0) or analog slot it sets. */
typedef struct RecompInputBindingEntry {
    int source;
    uint16_t button;
    int analog;
} RecompInputBindingEntry;

/* A consistent copy of every binding's source for the keyboard (pad false) or
   the host pad (pad true), loading the files and RECOMP_KEYMAP on first use. */
void recomp_input_bindings_snapshot(bool pad, RecompInputBindingEntry entries[RECOMP_INPUT_BIND_COUNT]);

/* A pad source's name as the family's own pad prints it (PlayStation names its
   face, shoulder, trigger, stick and start/back buttons); a key's name when
   pad is false. NULL when the source cannot be bound. */
const char *recomp_input_bindings_source_label(RecompInputPadFamily family, bool pad, int source);

/* The public names, sources, bind and load calls are declared in
   input_host_win32.h and defined in input_bindings.c. */

#ifdef __cplusplus
}
#endif

#endif
