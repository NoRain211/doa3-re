#include "free_camera_photo.h"

#include <stddef.h>
#include <string.h>

void recomp_free_camera_photo_reset(RecompFreeCameraPhoto *photo)
{
    if (photo != NULL) {
        memset(photo, 0, sizeof *photo);
    }
}

RecompFreeCameraPhotoAction recomp_free_camera_photo_sample(RecompFreeCameraPhoto *photo,
    bool key, bool shoulders, bool back)
{
    if (photo == NULL) return RECOMP_FREE_CAMERA_PHOTO_NONE;
    const bool key_pressed = key && !photo->key_held;
    const bool shoulders_pressed = shoulders && !photo->shoulders_held;
    const bool back_pressed = back && !photo->back_held;
    photo->key_held = key;
    photo->shoulders_held = shoulders;
    photo->back_held = back;
    if (!back) photo->pad_held = false;
    if (photo->active) {
        if (!key_pressed && !back_pressed) return RECOMP_FREE_CAMERA_PHOTO_NONE;
        photo->leave = true;
        return RECOMP_FREE_CAMERA_PHOTO_LEAVE;
    }
    return key_pressed || shoulders_pressed ? RECOMP_FREE_CAMERA_PHOTO_ENTER : RECOMP_FREE_CAMERA_PHOTO_NONE;
}

void recomp_free_camera_photo_set(RecompFreeCameraPhoto *photo, bool active)
{
    if (photo == NULL) return;
    if (photo->active && !active && photo->back_held) photo->pad_held = true;
    photo->active = active;
    photo->leave = false;
}

bool recomp_free_camera_photo_request_leave(RecompFreeCameraPhoto *photo)
{
    if (photo == NULL || !photo->active) return false;
    photo->leave = true;
    return true;
}

bool recomp_free_camera_photo_take_leave(RecompFreeCameraPhoto *photo)
{
    if (photo == NULL || !photo->leave) return false;
    photo->leave = false;
    photo->active = false;
    photo->pad_held = photo->back_held;
    return true;
}

bool recomp_free_camera_photo_allows_scene(const RecompFreeCameraPhoto *photo)
{
    return photo == NULL || !photo->active;
}

bool recomp_free_camera_photo_holds_pad(const RecompFreeCameraPhoto *photo)
{
    return photo != NULL && photo->pad_held;
}
