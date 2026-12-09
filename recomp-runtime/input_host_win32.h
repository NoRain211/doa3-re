#ifndef DOAXBV_RECOMP_INPUT_HOST_WIN32_H
#define DOAXBV_RECOMP_INPUT_HOST_WIN32_H

#include "controller_names.h"
#include "input_model.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool recomp_input_host_sample(uint32_t port, RecompInputGamepad *gamepad);
/* True while a host gamepad holds the port, as of the last sample. Safe from
   any thread. */
bool recomp_input_host_pad_connected(uint32_t port);
/* The host name of the pad on a port, as the game's font can draw it
   (controller_names.h); false, leaving name empty, when no pad is there or its
   name has nothing to show. Safe from any thread. */
bool recomp_input_host_pad_name(uint32_t port, char name[RECOMP_CONTROLLER_NAME_MAX + 1]);
/* True when the pad on `port` is a PlayStation pad (SDL3's PS3, PS4 or PS5). */
bool recomp_input_host_port_playstation_pad(uint32_t port);
/* The family a port's pad belongs to for button names; Xbox when none is there. */
int recomp_input_host_port_pad_family(uint32_t port);

void recomp_input_host_set_vibration(
    uint32_t port,
    uint16_t left_motor,
    uint16_t right_motor);
void recomp_input_host_stop_vibration(void);
/* Optional hook on each pad sample. While it is set the stick clicks (L3,
   R3) never reach the game; when it returns true (a combo or menu) the face
   buttons, shoulder buttons, triggers, d-pad, Start and sticks are kept from
   the game too. */
typedef bool (*RecompInputComboHook)(uint32_t port, const RecompInputGamepad *gamepad);
void recomp_input_host_set_combo_hook(RecompInputComboHook hook);
/* Sees every finished sample (pad and keyboard) and may change it: the free
   camera reads its controls here and hands the game a still pad.
   stick_clicks holds the pad's L3 and R3 bits, which the combo hook keeps
   from the game. */
typedef void (*RecompInputCaptureHook)(uint32_t port, RecompInputGamepad *gamepad, uint16_t stick_clicks);
void recomp_input_host_set_capture_hook(RecompInputCaptureHook hook);

/* The pad buttons the keyboard pressed in its last sample: the default
   keys', private/keyboard.json's or RECOMP_KEYMAP's. The free camera leaves
   them out while it flies. */
void recomp_input_host_keyboard_buttons(RecompInputGamepad *pressed_buttons);
/* The part of those pressed by keys that also type text (letters, digits,
   punctuation, Backspace), which a host text field leaves out. */
void recomp_input_host_typing_buttons(RecompInputGamepad *pressed_buttons);
/* The player port (0..3, default 0) that the keyboard drives. */
void recomp_input_host_set_keyboard_port(uint32_t port);
uint32_t recomp_input_host_keyboard_port(void);

/* The pad buttons the keyboard and host pads press. private/keyboard.json
   (RECOMP_KEYBOARD_SETTINGS) or RECOMP_KEYMAP replaces the keyboard defaults. */
typedef enum RecompInputBinding {
    RECOMP_INPUT_BIND_UP, RECOMP_INPUT_BIND_DOWN, RECOMP_INPUT_BIND_LEFT, RECOMP_INPUT_BIND_RIGHT,
    RECOMP_INPUT_BIND_START, RECOMP_INPUT_BIND_BACK, RECOMP_INPUT_BIND_A, RECOMP_INPUT_BIND_B,
    RECOMP_INPUT_BIND_X, RECOMP_INPUT_BIND_Y, RECOMP_INPUT_BIND_WHITE, RECOMP_INPUT_BIND_BLACK,
    RECOMP_INPUT_BIND_LTRIG, RECOMP_INPUT_BIND_RTRIG, RECOMP_INPUT_BIND_L3,
    RECOMP_INPUT_BIND_COUNT
} RecompInputBinding;
/* Its name in the JSON files: "up", "a", "ltrig", "l3"... */
const char *recomp_input_host_binding_name(unsigned binding);
/* What presses a binding: a virtual-key code, or a host pad button (an index
   for recomp_input_host_source_name) when pad; -1 for nothing. */
int recomp_input_host_bound(unsigned binding, bool pad);
/* Gives source (-1: the binding's default) to the binding; one that had
   source takes the binding's old one, so no button loses its key. */
void recomp_input_host_bind(unsigned binding, bool pad, int source);
/* A source's name as the JSON files spell it; NULL when it cannot be bound. */
const char *recomp_input_host_source_name(bool pad, int source);
/* The source a name stands for, in any case; -1 when it names none that can be bound. */
int recomp_input_host_source(bool pad, const char *name);
/* A bindings file's entries: each given binding takes its source (-1 for
   nothing), and a source given to one leaves the binding that had it by
   default. */
