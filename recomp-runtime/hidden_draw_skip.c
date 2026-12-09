/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hidden_draw_skip.h"

#include <stdlib.h>
#include <string.h>

static bool (*hidden_source)(void);
static int enabled = -1; /* -1: not read from the environment yet */
static uint64_t skipped;

void recomp_hidden_draw_skip_set_source(bool (*hidden)(void))
{
    hidden_source = hidden;
}

bool recomp_hidden_draw_skip_enabled(void)
{
    if (enabled < 0) {
        const char *value = getenv("RECOMP_NETPLAY_SKIP_HIDDEN_DRAWS");
        enabled = value == NULL || strcmp(value, "0") != 0;
    }
    return enabled != 0;
}

void recomp_hidden_draw_skip_set_enabled(bool on)
{
    enabled = on ? 1 : 0;
}

uint64_t recomp_hidden_draw_skip_count(void)
{
    return skipped;
}

void recomp_hidden_draw_skip_call(RecompFunction body, uint32_t ret_bytes)
{
    if (hidden_source == NULL || !hidden_source() ||
        !recomp_hidden_draw_skip_enabled()) {
        body();
        return;
    }
    ++skipped;
    recomp_runtime.registers.esp += 4u + ret_bytes;
}
