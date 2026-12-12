#include "input_bindings.h"
#include "input_host_win32.h"
#include "input_pulse_source.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

static uint32_t rumbled[2];

static bool SDLCALL record_rumble(void *userdata, Uint16 low, Uint16 high)
{
    rumbled[(uintptr_t)userdata] = (uint32_t)low << 16 | high;
    return true;
}

/* A combo held with the left stick's click, as the swimsuit switch uses. */
static uint16_t combo_seen;

static bool combo_on_left_thumb(uint32_t port, const RecompInputGamepad *gamepad)
{
    (void)port;
    combo_seen = gamepad->buttons;
    return (gamepad->buttons & 0x0040u) != 0;
}

static uint16_t captured_clicks;

/* A capture hook that takes the pad, as the free camera does while it flies. */
static void capture_all(uint32_t port, RecompInputGamepad *gamepad, uint16_t stick_clicks)
{
    (void)port;
    captured_clicks = stick_clicks;
    memset(gamepad, 0, sizeof *gamepad);
}

static SDL_Joystick *attach(uintptr_t index, SDL_JoystickID *id)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = index == 0u ? "First  Pad" : "Second Pad";
    desc.userdata = (void *)index;
    desc.Rumble = record_rumble;
    *id = SDL_AttachVirtualJoystick(&desc);
    return *id != 0 ? SDL_OpenJoystick(*id) : NULL;
}

/* CMake runs this with RECOMP_KEYMAP=a=20,bogus,start=74,x=53,ltrig=31 and
   RECOMP_TEST_FOCUSED=1: Space is A, F5 is Start, S is X and 1 is the left
   trigger. The keys those had press nothing, and Y, which had S, has no key.
   "bogus" has no key and is skipped without losing the entries after it. */
