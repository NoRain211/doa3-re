/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hold_feedback.h"

#include <stddef.h>

bool recomp_hold_feedback_catches(uint16_t entry)
{
    return entry != 0xffffu;
}

unsigned recomp_hold_feedback_expected(const uint16_t entries[RECOMP_HOLD_KINDS])
{
    if (entries == NULL) return RECOMP_HOLD_NONE;
    for (unsigned kind = 0u; kind < RECOMP_HOLD_KINDS; ++kind)
        if (recomp_hold_feedback_catches(entries[kind])) return kind + 1u;
    return RECOMP_HOLD_NONE;
}

static const char *expected_text(unsigned expected)
{
    switch (expected) {
    case RECOMP_HOLD_HIGH: return "USE HIGH";
    case RECOMP_HOLD_MIDDLE_PUNCH: return "USE MIDDLE PUNCH";
    case RECOMP_HOLD_MIDDLE_KICK: return "USE MIDDLE KICK";
    case RECOMP_HOLD_LOW: return "USE LOW";
    default: return NULL;
    }
}

bool recomp_hold_feedback_message(bool caught, unsigned expected, int grade, const char *lines[2])
{
    if (lines == NULL) return false;
    if (caught) {
        lines[0] = "HOLD OK";
        switch (grade) {
        case 1: lines[1] = "LATE - HI COUNTER"; break;
        case 2: lines[1] = "LATE - COUNTER"; break;
        case 3: lines[1] = "EARLY HOLD"; break;
        default: lines[1] = NULL; break;
        }
        return true;
    }
    const char *text = expected_text(expected);
    if (text == NULL) return false;
    lines[0] = "HOLD FAILED";
    lines[1] = text;
    return true;
}
