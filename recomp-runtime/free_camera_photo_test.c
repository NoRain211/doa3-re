#include "free_camera_photo.h"

#include <stdio.h>

static int failures;

static void check(bool condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "free camera photo test failed: %s\n", what);
        ++failures;
    }
}

/* capture() of each scene control runs under this gate: photo mode must leave
   the frozen scene and the hidden HUD as they are. */
static void scene_controls(RecompFreeCameraPhoto *photo, bool *frozen, bool *hidden,
    unsigned *steps, int *suits)
{
    if (!recomp_free_camera_photo_allows_scene(photo)) return;
    *frozen = !*frozen;
    *hidden = !*hidden;
    ++*steps;
    ++*suits;
}

int main(void)
{
    RecompFreeCameraPhoto photo;
    bool frozen = false, hidden = false;
    unsigned steps = 0;
    int suits = 0;

    recomp_free_camera_photo_reset(&photo);
    check(!photo.active && !photo.leave, "photo mode starts off");
    check(recomp_free_camera_photo_allows_scene(&photo), "the scene controls work without photo mode");

    /* F2 enters; entering freezes the scene and hides the overlay. */
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "F2 enters photo mode");
    recomp_free_camera_photo_set(&photo, true); /* what enter_photo() does */
    frozen = hidden = true;
    check(photo.active, "photo mode is on");
    scene_controls(&photo, &frozen, &hidden, &steps, &suits);
    check(frozen && hidden && steps == 0 && suits == 0,
        "photo mode holds the frozen scene and the hidden HUD");
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "a held F2 does not enter again");

    /* F2 again asks to leave, and the camera build puts it into effect. */
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "letting F2 go does nothing");
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_LEAVE,
        "F2 again asks to leave");
    check(photo.active && photo.leave, "the leave waits for the camera build");
    frozen = hidden = true;
    steps = 0;
    suits = 0;
    scene_controls(&photo, &frozen, &hidden, &steps, &suits);
    check(frozen && hidden && steps == 0 && suits == 0, "a pending leave still holds the scene");
    check(recomp_free_camera_photo_take_leave(&photo), "the camera build takes the leave");
    check(!photo.active && !photo.leave, "photo mode is off once it is taken");
    check(!recomp_free_camera_photo_take_leave(&photo), "the leave is taken once");
    check(recomp_free_camera_photo_allows_scene(&photo), "the scene controls work again");
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "the F2 still held after leaving does not enter again");
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "letting F2 go after leaving does nothing");

    /* The pad's two shoulders enter, and its Back leaves. */
    check(recomp_free_camera_photo_sample(&photo, false, true, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "the pad's shoulders enter photo mode");
    recomp_free_camera_photo_set(&photo, true);
    check(recomp_free_camera_photo_sample(&photo, false, true, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "the shoulders held do not enter again");
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "the shoulders let go do nothing");
    check(recomp_free_camera_photo_sample(&photo, false, false, true) == RECOMP_FREE_CAMERA_PHOTO_LEAVE,
        "the pad's Back asks to leave");
    check(recomp_free_camera_photo_take_leave(&photo), "the camera build takes a pad leave");
    check(recomp_free_camera_photo_holds_pad(&photo), "the Back that left photo mode stays from the game");
    check(recomp_free_camera_photo_sample(&photo, false, false, true) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "a held Back does not ask again");
    check(!photo.leave, "no leave is pending after a held Back");
    check(recomp_free_camera_photo_holds_pad(&photo), "a held Back still stays from the game");
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "Back let go does nothing");
    check(!recomp_free_camera_photo_holds_pad(&photo), "letting Back go gives the game its pad back");

    /* set_active(false) puts photo mode away, a pending leave included. */
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "F2 enters photo mode again");
    recomp_free_camera_photo_set(&photo, true);
    check(recomp_free_camera_photo_request_leave(&photo), "a leave can be asked for");
    check(photo.leave, "the leave is pending");
    recomp_free_camera_photo_set(&photo, false); /* set_active(false) */
    check(!photo.active && !photo.leave, "set_active(false) clears photo mode and its leave");
    check(recomp_free_camera_photo_allows_scene(&photo), "the scene controls work after it");
    check(!recomp_free_camera_photo_request_leave(&photo), "a leave is refused when photo mode is off");

    /* Turning photo mode off outside take_leave (e.g. F1/R3) while Back is down
       still keeps Back from reaching the game until it is let go. */
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "letting F2 go before re-entering does nothing");
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "F2 enters photo mode before teardown with Back held");
    recomp_free_camera_photo_set(&photo, true);
    check(recomp_free_camera_photo_sample(&photo, false, false, true) == RECOMP_FREE_CAMERA_PHOTO_LEAVE,
        "Back is down during photo mode");
    recomp_free_camera_photo_set(&photo, false); /* set_active(false) before take_leave */
    check(recomp_free_camera_photo_holds_pad(&photo), "teardown while Back is down keeps the pad from the game");
    check(recomp_free_camera_photo_sample(&photo, false, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "letting Back go after teardown does nothing");
    check(!recomp_free_camera_photo_holds_pad(&photo), "letting Back go after teardown releases the pad");

    /* Outside a fight recomp_free_camera_enter_photo() declines an enter: photo
       mode stays off, and F2 held into a fight does not take it. */
    recomp_free_camera_photo_reset(&photo);
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "F2 on a menu asks to enter");
    check(!photo.active && recomp_free_camera_photo_allows_scene(&photo), "a declined enter leaves photo mode off");
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "F2 held into a fight does not enter");
    check(recomp_free_camera_photo_sample(&photo, false, true, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER &&
        recomp_free_camera_photo_sample(&photo, false, true, false) == RECOMP_FREE_CAMERA_PHOTO_NONE,
        "the shoulders held after a declined enter do not repeat it");

    /* The game leaving the fight mid photo mode: set_active(false) puts it away
       with a leave pending and Back up, and the next fight starts clean. */
    check(recomp_free_camera_photo_sample(&photo, true, false, false) == RECOMP_FREE_CAMERA_PHOTO_ENTER,
        "F2 enters in a fight");
    recomp_free_camera_photo_set(&photo, true);
    check(recomp_free_camera_photo_request_leave(&photo), "a leave is pending when the fight ends");
    recomp_free_camera_photo_set(&photo, false); /* leave_outside_fight() */
    check(!photo.active && !photo.leave && !recomp_free_camera_photo_take_leave(&photo),
        "leaving the fight drops photo mode and its pending leave");
    check(!recomp_free_camera_photo_holds_pad(&photo), "with Back up the menus get the pad");

    if (failures == 0) printf("free camera photo test passed\n");
    return failures == 0 ? 0 : 1;
}