static int keymap(void)
{
    RecompInputGamepad pad, keys;
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, true);
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, true);
    recomp_input_host_test_key(0x53u, SDL_SCANCODE_S, true);
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u && (pad.buttons & 0x0010u) == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0x20u && pad.analog_buttons[RECOMP_INPUT_ANALOG_Y] == 0u);
    recomp_input_host_test_key(0x20u, SDL_SCANCODE_SPACE, true);
    recomp_input_host_test_key(0x74u, SDL_SCANCODE_F5, true);
    recomp_input_host_test_key(0x31u, SDL_SCANCODE_1, true);
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u && (pad.buttons & 0x0010u) != 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0xffu);
    /* What the free camera leaves out while it flies. */
    recomp_input_host_keyboard_buttons(&keys);
    CHECK(keys.buttons == 0x0010u && keys.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u);
    CHECK(keys.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0x20u && keys.analog_buttons[RECOMP_INPUT_ANALOG_Y] == 0u);
    CHECK(keys.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0u && keys.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0xffu);
    /* What a netplay text field leaves out: Space, S and 1 type, F5 does not. */
    recomp_input_host_typing_buttons(&keys);
    CHECK(keys.buttons == 0u && keys.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u);
    CHECK(keys.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0x20u && keys.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0xffu);
    /* Binding query, lookup and rebind with conflict swap. */
    CHECK(strcmp(recomp_input_host_binding_name(RECOMP_INPUT_BIND_A), "a") == 0);
    CHECK(strcmp(recomp_input_host_binding_name(RECOMP_INPUT_BIND_L3), "l3") == 0);
    CHECK(recomp_input_host_binding_name(RECOMP_INPUT_BIND_COUNT) == NULL);
    CHECK(recomp_input_host_source(false, "space") == 0x20);
    CHECK(strcmp(recomp_input_host_source_name(false, 0x20), "Space") == 0);
    /* A PlayStation pad names the same sources its own way. */
    CHECK(strcmp(recomp_input_bindings_source_label(RECOMP_INPUT_PAD_FAMILY_PS5, true, RECOMP_INPUT_PAD_SOURCE_A), "Cross") == 0);
    CHECK(strcmp(recomp_input_bindings_source_label(RECOMP_INPUT_PAD_FAMILY_PS4, true, RECOMP_INPUT_PAD_SOURCE_BACK), "Share") == 0);
    CHECK(strcmp(recomp_input_bindings_source_label(RECOMP_INPUT_PAD_FAMILY_PS3, true, RECOMP_INPUT_PAD_SOURCE_START), "Start") == 0);
    CHECK(strcmp(recomp_input_bindings_source_label(RECOMP_INPUT_PAD_FAMILY_XBOX, true, RECOMP_INPUT_PAD_SOURCE_A), "A") == 0);
    CHECK(strcmp(recomp_input_bindings_source_label(RECOMP_INPUT_PAD_FAMILY_PS5, false, 0x20), "Space") == 0);
    CHECK(recomp_input_host_source(false, "F11") == -1);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_A, false) == 0x20);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_Y, false) == -1);
    /* Rebinding A to B's key ('X') swaps B to A's old key (Space). */
    recomp_input_host_bind(RECOMP_INPUT_BIND_A, false, 'X');
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_A, false) == 'X');
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_B, false) == 0x20);
    /* Keyboard player port assignment: moving the keyboard to P2 drives port 1
       and leaves port 0 disconnected when no physical pad is on port 0. */
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, false);
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, false);
    recomp_input_host_test_key(0x53u, SDL_SCANCODE_S, false);
    recomp_input_host_test_key(0x20u, SDL_SCANCODE_SPACE, false);
    recomp_input_host_test_key(0x74u, SDL_SCANCODE_F5, false);
    recomp_input_host_test_key(0x31u, SDL_SCANCODE_1, false);
    recomp_input_host_bind(RECOMP_INPUT_BIND_A, false, -1);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_A, false) == 'Z');
    recomp_input_host_set_keyboard_port(1u);
    CHECK(recomp_input_host_keyboard_port() == 1u);
    recomp_input_host_set_keyboard_port(99u);
    CHECK(recomp_input_host_keyboard_port() == 1u);
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, true);
    /* Port 0 still answers, neutral, with no pad on it. */
    CHECK(recomp_input_host_sample(0u, &pad) && pad.buttons == 0u &&
          pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(recomp_input_host_sample(1u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u);
    CHECK(recomp_input_host_prompt_mode() == RECOMP_INPUT_PROMPT_KEYBOARD);
    /* Polling the keyboard's port first must not lag a key's release. */
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, false);
    CHECK(recomp_input_host_sample(1u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(recomp_input_host_sample(0u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, true);
    CHECK(recomp_input_host_sample(1u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u);
    CHECK(recomp_input_host_sample(0u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, false);
    recomp_input_host_set_keyboard_port(0u);
    CHECK(recomp_input_host_sample(0u, &pad) &&
          recomp_input_host_sample(1u, &pad) == recomp_input_host_pad_connected(1u));
    puts("input host keymap: ok");
    return 0;
}

/* CMake runs this with the default keymap and RECOMP_TEST_FOCUSED=1: Enter
   is Start, but not while it is the Enter of Alt+Enter. */
static int alt_enter(void)
{
    RecompInputGamepad pad;
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, true);
    CHECK(recomp_input_host_sample(0u, &pad) && (pad.buttons & 0x0010u) != 0u);
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, false);
    recomp_input_host_test_key(0x12u, SDL_SCANCODE_LALT, true);
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, true);
    CHECK(recomp_input_host_sample(0u, &pad) && (pad.buttons & 0x0010u) == 0u);
    recomp_input_host_test_key(0x12u, SDL_SCANCODE_LALT, false);
    CHECK(recomp_input_host_sample(0u, &pad) && (pad.buttons & 0x0010u) == 0u); /* until Enter is let go */
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, false);
    CHECK(recomp_input_host_sample(0u, &pad) && (pad.buttons & 0x0010u) == 0u);
    recomp_input_host_test_key(0x0du, SDL_SCANCODE_RETURN, true);
    CHECK(recomp_input_host_sample(0u, &pad) && (pad.buttons & 0x0010u) != 0u);
    puts("input host alt-enter: ok");
    return 0;
}

/* CMake runs this with the default keymap and RECOMP_TEST_FOCUSED=1: Tab is
   L3, so the keyboard alone opens the swimsuit menu, and while the menu is
   open the game gets none of the keys' buttons either. */
static int keyboard_menu(void)
{
    RecompInputGamepad pad;
    recomp_input_host_set_combo_hook(combo_on_left_thumb);
    recomp_input_host_test_key(0x09u, SDL_SCANCODE_TAB, true);
    recomp_input_host_test_key(0x5au, SDL_SCANCODE_Z, true);
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK((combo_seen & 0x0040u) != 0u && (pad.buttons & 0x0040u) == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    /* The keys' own L3, so the free camera can tell it from a pad's. */
    RecompInputGamepad keys;
    recomp_input_host_keyboard_buttons(&keys);
    CHECK((keys.buttons & 0x0040u) != 0u);
    recomp_input_host_test_key(0x09u, SDL_SCANCODE_TAB, false);
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK((combo_seen & 0x0040u) == 0u && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u);
    recomp_input_host_set_combo_hook(NULL);
    puts("input host keyboard menu: ok");
    return 0;
}

/* CMake runs this with RECOMP_KEYBOARD_PORT=2 and RECOMP_TEST_FOCUSED=1:
   verifies JSON file loading (including unbound "" and conflict clearing)
   and startup keyboard port selection from the environment. */
static int keyboard_json(void)
{
    CHECK(recomp_input_host_keyboard_port() == 2u);
    const char *path = "recomp_input_host_keyboard_test.json";
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    fputs("{\n  \"a\": \"Space\",\n  \"b\": \"\",\n  \"x\": \"S\",\n  \"l3\": \"T\",\n  \"unknown\": \"Z\"\n}\n", file);
    fclose(file);
    CHECK(recomp_input_host_load_keyboard_settings(path));
    remove(path);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_A, false) == 0x20);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_B, false) == -1);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_X, false) == 'S');
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_Y, false) == -1);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_L3, false) == 'T');

    /* Malformed JSON is refused and leaves loaded bindings intact. */
    file = fopen(path, "wb");
    CHECK(file != NULL);
    fputs("{\"a\":", file);
    fclose(file);
    CHECK(!recomp_input_host_load_keyboard_settings(path));
    remove(path);
    CHECK(recomp_input_host_bound(RECOMP_INPUT_BIND_A, false) == 0x20);

    RecompInputGamepad pad;
    recomp_input_host_test_key(0x20u, SDL_SCANCODE_SPACE, true);
    recomp_input_host_test_key(0x54u, SDL_SCANCODE_T, true);
    CHECK(recomp_input_host_sample(0u, &pad) && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(recomp_input_host_sample(1u, &pad) == recomp_input_host_pad_connected(1u) &&
          pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(recomp_input_host_sample(2u, &pad));
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u && (pad.buttons & 0x0040u) != 0u);
    CHECK(recomp_input_host_prompt_mode() == RECOMP_INPUT_PROMPT_KEYBOARD);
    recomp_input_host_test_key(0x20u, SDL_SCANCODE_SPACE, false);
    recomp_input_host_test_key(0x54u, SDL_SCANCODE_T, false);
    puts("input host keyboard json: ok");
    return 0;
}

