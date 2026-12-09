/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "free_camera_input.h"

static const float SPEED_STEPS[RECOMP_FREE_CAMERA_SPEED_COUNT] = {
    0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f
};

void recomp_free_camera_speed_reset(RecompFreeCameraSpeed *speed)
{
    speed->step = RECOMP_FREE_CAMERA_SPEED_DEFAULT;
    speed->up_held = speed->down_held = false;
}

float recomp_free_camera_speed_multiplier(const RecompFreeCameraSpeed *speed)
{
    const unsigned i = speed->step < RECOMP_FREE_CAMERA_SPEED_COUNT
        ? speed->step : RECOMP_FREE_CAMERA_SPEED_DEFAULT;
    return SPEED_STEPS[i];
}

bool recomp_free_camera_speed_step(RecompFreeCameraSpeed *speed, bool active, bool up, bool down)
{
    const bool up_press = up && !speed->up_held;
    const bool down_press = down && !speed->down_held;
    speed->up_held = up;
    speed->down_held = down;
    if (!active) return false;

    const unsigned before = speed->step;
    if (up_press && speed->step + 1u < RECOMP_FREE_CAMERA_SPEED_COUNT) ++speed->step;
    if (down_press && speed->step > 0u) --speed->step;
    return speed->step != before;
}
