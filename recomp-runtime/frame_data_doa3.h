/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_FRAME_DATA_DOA3_H
#define DOA3_RECOMP_FRAME_DATA_DOA3_H

#include "d3d_presenter.h"
#include "runtime.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The DOA3 binding of Sparring's training readouts (frame_data_doa3.c):
   frame data, the frame meter, hold feedback and skill info, each opt-in
   through RECOMP_FRAME_DATA, RECOMP_FRAME_METER, RECOMP_HOLD_FEEDBACK and
   RECOMP_SKILL_INFO, and off online. USA 3.0 only for now. Call at each boot,
   after recomp_hud_text_install. */
void recomp_frame_data_doa3_install(bool online);
/* program_forwards.c wraps the interaction resolver (0x000B4580) and the
   hold resolver (0x000AD860) with these. */
void recomp_frame_data_resolve(RecompFunction original);
void recomp_hold_feedback_resolver(RecompFunction original);
/* The runner's overlay hook: the meter's bars over a shown frame. */
void recomp_frame_meter_overlay(const RecompD3dPresenterTarget *target);

#ifdef __cplusplus
}
#endif

#endif