static void disable_physical_pads(void)
{
    /* Only virtual gamepads may be visible to the tests. */
    const char *drivers[] = {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT,
        SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_DIRECTINPUT,
        SDL_HINT_JOYSTICK_GAMEINPUT};
    for (size_t i = 0; i < sizeof drivers / sizeof drivers[0]; ++i) SDL_SetHint(drivers[i], "0");
}

int main(int argc, char **argv)
{
    disable_physical_pads();
    if (argc > 1)
        return strcmp(argv[1], "alt-enter") == 0 ? alt_enter() :
            strcmp(argv[1], "keyboard-menu") == 0 ? keyboard_menu() :
            strcmp(argv[1], "keyboard-json") == 0 ? keyboard_json() : keymap();
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));

    RecompInputGamepad pad;
    /* No physical gamepad yet: prompt mode is keyboard. */
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(!recomp_input_host_pad_connected(0u));
    CHECK(recomp_input_host_prompt_mode() == RECOMP_INPUT_PROMPT_KEYBOARD);

    SDL_JoystickID first_id, second_id;
    SDL_Joystick *first = attach(0u, &first_id);
    CHECK(first != NULL);

    /* SDL discards the first jump of an axis that starts at an extreme (triggers). */
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(recomp_input_host_pad_connected(0u));
    char name[RECOMP_CONTROLLER_NAME_MAX + 1];
    CHECK(recomp_input_host_pad_name(0u, name) && strcmp(name, "First Pad") == 0);
    CHECK(!recomp_input_host_pad_name(1u, name) && name[0] == 0);
    CHECK(!recomp_input_host_pad_name(RECOMP_INPUT_PORT_COUNT, name) && name[0] == 0);
    CHECK(!recomp_input_host_port_playstation_pad(0u) &&
          recomp_input_host_port_pad_family(0u) == 0 && recomp_input_host_port_pad_family(1u) == 0);
    CHECK(!recomp_input_host_sample(1u, &pad));
    SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_NORTH, true);
    SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
    SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_START, true);
    SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
    SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN);
    SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_RIGHTX, 1000);

    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(recomp_input_host_prompt_mode() == RECOMP_INPUT_PROMPT_XBOX);
    CHECK(!recomp_input_host_playstation_pad());
    CHECK(pad.buttons == 0x0014u); /* START | DPAD_LEFT */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0x20u); /* a light press */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_Y] == 0x20u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_WHITE] == 0x20u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_BLACK] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_RTRIG] == 0xffu);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0u);
    CHECK(pad.thumb_ly == 32767); /* stick up is positive, as in XInput */
    CHECK(pad.thumb_rx == 1000);
    CHECK(pad.thumb_ry == 0);

    /* A second pad takes port 1 and gets its own input and rumble. It covers
       the mappings the first pad leaves unpressed. */
    SDL_Joystick *second = attach(1u, &second_id);
    CHECK(second != NULL);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_BACK, true);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_WEST, true);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
    SDL_SetJoystickVirtualAxis(second, SDL_GAMEPAD_AXIS_LEFTX, -1000);
    SDL_SetJoystickVirtualAxis(second, SDL_GAMEPAD_AXIS_RIGHTY, 2000);
    CHECK(recomp_input_host_sample(1u, &pad));
    SDL_SetJoystickVirtualAxis(second, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    CHECK(recomp_input_host_sample(1u, &pad));
    CHECK(pad.buttons == 0x0060u); /* BACK | LEFT_THUMB */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0x20u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_BLACK] == 0x20u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_WHITE] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0xffu);
    CHECK(pad.thumb_lx == -1000 && pad.thumb_ry == -2000);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_WEST, false);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_EAST, true);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_LEFT_STICK, false);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true);
    CHECK(recomp_input_host_sample(1u, &pad));
    CHECK(pad.buttons == 0x00a0u); /* BACK | RIGHT_THUMB */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0x20u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_X] == 0u);
    recomp_input_host_set_vibration(1u, 0x1234u, 0x5678u);
    CHECK(rumbled[1] == 0x12345678u && rumbled[0] == 0u);
    recomp_input_host_stop_vibration();
    CHECK(rumbled[1] == 0u);

    /* With a combo hook set the stick clicks never reach the game; while the
       hook reports its combo held, the other buttons and the sticks do not
       either. Back stays the game's. */
    recomp_input_host_set_combo_hook(combo_on_left_thumb);
    CHECK(recomp_input_host_sample(1u, &pad));
    CHECK(pad.buttons == 0x0020u); /* BACK; RIGHT_THUMB withheld */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0x20u);
    CHECK(combo_seen == 0x00a0u);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    CHECK(recomp_input_host_sample(1u, &pad));
    CHECK(pad.buttons == 0x0020u); /* BACK only */
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_WHITE] == 0u);
    CHECK(pad.analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] == 0u);
    CHECK(pad.thumb_lx == 0 && pad.thumb_ry == 0);
    CHECK(combo_seen == 0x00e1u);
    /* A capture hook still sees the stick clicks the combo hook withholds,
       and what it leaves is what the game gets. */
    recomp_input_host_set_capture_hook(capture_all);
    CHECK(recomp_input_host_sample(1u, &pad));
    CHECK(captured_clicks == 0x00c0u);
    CHECK(pad.buttons == 0u && pad.analog_buttons[RECOMP_INPUT_ANALOG_B] == 0u);
    recomp_input_host_set_capture_hook(NULL);
    recomp_input_host_set_combo_hook(NULL);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_LEFT_STICK, false);
    SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_DPAD_UP, false);

    /* Removing port 0's pad leaves port 1 in place. */
    SDL_CloseJoystick(first);
    CHECK(SDL_DetachVirtualJoystick(first_id));
    CHECK(recomp_input_host_sample(0u, &pad));
    CHECK(pad.buttons == 0u && pad.analog_buttons[RECOMP_INPUT_ANALOG_A] == 0u);
    CHECK(recomp_input_host_sample(1u, &pad) && pad.buttons == 0x00a0u);
    CHECK(!recomp_input_host_pad_name(0u, name) && recomp_input_host_pad_name(1u, name) &&
          strcmp(name, "Second Pad") == 0);

    SDL_CloseJoystick(second);
    CHECK(SDL_DetachVirtualJoystick(second_id));
    CHECK(!recomp_input_host_sample(1u, &pad));
    puts("input host SDL mapping: ok");
    return 0;
}
