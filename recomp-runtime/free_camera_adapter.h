#ifndef DOA3_RECOMP_FREE_CAMERA_ADAPTER_H
#define DOA3_RECOMP_FREE_CAMERA_ADAPTER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The camera build 0x0002A540 (object in ESI), wrapped from
   program_forwards.c: while RECOMP_FREE_CAMERA=1 flies a camera, its eye,
   target and field of view go in before the original build runs. */
void recomp_free_camera_build(void (*original)(void));
/* With RECOMP_FREE_CAMERA=1, hooks the input host (the camera's controls)
   and task switches (the scene freeze); false and nothing hooked otherwise.
   Online (a session, synctest or replay) removes the hooks for that boot. */
bool recomp_free_camera_install(bool online);
/* True while the free camera flies (its panel then has the overlay). */
bool recomp_free_camera_flying(void);
/* The camera can fly this run: enabled, and not online. */
bool recomp_free_camera_available(void);
/* The camera and the scene freeze work now: available, a fight on screen
   (match or post-match, game_state.c) and not the attract demo. Leaving
   it puts the camera, photo mode and a freeze away. */
bool recomp_free_camera_in_fight_mode(void);
/* Photo mode: the camera flies, the scene is frozen and the game's 2D overlay
   and HUD are hidden, with a help strip the saved shot leaves out. F2, or the
   pad's two shoulders together, enters it; F2 or the game's Back leaves it, and
   leaving hands the camera back and thaws the scene. False outside
   recomp_free_camera_in_fight_mode(). */
bool recomp_free_camera_enter_photo(void);
bool recomp_free_camera_photo_active(void);

#ifdef __cplusplus
}
#endif

#endif
