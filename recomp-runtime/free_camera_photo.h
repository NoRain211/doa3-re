#ifndef DOA3_RECOMP_FREE_CAMERA_PHOTO_H
#define DOA3_RECOMP_FREE_CAMERA_PHOTO_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Photo mode: the camera taken, the scene frozen, the game's 2D overlay and
   HUD hidden, and a help strip the saved shot leaves out. F2, or the pad's two
   shoulders together, enters it; F2 or the pad's Back leaves it. The runtime's
   free_camera_adapter.c takes the camera and freezes the scene; this holds the
   state behind the controls, so it can be tested without the guest. */
typedef struct RecompFreeCameraPhoto {
    bool active;          /* photo mode is on */
    bool leave;           /* a leave is asked for; the camera build applies it */
    bool pad_held;        /* a pad that left photo mode still has Back down */
    bool key_held;        /* F2, last sample */
    bool shoulders_held;  /* the pad's two shoulders, last sample */
    bool back_held;       /* the pad's Back, last sample */
} RecompFreeCameraPhoto;

/* What one input sample asked photo mode to do. */
typedef enum RecompFreeCameraPhotoAction {
    RECOMP_FREE_CAMERA_PHOTO_NONE,
    /* Take photo mode: the caller takes the camera, freezes the scene and
       hides the overlay, then says so with recomp_free_camera_photo_set(). */
    RECOMP_FREE_CAMERA_PHOTO_ENTER,
    /* A leave is pending; the camera build applies it. */
    RECOMP_FREE_CAMERA_PHOTO_LEAVE,
} RecompFreeCameraPhotoAction;

void recomp_free_camera_photo_reset(RecompFreeCameraPhoto *photo);

/* One input sample: outside photo mode F2 or the pad's two shoulders enter it,
   and inside it F2 or the pad's Back ask to leave. */
RecompFreeCameraPhotoAction recomp_free_camera_photo_sample(RecompFreeCameraPhoto *photo,
    bool key, bool shoulders, bool back);

/* Photo mode came (entering) or went (set_active(false)); a pending leave is
   dropped. The held states stay, so a control still down does not fire again,
   and leaving while Back is down keeps the pad from the game until release. */
void recomp_free_camera_photo_set(RecompFreeCameraPhoto *photo, bool active);

/* Asks to leave at the next camera build. False when photo mode is not on. */
bool recomp_free_camera_photo_request_leave(RecompFreeCameraPhoto *photo);

/* The leave asked for, once: photo mode is then off, and the caller hands the
   camera back and thaws the scene. */
bool recomp_free_camera_photo_take_leave(RecompFreeCameraPhoto *photo);

/* False while photo mode is on: the freeze and overlay toggles, a frame step
   and the swimsuit browse must then leave the scene and the HUD as they are. */
bool recomp_free_camera_photo_allows_scene(const RecompFreeCameraPhoto *photo);

/* True while a pad that left photo mode still holds its Back down: the game
   must not act on it (it resets training and skips cutscenes). */
bool recomp_free_camera_photo_holds_pad(const RecompFreeCameraPhoto *photo);

#ifdef __cplusplus
}
#endif

#endif
