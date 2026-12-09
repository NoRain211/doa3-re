/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_FREE_CAMERA_INPUT_H
#define DOA3_RECOMP_FREE_CAMERA_INPUT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Discrete flight speed gears: 0.25x through 16x (default index 2 = 1x). They
   scale the speed the camera started with, under the held boost and slow. */
enum {
    RECOMP_FREE_CAMERA_SPEED_COUNT = 7u,
    RECOMP_FREE_CAMERA_SPEED_DEFAULT = 2u,
};

typedef struct RecompFreeCameraSpeed {
    unsigned step;
    bool up_held, down_held;
} RecompFreeCameraSpeed;

void recomp_free_camera_speed_reset(RecompFreeCameraSpeed *speed);
float recomp_free_camera_speed_multiplier(const RecompFreeCameraSpeed *speed);
/* Steps the gear up or down (clamped) on the rising edge of `up` or `down`.
   Holds are tracked while inactive too, so a key still down when the camera
   is taken does not fire. True when `speed->step` changed. */
bool recomp_free_camera_speed_step(RecompFreeCameraSpeed *speed, bool active, bool up, bool down);

#ifdef __cplusplus
}
#endif

#endif
