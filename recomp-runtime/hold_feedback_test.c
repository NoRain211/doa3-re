/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hold_feedback.h"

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

#define X 0xffffu

int main(void)
{
    /* Row entries for one attack under high, middle punch, middle kick, low. */
    const uint16_t mid_punch[RECOMP_HOLD_KINDS] = {X, 0x16f, X, X};
    const uint16_t high[RECOMP_HOLD_KINDS] = {0x16b, X, X, X};
    const uint16_t low[RECOMP_HOLD_KINDS] = {X, X, X, 0x173};
    const uint16_t both_mid[RECOMP_HOLD_KINDS] = {X, 0x10, 0x11, X};
    const uint16_t none[RECOMP_HOLD_KINDS] = {X, X, X, X};
    const uint16_t special[RECOMP_HOLD_KINDS] = {X, X, 0xffeb, X};
    expect("middle punch", recomp_hold_feedback_expected(mid_punch) == RECOMP_HOLD_MIDDLE_PUNCH);
    expect("high", recomp_hold_feedback_expected(high) == RECOMP_HOLD_HIGH);
    expect("low", recomp_hold_feedback_expected(low) == RECOMP_HOLD_LOW);
    expect("the first hold that catches", recomp_hold_feedback_expected(both_mid) == RECOMP_HOLD_MIDDLE_PUNCH);
    expect("nothing catches", recomp_hold_feedback_expected(none) == RECOMP_HOLD_NONE &&
        recomp_hold_feedback_expected(NULL) == RECOMP_HOLD_NONE);
    expect("a special result still catches", recomp_hold_feedback_expected(special) == RECOMP_HOLD_MIDDLE_KICK &&
        !recomp_hold_feedback_catches(X) && recomp_hold_feedback_catches(0u));

    const char *lines[2];
    expect("a miss says the hold needed", recomp_hold_feedback_message(false, RECOMP_HOLD_MIDDLE_KICK, 0, lines) &&
        strcmp(lines[0], "HOLD FAILED") == 0 && strcmp(lines[1], "USE MIDDLE KICK") == 0);
    expect("a miss with no hold shows nothing", !recomp_hold_feedback_message(false, RECOMP_HOLD_NONE, 0, lines));
    expect("late hi counter", recomp_hold_feedback_message(true, 0u, 1, lines) &&
        strcmp(lines[0], "HOLD OK") == 0 && strcmp(lines[1], "LATE - HI COUNTER") == 0);
    expect("late counter", recomp_hold_feedback_message(true, 0u, 2, lines) && strcmp(lines[1], "LATE - COUNTER") == 0);
    expect("early", recomp_hold_feedback_message(true, 0u, 3, lines) && strcmp(lines[1], "EARLY HOLD") == 0);
    expect("unknown grade still says ok", recomp_hold_feedback_message(true, 0u, 0, lines) && lines[1] == NULL);
    expect("no lines", !recomp_hold_feedback_message(true, 0u, 1, NULL));

    if (failures != 0) return EXIT_FAILURE;
    puts("hold feedback ok");
    return EXIT_SUCCESS;
}
