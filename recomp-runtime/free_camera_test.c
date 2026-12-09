#include "free_camera.h"
#include "free_camera_input.h"
#include "game_state.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures;

/* Guest memory for game_state.c, at the USA build's addresses. */
enum { GAME_STATE = 0x00480b70u, ATTRACT_DEMO = 0x0048e648u, GUEST_SIZE = 0x00500000u };
static uint8_t guest[GUEST_SIZE];
uint8_t *recomp_memory(uint32_t address, size_t width)
{
    return address + width <= GUEST_SIZE ? guest + address : NULL;
}

static void check(bool condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "free camera test failed: %s\n", what);
        ++failures;
    }
}

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

int main(void)
{
    RecompFreeCamera camera;
    RecompFreeCameraControls controls;
    float target[3];

    const float eye[3] = {1.0f, 2.0f, 3.0f};
    const float ahead[3] = {1.0f, 2.0f, 13.0f};
    check(recomp_free_camera_begin(&camera, eye, ahead, 0.8f), "begin from a level view");
    check(near(camera.heading, 0.0f) && near(camera.pitch, 0.0f), "level view down +Z");
    check(near(camera.roll, 0.0f), "begin is level in roll");
    check(near(camera.focus, 10.0f) && near(camera.speed, 5.0f), "focus and speed from the gap");
    recomp_free_camera_target(&camera, target);
    check(near(target[0], 1.0f) && near(target[1], 2.0f) && near(target[2], 13.0f),
        "target reproduces the game's target");

    memset(&controls, 0, sizeof controls);
    controls.move[2] = 1.0f;
    recomp_free_camera_step(&camera, &controls, 1.0f);
    check(near(camera.position[2], 8.0f), "forward moves speed units a second");

    memset(&controls, 0, sizeof controls);
    controls.move[0] = 1.0f;
    controls.fast = true;
    recomp_free_camera_step(&camera, &controls, 0.5f);
    check(near(camera.position[0], -9.0f), "right strafes along -X at a zero heading, fast x4");

    memset(&controls, 0, sizeof controls);
    controls.look[0] = 1.0f;
    recomp_free_camera_step(&camera, &controls, 0.1f);
    check(camera.heading < 0.0f, "looking right turns the heading negative");
    recomp_free_camera_target(&camera, target);
    check(target[0] < camera.position[0], "looking right turns toward -X, the right-hand side");

    memset(&controls, 0, sizeof controls);
    float heading = camera.heading;
    controls.turn[0] = 0.25f;
    recomp_free_camera_step(&camera, &controls, 0.1f);
    check(near(camera.heading, heading - 0.25f), "a turn applies its radians at once");
    controls.turn[0] = NAN;
    recomp_free_camera_step(&camera, &controls, 0.1f);
    check(near(camera.heading, heading - 0.25f), "a non-finite turn is ignored");

    memset(&controls, 0, sizeof controls);
    controls.look[1] = 1.0f;
    for (int i = 0; i < 200; ++i) recomp_free_camera_step(&camera, &controls, 0.1f);
    check(camera.pitch < 1.5708f && camera.pitch > 1.5f, "pitch stops short of straight up");

    memset(&controls, 0, sizeof controls);
    controls.zoom = 1.0f;
    float before = camera.fov;
    recomp_free_camera_step(&camera, &controls, 0.5f);
    check(camera.fov < before, "zooming in narrows the field of view");

    memset(&controls, 0, sizeof controls);
    controls.roll = 1.0f;
    float level_heading = camera.heading;
    float level_pitch = camera.pitch;
    float level_x = camera.position[0];
    float level_y = camera.position[1];
    float level_z = camera.position[2];
    recomp_free_camera_step(&camera, &controls, 0.5f);
    check(near(camera.roll, 0.6f), "a full roll axis turns 1.2 radians a second");
    check(near(camera.position[0], level_x) && near(camera.position[1], level_y) &&
        near(camera.position[2], level_z) && near(camera.heading, level_heading) &&
        near(camera.pitch, level_pitch),
        "rolling moves nothing and leaves the view level");
    for (int i = 0; i < 200; ++i) recomp_free_camera_step(&camera, &controls, 0.1f);
    check(fabsf(camera.roll) <= 3.1416f, "a long roll wraps into half a turn");

    const float origin[3] = {0.0f, 0.0f, 0.0f};
    const float to_left[3] = {5.0f, 0.0f, 0.0f};
    check(recomp_free_camera_begin(&camera, origin, ahead, 0.8f), "begin at the origin");
    check(near(camera.roll, 0.0f), "begin clears a rolled camera");
    check(recomp_free_camera_look_at(&camera, to_left), "look at a point");
    recomp_free_camera_target(&camera, target);
    check(near(camera.position[0], 0.0f) && target[0] > 9.9f && fabsf(target[2]) < 1e-3f,
        "looking at a point keeps the position and faces it");
    check(!recomp_free_camera_look_at(&camera, origin), "looking at the camera's own position is refused");

    const float far_point[3] = {0.0f, 0.0f, 20.0f};
    check(recomp_free_camera_begin(&camera, origin, ahead, 0.2f), "begin for framing");
    check(recomp_free_camera_frame(&camera, far_point, 2.5f, 0.8f), "frame a far point");
    check(near(camera.position[2], 17.5f) && near(camera.fov, 0.8f) && near(camera.focus, 2.5f),
        "framing moves to the distance along the line of sight");

    RecompFreeCamera untouched = camera;
    check(!recomp_free_camera_begin(&camera, eye, eye, 0.8f), "eye on target is refused");
    check(memcmp(&untouched, &camera, sizeof camera) == 0, "a refused begin leaves the camera");
    const float nan_target[3] = {NAN, 0.0f, 0.0f};
    check(!recomp_free_camera_begin(&camera, eye, nan_target, 0.8f), "a non-finite target is refused");

    const float above[3] = {1.0f, 12.0f, 3.0f};
    check(recomp_free_camera_begin(&camera, eye, above, 0.8f), "begin looking straight up");
    check(camera.pitch < 1.5708f, "a vertical view is clamped below straight up");

    /* The free camera's fight gate: a fight on screen (match 1, post-match 3)
       and not the attract demo. */
    static const struct { uint8_t state, attract; bool fight, demo; } gates[] = {
        {0, 0, false, false}, /* front end menus */
        {1, 0, true, false},  /* a fight, intro to KO */
        {2, 0, false, false}, /* title */
        {3, 0, true, false},  /* post-match, to the winner's pose */
        {4, 0, false, false}, /* results screen */
        {1, 1, true, true},   /* the attract loop's demo fight */
        {2, 1, false, true},  /* back on the title after a demo */
    };
    for (size_t i = 0; i < sizeof gates / sizeof gates[0]; ++i) {
        guest[GAME_STATE] = gates[i].state;
        guest[ATTRACT_DEMO] = gates[i].attract;
        const bool in_fight = recomp_game_fight_shown() && !recomp_game_attract_demo();
        check(recomp_game_fight_shown() == gates[i].fight, "fight shown follows the game state");
        check(recomp_game_attract_demo() == gates[i].demo, "attract demo follows its flag");
        check(in_fight == (gates[i].fight && !gates[i].demo), "only a player's fight lets the camera fly");
    }

    /* The near plane: the game's is kept once and written back once. */
    RecompFreeCameraNearPlane near_plane = {0};
    float game_near = -1.0f;
    check(!recomp_free_camera_near_plane_release(&near_plane, &game_near) && game_near == -1.0f,
        "nothing to write back before the camera flies");
    check(recomp_free_camera_near_plane_tighten(&near_plane, 0.3f) == RECOMP_FREE_CAMERA_NEAR_PLANE,
        "flying tightens the near plane");
    check(recomp_free_camera_near_plane_tighten(&near_plane, RECOMP_FREE_CAMERA_NEAR_PLANE) ==
        RECOMP_FREE_CAMERA_NEAR_PLANE, "later builds keep it tight");
    check(recomp_free_camera_near_plane_tighten(&near_plane, 0.3f) == RECOMP_FREE_CAMERA_NEAR_PLANE,
        "a camera setup putting 0.3 back is tightened again");
    check(recomp_free_camera_near_plane_release(&near_plane, &game_near) && game_near == 0.3f,
        "putting the camera away writes the game's plane back");
    check(!recomp_free_camera_near_plane_release(&near_plane, &game_near), "and only once");
    check(recomp_free_camera_near_plane_tighten(&near_plane, 0.5f) == RECOMP_FREE_CAMERA_NEAR_PLANE &&
        recomp_free_camera_near_plane_release(&near_plane, &game_near) && game_near == 0.5f,
        "the next flight keeps the plane the game has then");

    if (failures == 0) printf("free camera test passed\n");
    return failures == 0 ? 0 : 1;
}