void recomp_input_host_load_bindings(bool pad, const int sources[RECOMP_INPUT_BIND_COUNT],
    const bool given[RECOMP_INPUT_BIND_COUNT]);
/* Loads a flat JSON keyboard bindings file (e.g. private/keyboard.json);
   false if the file cannot be read or is not a JSON object. */
bool recomp_input_host_load_keyboard_settings(const char *path);

/* True when the pad the menus speak for (port 0's, else the first connected)
   is a PlayStation pad: SDL3's PS3, PS4 or PS5 type. */
bool recomp_input_host_playstation_pad(void);
/* Which device's button prompts the game should show: Keyboard when no pad is
   connected or the keyboard was pressed most recently, else PlayStation or
   Xbox for the active pad. */
typedef enum RecompInputPromptMode {
    RECOMP_INPUT_PROMPT_XBOX = 0,
    RECOMP_INPUT_PROMPT_PLAYSTATION = 1,
    RECOMP_INPUT_PROMPT_KEYBOARD = 2,
} RecompInputPromptMode;
RecompInputPromptMode recomp_input_host_prompt_mode(void);
#ifdef RECOMP_INPUT_TEST
/* Stands in for a key in the test executable, which has no window. */
void recomp_input_host_test_key(uint32_t virtual_key, uint32_t scancode, bool down);
#endif

/* Keys the runtime reads for itself. */
typedef enum RecompInputHostKey {
    RECOMP_INPUT_HOST_KEY_F1,
    RECOMP_INPUT_HOST_KEY_F2,
    RECOMP_INPUT_HOST_KEY_GRAVE,
    RECOMP_INPUT_HOST_KEY_F12,
    RECOMP_INPUT_HOST_KEY_W,
    RECOMP_INPUT_HOST_KEY_A,
    RECOMP_INPUT_HOST_KEY_S,
    RECOMP_INPUT_HOST_KEY_D,
    RECOMP_INPUT_HOST_KEY_Q,
    RECOMP_INPUT_HOST_KEY_E,
    RECOMP_INPUT_HOST_KEY_R,
    RECOMP_INPUT_HOST_KEY_Z,
    RECOMP_INPUT_HOST_KEY_X,
    RECOMP_INPUT_HOST_KEY_C,
    RECOMP_INPUT_HOST_KEY_P,
    RECOMP_INPUT_HOST_KEY_H,
    RECOMP_INPUT_HOST_KEY_PERIOD,
    RECOMP_INPUT_HOST_KEY_BACKSLASH,
    RECOMP_INPUT_HOST_KEY_MINUS,
    RECOMP_INPUT_HOST_KEY_EQUALS,
    RECOMP_INPUT_HOST_KEY_PAGE_UP,
    RECOMP_INPUT_HOST_KEY_PAGE_DOWN,
    RECOMP_INPUT_HOST_KEY_UP,
    RECOMP_INPUT_HOST_KEY_DOWN,
    RECOMP_INPUT_HOST_KEY_LEFT,
    RECOMP_INPUT_HOST_KEY_RIGHT,
    RECOMP_INPUT_HOST_KEY_RETURN,
    RECOMP_INPUT_HOST_KEY_BACKSPACE,
    RECOMP_INPUT_HOST_KEY_SHIFT,
    RECOMP_INPUT_HOST_KEY_CONTROL,
    RECOMP_INPUT_HOST_KEY_F3,
    /* The swimsuit keys (costume_inject.c). */
    RECOMP_INPUT_HOST_KEY_1,
    RECOMP_INPUT_HOST_KEY_2,
    RECOMP_INPUT_HOST_KEY_F5,
    RECOMP_INPUT_HOST_KEY_F6,
    RECOMP_INPUT_HOST_KEY_F,
    RECOMP_INPUT_HOST_KEY_G,
    /* The free camera's roll keys (free_camera_adapter.c). */
    RECOMP_INPUT_HOST_KEY_LEFT_BRACKET,
    RECOMP_INPUT_HOST_KEY_RIGHT_BRACKET,
    RECOMP_INPUT_HOST_KEY_COUNT
} RecompInputHostKey;

/* False while the game window does not have the keyboard. */
bool recomp_input_host_key(RecompInputHostKey key);
/* True while a right-button drag that started over the game is held (it goes
   on outside the window), with the pointer's motion in pixels since the last
   call; zero on the call that starts a drag. */
bool recomp_input_host_mouse_drag(float *dx, float *dy);

#ifdef __cplusplus
}
#endif

#endif
