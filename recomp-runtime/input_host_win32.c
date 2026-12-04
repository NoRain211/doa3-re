#include "input_host_win32.h"
#include "input_keyboard_win32.h"
#include "input_pulse_source.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif
#include <SDL3/SDL.h>

#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
static SRWLOCK bindings_lock = SRWLOCK_INIT;
#define lock_bindings() AcquireSRWLockExclusive(&bindings_lock)
#define unlock_bindings() ReleaseSRWLockExclusive(&bindings_lock)
#else
static pthread_mutex_t bindings_lock = PTHREAD_MUTEX_INITIALIZER;
#define lock_bindings() pthread_mutex_lock(&bindings_lock)
#define unlock_bindings() pthread_mutex_unlock(&bindings_lock)
#endif

enum {
    XBOX_DPAD_UP = 0x0001u,
    XBOX_DPAD_DOWN = 0x0002u,
    XBOX_DPAD_LEFT = 0x0004u,
    XBOX_DPAD_RIGHT = 0x0008u,
    XBOX_START = 0x0010u,
    XBOX_BACK = 0x0020u,
    XBOX_LEFT_THUMB = 0x0040u,
    XBOX_RIGHT_THUMB = 0x0080u,
    /* The game resends motors every frame; a stalled game stops rumbling. */
    RUMBLE_DURATION_MS = 1000u,
};

static SDL_Gamepad *pads[RECOMP_INPUT_PORT_COUNT];
static bool pad_connected[RECOMP_INPUT_PORT_COUNT];
static SDL_GamepadType pad_types[RECOMP_INPUT_PORT_COUNT];
static uint32_t keyboard_port;
static bool keyboard_port_explicit;
static bool last_input_keyboard;
static bool keyboard_sampled_on_port0;
static bool keyboard_last_focused;

#ifdef _WIN32
#define KEY(virtual_key, scancode) (virtual_key)
#else
#define KEY(virtual_key, scancode) (scancode)
enum {
    VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0d, VK_LEFT = 0x25,
    VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28,
};
#endif

#ifdef RECOMP_INPUT_TEST
static bool test_keys[RECOMP_INPUT_KEY_COUNT];
#endif

#ifdef _WIN32
static bool pressed(int key)
{
#ifdef RECOMP_INPUT_TEST
    return key >= 0 && key < RECOMP_INPUT_KEY_COUNT && test_keys[key];
#else
    return (GetAsyncKeyState(key) & 0x8000) != 0;
#endif
}

static bool focused(void)
{
    DWORD foreground_process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foreground_process);
    return foreground_process == GetCurrentProcessId();
}

static unsigned long long tick_ms(void)
{
    return GetTickCount64();
}
#else
/* SDL tracks the keyboard from the events the presenter pumps each frame. */
static bool pressed(int key)
{
#ifdef RECOMP_INPUT_TEST
    return key >= 0 && key < RECOMP_INPUT_KEY_COUNT && test_keys[key];
#else
    const bool *keyboard = SDL_GetKeyboardState(NULL);
    return keyboard != NULL && keyboard[key];
#endif
}

static bool focused(void)
{
    return SDL_GetKeyboardFocus() != NULL;
}

static unsigned long long tick_ms(void)
{
    return SDL_GetTicks();
}
#endif

#ifdef RECOMP_INPUT_TEST
/* The test executable has no window; its keys stand in for the real ones. */
void recomp_input_host_test_key(uint32_t virtual_key, uint32_t scancode, bool down)
{
    const int key = KEY(virtual_key, scancode);
    if (key >= 0 && key < RECOMP_INPUT_KEY_COUNT) test_keys[key] = down;
}
#endif

static bool trace_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RECOMP_INPUT_TRACE") != NULL;
    return enabled != 0;
}

#ifndef _WIN32
/* Bindings store Windows virtual keys; SDL reads scancodes. These are
   the keys private/keyboard.json and run_game.py let a player bind. */
static uint8_t scancode_from_vk(unsigned long vk)
{
    if (vk >= 'A' && vk <= 'Z') return (uint8_t)(SDL_SCANCODE_A + (vk - 'A'));
    if (vk >= '1' && vk <= '9') return (uint8_t)(SDL_SCANCODE_1 + (vk - '1'));
    if (vk == '0') return SDL_SCANCODE_0;
    if (vk >= 0x70u && vk <= 0x7bu && vk != 0x79u && vk != 0x7au)
        return (uint8_t)(SDL_SCANCODE_F1 + (vk - 0x70u));
    switch (vk) {
    case 0x08u: return SDL_SCANCODE_BACKSPACE;
    case 0x09u: return SDL_SCANCODE_TAB;
    case 0x0du: return SDL_SCANCODE_RETURN;
    case 0x10u: return SDL_SCANCODE_LSHIFT;
    case 0x11u: return SDL_SCANCODE_LCTRL;
    case 0x1bu: return SDL_SCANCODE_ESCAPE;
    case 0x20u: return SDL_SCANCODE_SPACE;
    case 0x25u: return SDL_SCANCODE_LEFT;
    case 0x26u: return SDL_SCANCODE_UP;
    case 0x27u: return SDL_SCANCODE_RIGHT;
    case 0x28u: return SDL_SCANCODE_DOWN;
    default: return 0u;
    }
}
#endif

static uint8_t key_from_vk(unsigned long vk)
{
#ifdef _WIN32
    return vk > 0ul && vk < RECOMP_INPUT_KEY_COUNT ? (uint8_t)vk : 0u;
#else
    return scancode_from_vk(vk);
#endif
}

/* Host pad buttons a binding can take. SDL names face buttons by position,
   so Cross/Circle/Square/Triangle land on the Xbox A/B/X/Y slots. */
enum {
    PAD_A, PAD_B, PAD_X, PAD_Y, PAD_BACK, PAD_START, PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_LS, PAD_RS,
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_MISC, PAD_P1, PAD_P2, PAD_P3, PAD_P4, PAD_TOUCHPAD, PAD_SOURCES
};
static const struct { const char *name; int button, axis; } pad_sources[PAD_SOURCES] = {
    [PAD_A] = {"A", SDL_GAMEPAD_BUTTON_SOUTH, -1}, [PAD_B] = {"B", SDL_GAMEPAD_BUTTON_EAST, -1},
    [PAD_X] = {"X", SDL_GAMEPAD_BUTTON_WEST, -1}, [PAD_Y] = {"Y", SDL_GAMEPAD_BUTTON_NORTH, -1},
    [PAD_BACK] = {"Back", SDL_GAMEPAD_BUTTON_BACK, -1}, [PAD_START] = {"Start", SDL_GAMEPAD_BUTTON_START, -1},
    [PAD_LB] = {"LB", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1}, [PAD_RB] = {"RB", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1},
    [PAD_LT] = {"LT", -1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, [PAD_RT] = {"RT", -1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
    [PAD_LS] = {"LS", SDL_GAMEPAD_BUTTON_LEFT_STICK, -1}, [PAD_RS] = {"RS", SDL_GAMEPAD_BUTTON_RIGHT_STICK, -1},
    [PAD_UP] = {"Up", SDL_GAMEPAD_BUTTON_DPAD_UP, -1}, [PAD_DOWN] = {"Down", SDL_GAMEPAD_BUTTON_DPAD_DOWN, -1},
    [PAD_LEFT] = {"Left", SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1}, [PAD_RIGHT] = {"Right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, -1},
    [PAD_MISC] = {"Misc", SDL_GAMEPAD_BUTTON_MISC1, -1}, [PAD_P1] = {"P1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, -1},
    [PAD_P2] = {"P2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, -1}, [PAD_P3] = {"P3", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, -1},
    [PAD_P4] = {"P4", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, -1}, [PAD_TOUCHPAD] = {"Touchpad", SDL_GAMEPAD_BUTTON_TOUCHPAD, -1},
};

/* Keys a binding can take, named as private/keyboard.json spells them, in
   any case. F10 is a Windows system key and F11 is reserved, so neither is here. */
static const struct { uint8_t key; const char *name; } named_keys[] = {
    {0x08, "Backspace"}, {0x09, "Tab"}, {0x0d, "Enter"}, {0x10, "Shift"}, {0x11, "Ctrl"}, {0x1b, "Esc"},
    {0x20, "Space"}, {0x25, "Left"}, {0x26, "Up"}, {0x27, "Right"}, {0x28, "Down"},
    {0x70, "F1"}, {0x71, "F2"}, {0x72, "F3"}, {0x73, "F4"}, {0x74, "F5"}, {0x75, "F6"}, {0x76, "F7"},
    {0x77, "F8"}, {0x78, "F9"}, {0x7b, "F12"},
};
static const char alnum_names[36][2] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "A", "B", "C",
    "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X",
    "Y", "Z"};

/* Each pad button's key (source[0], virtual-key code) and host pad button
   (source[1], pad_sources index); -1 for none. */
static struct {
    const char *name;
    uint16_t button;
    int analog;
    int defaults[2], source[2];
} bindings[RECOMP_INPUT_BIND_COUNT] = {
    {"up", XBOX_DPAD_UP, -1, {VK_UP, PAD_UP}},
    {"down", XBOX_DPAD_DOWN, -1, {VK_DOWN, PAD_DOWN}},
    {"left", XBOX_DPAD_LEFT, -1, {VK_LEFT, PAD_LEFT}},
    {"right", XBOX_DPAD_RIGHT, -1, {VK_RIGHT, PAD_RIGHT}},
    {"start", XBOX_START, -1, {VK_RETURN, PAD_START}},
    {"back", XBOX_BACK, -1, {VK_BACK, PAD_BACK}},
    {"a", 0, RECOMP_INPUT_ANALOG_A, {'Z', PAD_A}},
    {"b", 0, RECOMP_INPUT_ANALOG_B, {'X', PAD_B}},
    {"x", 0, RECOMP_INPUT_ANALOG_X, {'A', PAD_X}},
    {"y", 0, RECOMP_INPUT_ANALOG_Y, {'S', PAD_Y}},
    /* White sits left of Black on the Xbox pad, as Q is left of W. */
    {"white", 0, RECOMP_INPUT_ANALOG_WHITE, {'Q', PAD_LB}},
    {"black", 0, RECOMP_INPUT_ANALOG_BLACK, {'W', PAD_RB}},
    {"ltrig", 0, RECOMP_INPUT_ANALOG_LTRIG, {'E', PAD_LT}},
    {"rtrig", 0, RECOMP_INPUT_ANALOG_RTRIG, {'R', PAD_RT}},
    /* A keyboard has no stick to click; Tab opens the swimsuit menu as L3 does. */
    {"l3", XBOX_LEFT_THUMB, -1, {VK_TAB, PAD_LS}},
};

const char *recomp_input_host_binding_name(unsigned binding)
{
    return binding < RECOMP_INPUT_BIND_COUNT ? bindings[binding].name : NULL;
}

const char *recomp_input_host_source_name(bool pad, int source)
{
    if (pad) return source >= 0 && source < PAD_SOURCES ? pad_sources[source].name : NULL;
    if (source >= 'A' && source <= 'Z') return alnum_names[source - 'A' + 10];
    if (source >= '0' && source <= '9') return alnum_names[source - '0'];
    for (size_t i = 0; i < sizeof named_keys / sizeof named_keys[0]; ++i)
        if (named_keys[i].key == source) return named_keys[i].name;
    return NULL;
}

int recomp_input_host_source(bool pad, const char *name)
{
    const int count = pad ? PAD_SOURCES : RECOMP_INPUT_KEY_COUNT;
    for (int source = 0; name != NULL && source < count; ++source) {
        const char *known = recomp_input_host_source_name(pad, source);
        size_t i = 0;
        while (known != NULL && known[i] != '\0' &&
               tolower((unsigned char)known[i]) == tolower((unsigned char)name[i])) ++i;
        if (known != NULL && known[i] == '\0' && name[i] == '\0') return source;
    }
    return -1;
}

/* A bound Shift or Ctrl accepts either side, as the camera keys do. */
static bool pressed_binding(uint8_t key)
{
#ifdef _WIN32
    return pressed(key);
#else
    if (key == SDL_SCANCODE_LSHIFT) return pressed(SDL_SCANCODE_LSHIFT) || pressed(SDL_SCANCODE_RSHIFT);
    if (key == SDL_SCANCODE_LCTRL) return pressed(SDL_SCANCODE_LCTRL) || pressed(SDL_SCANCODE_RCTRL);
    return pressed(key);
#endif
}

/* With bindings_lock held. */
static void apply_bindings_locked(bool pad, const int sources[RECOMP_INPUT_BIND_COUNT],
    const bool given[RECOMP_INPUT_BIND_COUNT])
{
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i)
        if (given[i]) bindings[i].source[pad] = sources[i];
    /* A source given to one button leaves the button that had it by default. */
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i)
        for (size_t j = 0; j < RECOMP_INPUT_BIND_COUNT; ++j)
            if (!given[i] && given[j] && bindings[j].source[pad] >= 0 &&
                bindings[i].source[pad] == bindings[j].source[pad])
                bindings[i].source[pad] = -1;
}

static const char *skip_json_space(const char *p)
{
    while (*p != '\0' && isspace((unsigned char)*p)) ++p;
    return p;
}

static const char *parse_json_string(const char *p, char *out, size_t capacity)
{
    if (*p != '"') return NULL;
    ++p;
    size_t len = 0u;
    while (*p != '\0' && *p != '"') {
        if (*p == '\\') return NULL;
        if (len + 1u < capacity) out[len++] = *p;
        ++p;
    }
    if (*p != '"') return NULL;
    out[len] = '\0';
    return p + 1;
}

/* Parses a flat JSON keyboard bindings object and applies it. With bindings_lock held. */
static bool load_keyboard_file_locked(const char *path)
{
    if (path == NULL || *path == '\0') return false;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;
    char buffer[8192];
    const size_t read_len = fread(buffer, 1u, sizeof buffer - 1u, file);
    const bool eof = feof(file) != 0 || fgetc(file) == EOF;
    const bool err = ferror(file) != 0;
    fclose(file);
    if (err || !eof) return false;
    buffer[read_len] = '\0';

    const char *p = skip_json_space(buffer);
    if (*p != '{') {
        fprintf(stderr, "recomp input: %s is not a JSON object; the defaults stay\n", path);
        return false;
    }
    p = skip_json_space(p + 1);
    int sources[RECOMP_INPUT_BIND_COUNT] = {0};
    bool given[RECOMP_INPUT_BIND_COUNT] = {false};
    if (*p != '}') {
        for (;;) {
            char key[64], value[64];
            p = skip_json_space(p);
            p = parse_json_string(p, key, sizeof key);
            if (p == NULL) {
                fprintf(stderr, "recomp input: %s is not valid JSON; the defaults stay\n", path);
                return false;
            }
            p = skip_json_space(p);
            if (*p != ':') {
                fprintf(stderr, "recomp input: %s is not valid JSON; the defaults stay\n", path);
                return false;
            }
            p = skip_json_space(p + 1);
            p = parse_json_string(p, value, sizeof value);
            if (p == NULL) {
                fprintf(stderr, "recomp input: %s is not valid JSON; the defaults stay\n", path);
                return false;
            }
            unsigned binding = 0u;
            while (binding < RECOMP_INPUT_BIND_COUNT && strcmp(key, bindings[binding].name) != 0) ++binding;
            const bool unbound = value[0] == '\0';
            const int source = unbound ? -1 : recomp_input_host_source(false, value);
            if (binding == RECOMP_INPUT_BIND_COUNT || (!unbound && source < 0)) {
                fprintf(stderr, "recomp input: %s: cannot bind %s to \"%s\"\n", path, key, value);
            } else {
                sources[binding] = source;
                given[binding] = true;
            }
            p = skip_json_space(p);
            if (*p == ',') {
                ++p;
                continue;
            }
            if (*p == '}') break;
            fprintf(stderr, "recomp input: %s is not valid JSON; the defaults stay\n", path);
            return false;
        }
    }
    p = skip_json_space(p + 1);
    if (*p != '\0') {
        fprintf(stderr, "recomp input: %s has trailing text; the defaults stay\n", path);
        return false;
    }
    apply_bindings_locked(false, sources, given);
    return true;
}

/* With bindings_lock held. */
static void load_keymap_env_locked(void)
{
    const char *at = getenv("RECOMP_KEYMAP");
    if (at == NULL || *at == '\0') return;
    int sources[RECOMP_INPUT_BIND_COUNT] = {0};
    bool given[RECOMP_INPUT_BIND_COUNT] = {false};
    while (at != NULL && *at != '\0') {
        const char *next = strchr(at, ',');
        const char *equals = strchr(at, '=');
        if (equals != NULL && (next == NULL || equals < next)) { /* an entry without = is skipped */
            char *end = NULL;
            const unsigned long vk = strtoul(equals + 1, &end, 16);
            const bool valid_num = end != equals + 1 && (end == next || *end == '\0');
            const bool unbound = valid_num && vk == 0ul;
            const bool valid_key = valid_num && vk > 0ul && vk < RECOMP_INPUT_KEY_COUNT &&
                recomp_input_host_source_name(false, (int)vk) != NULL;
            if (unbound || valid_key) {
                for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i) {
                    if (strlen(bindings[i].name) == (size_t)(equals - at) &&
                        strncmp(at, bindings[i].name, (size_t)(equals - at)) == 0) {
                        sources[i] = unbound ? -1 : (int)vk;
                        given[i] = true;
                    }
                }
            }
        }
        at = next != NULL ? next + 1 : NULL;
    }
    apply_bindings_locked(false, sources, given);
}

static void load_bindings(void)
{
    lock_bindings();
    static bool loaded;
    if (loaded) {
        unlock_bindings();
        return;
    }
    loaded = true;
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i)
        memcpy(bindings[i].source, bindings[i].defaults, sizeof bindings[i].source);
    if (!keyboard_port_explicit) {
        const char *port_env = getenv("RECOMP_KEYBOARD_PORT");
        if (port_env != NULL && port_env[0] >= '0' && port_env[0] <= '3' && port_env[1] == '\0')
            keyboard_port = (uint32_t)(port_env[0] - '0');
    }
    const char *settings_path = getenv("RECOMP_KEYBOARD_SETTINGS");
    if (settings_path != NULL && *settings_path != '\0') load_keyboard_file_locked(settings_path);
    load_keymap_env_locked();
    unlock_bindings();
}

static void snapshot_sources(bool pad, int sources[RECOMP_INPUT_BIND_COUNT])
{
    load_bindings();
    lock_bindings();
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i) sources[i] = bindings[i].source[pad];
    unlock_bindings();
}

int recomp_input_host_bound(unsigned binding, bool pad)
{
    load_bindings();
    if (binding >= RECOMP_INPUT_BIND_COUNT) return -1;
    lock_bindings();
    const int source = bindings[binding].source[pad];
    unlock_bindings();
    return source;
}

void recomp_input_host_bind(unsigned binding, bool pad, int source)
{
    load_bindings();
    if (binding >= RECOMP_INPUT_BIND_COUNT) return;
    lock_bindings();
    if (source < 0) source = bindings[binding].defaults[pad];
    if (recomp_input_host_source_name(pad, source) == NULL) {
        unlock_bindings();
        return;
    }
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i)
        if (bindings[i].source[pad] == source) bindings[i].source[pad] = bindings[binding].source[pad];
    bindings[binding].source[pad] = source;
    unlock_bindings();
}

void recomp_input_host_load_bindings(bool pad, const int sources[RECOMP_INPUT_BIND_COUNT],
    const bool given[RECOMP_INPUT_BIND_COUNT])
{
    load_bindings();
    lock_bindings();
    apply_bindings_locked(pad, sources, given);
    unlock_bindings();
}

bool recomp_input_host_load_keyboard_settings(const char *path)
{
    load_bindings();
    lock_bindings();
    const bool ok = load_keyboard_file_locked(path);
    unlock_bindings();
    return ok;
}

void recomp_input_host_set_keyboard_port(uint32_t port)
{
    if (port >= RECOMP_INPUT_PORT_COUNT) return;
    lock_bindings();
    keyboard_port = port;
    keyboard_port_explicit = true;
    unlock_bindings();
}

uint32_t recomp_input_host_keyboard_port(void)
{
    load_bindings();
    lock_bindings();
    const uint32_t port = keyboard_port;
    unlock_bindings();
    return port;
}

bool recomp_input_host_pad_connected(uint32_t port)
{
    if (port >= RECOMP_INPUT_PORT_COUNT) return false;
    lock_bindings();
    const bool connected = pad_connected[port];
    unlock_bindings();
    return connected;
}

static bool playstation_type(SDL_GamepadType type)
{
    return type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
}

/* With bindings_lock held. */
static SDL_GamepadType active_pad_type_locked(bool *any_connected)
{
    for (uint32_t port = 0u; port < RECOMP_INPUT_PORT_COUNT; ++port) {
        if (!pad_connected[port]) continue;
        *any_connected = true;
#ifdef RECOMP_INPUT_TEST
        const char *fake = getenv("RECOMP_TEST_PAD_TYPE");
        if (fake != NULL) {
            if (strcmp(fake, "ps3") == 0) return SDL_GAMEPAD_TYPE_PS3;
            if (strcmp(fake, "ps4") == 0) return SDL_GAMEPAD_TYPE_PS4;
            if (strcmp(fake, "ps5") == 0) return SDL_GAMEPAD_TYPE_PS5;
            if (strcmp(fake, "xbox") == 0) return SDL_GAMEPAD_TYPE_XBOX360;
        }
#endif
        return pad_types[port];
    }
    *any_connected = false;
    return SDL_GAMEPAD_TYPE_UNKNOWN;
}

bool recomp_input_host_playstation_pad(void)
{
    lock_bindings();
    bool any = false;
    const bool ps = playstation_type(active_pad_type_locked(&any));
    unlock_bindings();
    return ps;
}

RecompInputPromptMode recomp_input_host_prompt_mode(void)
{
    lock_bindings();
    bool any = false;
    const SDL_GamepadType type = active_pad_type_locked(&any);
    const RecompInputPromptMode mode = (!any || last_input_keyboard)
        ? RECOMP_INPUT_PROMPT_KEYBOARD
        : playstation_type(type) ? RECOMP_INPUT_PROMPT_PLAYSTATION : RECOMP_INPUT_PROMPT_XBOX;
    unlock_bindings();
    return mode;
}

/* Only the test target defines RECOMP_INPUT_TEST, so RECOMP_TEST_FOCUSED
   never takes the focus check away in the game. */
static bool test_focused(void)
{
#ifdef RECOMP_INPUT_TEST
    static int set = -1;
    if (set < 0) set = getenv("RECOMP_TEST_FOCUSED") != NULL;
    return set != 0;
#else
    return false;
#endif
}

static RecompInputGamepad keyboard_buttons; /* what the keymap pressed in its last sample */
static RecompInputGamepad typing_buttons;   /* the part of it pressed by keys that type text */

void recomp_input_host_keyboard_buttons(RecompInputGamepad *pressed_buttons)
{
    *pressed_buttons = keyboard_buttons;
}

void recomp_input_host_typing_buttons(RecompInputGamepad *pressed_buttons)
{
    *pressed_buttons = typing_buttons;
}

/* Letters, digits, space, punctuation, the keypad and Backspace also type in a
   host text field; arrows, Enter, Escape and modifiers do not. */
static bool types_text(int key)
{
#ifdef _WIN32
    return key == VK_BACK || key == VK_SPACE || (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') ||
        (key >= VK_NUMPAD0 && key <= VK_DIVIDE) || (key >= VK_OEM_1 && key <= VK_OEM_3) ||
        (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102;
#else
    return key == SDL_SCANCODE_BACKSPACE || key == SDL_SCANCODE_SPACE ||
        (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_0) || (key >= SDL_SCANCODE_MINUS && key <= SDL_SCANCODE_SLASH) ||
        (key >= SDL_SCANCODE_KP_DIVIDE && key <= SDL_SCANCODE_KP_PERIOD) || key == SDL_SCANCODE_NONUSBACKSLASH;
#endif
}

/* SDL starts lazily on the guest thread that polls it. There is no SDL event
   loop; SDL_UpdateGamepads pumps it. A new gamepad takes the lowest free port
   and keeps it until it disconnects. */
static void update_pads(void)
{
    static bool initialized;

    if (!initialized) {
        initialized = true;
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        if (!SDL_Init(SDL_INIT_GAMEPAD)) {
            fprintf(stderr, "recomp input: SDL gamepad init failed: %s\n", SDL_GetError());
        }
        SDL_SetJoystickEventsEnabled(false);
        SDL_SetGamepadEventsEnabled(false);
    }
    SDL_UpdateGamepads();
    for (uint32_t port = 0u; port < RECOMP_INPUT_PORT_COUNT; ++port) {
        if (pads[port] != NULL && !SDL_GamepadConnected(pads[port])) {
            SDL_CloseGamepad(pads[port]);
            pads[port] = NULL;
            lock_bindings();
            pad_connected[port] = false;
            pad_types[port] = SDL_GAMEPAD_TYPE_UNKNOWN;
            unlock_bindings();
        }
    }
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids != NULL && i < count; ++i) {
        uint32_t free_port = RECOMP_INPUT_PORT_COUNT;
        bool open = false;
        for (uint32_t port = 0u; port < RECOMP_INPUT_PORT_COUNT; ++port) {
            if (pads[port] == NULL) {
                if (free_port == RECOMP_INPUT_PORT_COUNT) free_port = port;
            } else if (SDL_GetGamepadID(pads[port]) == ids[i]) {
                open = true;
            }
        }
        if (!open && free_port < RECOMP_INPUT_PORT_COUNT) {
            pads[free_port] = SDL_OpenGamepad(ids[i]);
            if (pads[free_port] != NULL) {
                const SDL_GamepadType type = SDL_GetGamepadType(pads[free_port]);
                lock_bindings();
                pad_connected[free_port] = true;
                pad_types[free_port] = type;
                unlock_bindings();
                fprintf(stderr, "recomp input: gamepad '%s' on port=%u\n",
                    SDL_GetGamepadName(pads[free_port]), (unsigned)free_port);
            }
        }
    }
    SDL_free(ids);
}

void recomp_input_host_set_vibration(
    uint32_t port,
    uint16_t left_motor,
    uint16_t right_motor)
{
    static uint32_t traced[RECOMP_INPUT_PORT_COUNT];
    uint32_t motors = (uint32_t)left_motor << 16 | right_motor;

    if (port >= RECOMP_INPUT_PORT_COUNT || pads[port] == NULL) {
        return;
    }
    /* SDL sends only changed values and keeps a held value alive. */
    bool sent = SDL_RumbleGamepad(pads[port], left_motor, right_motor, RUMBLE_DURATION_MS);
    if (trace_enabled() && traced[port] != motors) {
        traced[port] = motors;
        fprintf(stderr, "recomp input: vibration port=%u left=%u right=%u sent=%u\n",
            (unsigned)port, (unsigned)left_motor, (unsigned)right_motor, (unsigned)sent);
    }
}

void recomp_input_host_stop_vibration(void)
{
    for (uint32_t port = 0u; port < RECOMP_INPUT_PORT_COUNT; ++port) {
        recomp_input_host_set_vibration(port, 0u, 0u);
    }
}

static void trace_sample(
    const RecompInputGamepad *pad, SDL_Gamepad *host, bool is_focused)
{
    static bool seen;
    static unsigned lines;
    static RecompInputGamepad previous;
    static SDL_JoystickID previous_id;
    static bool previous_focused;
    if (!trace_enabled() || lines >= 4096u) return;
    SDL_JoystickID id = host != NULL ? SDL_GetGamepadID(host) : 0;
    if (seen && memcmp(&previous, pad, sizeof previous) == 0 &&
        previous_id == id && previous_focused == is_focused) return;
    const char *host_name = host != NULL ? SDL_GetGamepadName(host) : NULL;
    fprintf(stderr,
        "[DEBUG-r501-input] tick_ms=%llu pad='%s' focused=%u"
        " digital=%04x analog=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x"
        " axes=%d,%d,%d,%d\n",
        tick_ms(), host_name != NULL ? host_name : "none",
        is_focused ? 1u : 0u,
        (unsigned)pad->buttons, pad->analog_buttons[0], pad->analog_buttons[1],
        pad->analog_buttons[2], pad->analog_buttons[3], pad->analog_buttons[4],
        pad->analog_buttons[5], pad->analog_buttons[6], pad->analog_buttons[7],
        pad->thumb_lx, pad->thumb_ly, pad->thumb_rx, pad->thumb_ry);
    previous = *pad;
    previous_id = id;
    previous_focused = is_focused;
    seen = true;
    ++lines;
}

/* Host face buttons are digital, but Xbox ones report pressure, and games in
   analog-button mode read a full press as a hard hit. Report a light press
   instead: 0x20 is DOA3's pressed threshold, well below its 0x80 hard-press
   threshold. RECOMP_INPUT_BUTTON_PRESSURE (1-255) overrides it. */
static uint8_t pressed_pressure(void)
{
    static int pressure = -1;
    if (pressure < 0) {
        const char *text = getenv("RECOMP_INPUT_BUTTON_PRESSURE");
        long value = text != NULL ? strtol(text, NULL, 0) : 0;
        pressure = value >= 1 && value <= 255 ? (int)value : 0x20;
    }
    return (uint8_t)pressure;
}

static uint8_t source_value(SDL_Gamepad *gamepad, int source, bool is_trigger)
{
    if (source < 0 || source >= PAD_SOURCES) return 0u;
    if (pad_sources[source].axis >= 0) {
        const uint8_t raw = (uint8_t)(SDL_GetGamepadAxis(gamepad, (SDL_GamepadAxis)pad_sources[source].axis) >> 7);
        if (is_trigger) return raw;
        return raw > RECOMP_INPUT_TRIGGER_DOWN ? pressed_pressure() : 0u;
    }
    if (!SDL_GetGamepadButton(gamepad, (SDL_GamepadButton)pad_sources[source].button)) return 0u;
    return is_trigger ? 0xffu : pressed_pressure();
}

/* SDL Y axes point down; XInput Y axes point up. */
static int16_t up_axis(SDL_Gamepad *gamepad, SDL_GamepadAxis axis)
{
    int16_t down = SDL_GetGamepadAxis(gamepad, axis);
    return down == INT16_MIN ? INT16_MAX : (int16_t)-down;
}

static void read_pad(SDL_Gamepad *host, RecompInputGamepad *gamepad)
{
    int sources[RECOMP_INPUT_BIND_COUNT];
    snapshot_sources(true, sources);
    if (SDL_GetGamepadButton(host, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) gamepad->buttons |= XBOX_RIGHT_THUMB;
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i) {
        const int src = sources[i];
        if (src < 0 || src >= PAD_SOURCES) continue;
        if (bindings[i].button != 0u) {
            const bool down = pad_sources[src].axis >= 0
                ? (uint8_t)(SDL_GetGamepadAxis(host, (SDL_GamepadAxis)pad_sources[src].axis) >> 7) > RECOMP_INPUT_TRIGGER_DOWN
                : SDL_GetGamepadButton(host, (SDL_GamepadButton)pad_sources[src].button);
            if (down) gamepad->buttons |= bindings[i].button;
        } else {
            const bool is_trigger = bindings[i].analog == RECOMP_INPUT_ANALOG_LTRIG ||
                bindings[i].analog == RECOMP_INPUT_ANALOG_RTRIG;
            const uint8_t value = source_value(host, src, is_trigger);
            if (value > gamepad->analog_buttons[bindings[i].analog])
                gamepad->analog_buttons[bindings[i].analog] = value;
        }
    }
    gamepad->thumb_lx = SDL_GetGamepadAxis(host, SDL_GAMEPAD_AXIS_LEFTX);
    gamepad->thumb_ly = up_axis(host, SDL_GAMEPAD_AXIS_LEFTY);
    gamepad->thumb_rx = SDL_GetGamepadAxis(host, SDL_GAMEPAD_AXIS_RIGHTX);
    gamepad->thumb_ry = up_axis(host, SDL_GAMEPAD_AXIS_RIGHTY);
}

static RecompInputComboHook combo_hook;

void recomp_input_host_set_combo_hook(RecompInputComboHook hook)
{
    combo_hook = hook;
}

static RecompInputCaptureHook capture_hook;

void recomp_input_host_set_capture_hook(RecompInputCaptureHook hook)
{
    capture_hook = hook;
}

static bool sample(uint32_t port, RecompInputGamepad *gamepad, uint16_t *stick_clicks);

bool recomp_input_host_sample(uint32_t port, RecompInputGamepad *gamepad)
{
    uint16_t stick_clicks = 0u;
    const bool present = sample(port, gamepad, &stick_clicks);
    if (present && capture_hook != NULL) capture_hook(port, gamepad, stick_clicks);
    return present;
}

/* While the combo hook reports its combo held (the swimsuit menu), the game
   gets none of that pad's buttons, sticks, d-pad or Start; Back stays the
   game's. The stick clicks are the combo's own, so the game never sees them. */
static void withhold_for_combo(uint32_t port, RecompInputGamepad *gamepad)
{
    const bool combo = combo_hook(port, gamepad);
    gamepad->buttons &= (uint16_t)~(XBOX_LEFT_THUMB | XBOX_RIGHT_THUMB);
    if (!combo) return;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_BLACK] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_WHITE] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_LTRIG] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_RTRIG] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_X] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_Y] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_A] = 0u;
    gamepad->analog_buttons[RECOMP_INPUT_ANALOG_B] = 0u;
    gamepad->buttons &= (uint16_t)~(XBOX_DPAD_UP | XBOX_DPAD_DOWN | XBOX_DPAD_LEFT | XBOX_DPAD_RIGHT | XBOX_START);
    gamepad->thumb_lx = gamepad->thumb_ly = gamepad->thumb_rx = gamepad->thumb_ry = 0;
}

static bool pad_has_input(const RecompInputGamepad *gamepad)
{
    if (gamepad->buttons != 0u) return true;
    for (unsigned i = 0u; i < RECOMP_INPUT_ANALOG_BUTTON_COUNT; ++i)
        if (recomp_input_analog_down(gamepad, i)) return true;
    return gamepad->thumb_lx > 16000 || gamepad->thumb_lx < -16000 ||
        gamepad->thumb_ly > 16000 || gamepad->thumb_ly < -16000 ||
        gamepad->thumb_rx > 16000 || gamepad->thumb_rx < -16000 ||
        gamepad->thumb_ry > 16000 || gamepad->thumb_ry < -16000;
}

/* Samples the keyboard bindings into keyboard_buttons and typing_buttons;
   false while the window does not have the keyboard. */
static bool sample_keyboard(void)
{
    memset(&keyboard_buttons, 0, sizeof keyboard_buttons);
    memset(&typing_buttons, 0, sizeof typing_buttons);
    if (!focused() && !test_focused()) {
        keyboard_last_focused = false;
        return false;
    }
    keyboard_last_focused = true;

    int sources[RECOMP_INPUT_BIND_COUNT];
    snapshot_sources(false, sources);
    /* Alt+Enter switches fullscreen. The presenter swallows its messages, not
       the key's state, so Enter presses nothing from then until it is let go. */
    static bool alt_enter;
    const int enter = KEY(VK_RETURN, SDL_SCANCODE_RETURN);
    if (!pressed(enter)) alt_enter = false;
    else if (pressed(KEY(VK_MENU, SDL_SCANCODE_LALT)) || pressed(KEY(VK_MENU, SDL_SCANCODE_RALT))) alt_enter = true;
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i) {
        if (sources[i] < 0) continue;
        const uint8_t key = key_from_vk((unsigned long)sources[i]);
        if (key == 0u || (alt_enter && key == enter) || !pressed_binding(key)) continue;
        RecompInputGamepad *const into[2] = {&keyboard_buttons, types_text(key) ? &typing_buttons : NULL};
        for (unsigned j = 0; j < 2u && into[j] != NULL; ++j) {
            if (bindings[i].button != 0u) into[j]->buttons |= bindings[i].button;
            else if (bindings[i].analog == RECOMP_INPUT_ANALOG_LTRIG || bindings[i].analog == RECOMP_INPUT_ANALOG_RTRIG)
                into[j]->analog_buttons[bindings[i].analog] = 0xffu;
            else into[j]->analog_buttons[bindings[i].analog] = pressed_pressure();
        }
    }
    if (pad_has_input(&keyboard_buttons)) {
        lock_bindings();
        last_input_keyboard = true;
        unlock_bindings();
    }
    return true;
}

static bool sample(uint32_t port, RecompInputGamepad *gamepad, uint16_t *stick_clicks)
{
    if (gamepad == NULL || port >= RECOMP_INPUT_PORT_COUNT) {
        return false;
    }
    memset(gamepad, 0, sizeof *gamepad);
    update_pads();
    SDL_Gamepad *host = pads[port];
    if (host != NULL) {
        read_pad(host, gamepad);
        if (pad_has_input(gamepad)) {
            lock_bindings();
            last_input_keyboard = false;
            unlock_bindings();
        }
    }
    const uint32_t kb_port = recomp_input_host_keyboard_port();
    if (port == 0u) {
        sample_keyboard();
        keyboard_sampled_on_port0 = kb_port != 0u;
    } else if (port == kb_port) {
        if (!keyboard_sampled_on_port0) sample_keyboard();
        keyboard_sampled_on_port0 = false;
    }
    if (port != kb_port) {
        if (host == NULL) {
            if (port == 0u) trace_sample(gamepad, host, keyboard_last_focused);
            return false;
        }
        *stick_clicks = gamepad->buttons & (XBOX_LEFT_THUMB | XBOX_RIGHT_THUMB);
        if (combo_hook != NULL) withhold_for_combo(port, gamepad);
        if (port == 0u) trace_sample(gamepad, host, keyboard_last_focused);
        return true;
    }
    /* Keys first, so the keyboard's Tab (L3) and menu buttons reach the combo hook. */
    if (keyboard_last_focused) {
        gamepad->buttons |= keyboard_buttons.buttons;
        for (unsigned i = 0; i < RECOMP_INPUT_ANALOG_BUTTON_COUNT; ++i) /* the harder press of pad and key */
            if (keyboard_buttons.analog_buttons[i] > gamepad->analog_buttons[i])
                gamepad->analog_buttons[i] = keyboard_buttons.analog_buttons[i];
    }
    *stick_clicks = gamepad->buttons & (XBOX_LEFT_THUMB | XBOX_RIGHT_THUMB);
    if (combo_hook != NULL) withhold_for_combo(port, gamepad);
    if (port == 0u) trace_sample(gamepad, host, keyboard_last_focused);
    return true;
}

bool recomp_input_host_key(RecompInputHostKey key)
{
    if (!focused()) return false;
    switch (key) {
    case RECOMP_INPUT_HOST_KEY_F1: return pressed(KEY(VK_F1, SDL_SCANCODE_F1));
    case RECOMP_INPUT_HOST_KEY_GRAVE: return pressed(KEY(VK_OEM_3, SDL_SCANCODE_GRAVE));
    case RECOMP_INPUT_HOST_KEY_F12: return pressed(KEY(VK_F12, SDL_SCANCODE_F12));
    case RECOMP_INPUT_HOST_KEY_W: return pressed(KEY('W', SDL_SCANCODE_W));
    case RECOMP_INPUT_HOST_KEY_A: return pressed(KEY('A', SDL_SCANCODE_A));
    case RECOMP_INPUT_HOST_KEY_S: return pressed(KEY('S', SDL_SCANCODE_S));
    case RECOMP_INPUT_HOST_KEY_D: return pressed(KEY('D', SDL_SCANCODE_D));
    case RECOMP_INPUT_HOST_KEY_Q: return pressed(KEY('Q', SDL_SCANCODE_Q));
    case RECOMP_INPUT_HOST_KEY_E: return pressed(KEY('E', SDL_SCANCODE_E));
    case RECOMP_INPUT_HOST_KEY_R: return pressed(KEY('R', SDL_SCANCODE_R));
    case RECOMP_INPUT_HOST_KEY_Z: return pressed(KEY('Z', SDL_SCANCODE_Z));
    case RECOMP_INPUT_HOST_KEY_X: return pressed(KEY('X', SDL_SCANCODE_X));
    case RECOMP_INPUT_HOST_KEY_C: return pressed(KEY('C', SDL_SCANCODE_C));
    case RECOMP_INPUT_HOST_KEY_P: return pressed(KEY('P', SDL_SCANCODE_P));
    case RECOMP_INPUT_HOST_KEY_H: return pressed(KEY('H', SDL_SCANCODE_H));
    case RECOMP_INPUT_HOST_KEY_PERIOD: return pressed(KEY(VK_OEM_PERIOD, SDL_SCANCODE_PERIOD));
    case RECOMP_INPUT_HOST_KEY_BACKSLASH: return pressed(KEY(VK_OEM_5, SDL_SCANCODE_BACKSLASH));
    case RECOMP_INPUT_HOST_KEY_MINUS: return pressed(KEY(VK_OEM_MINUS, SDL_SCANCODE_MINUS));
    case RECOMP_INPUT_HOST_KEY_EQUALS: return pressed(KEY(VK_OEM_PLUS, SDL_SCANCODE_EQUALS));
    case RECOMP_INPUT_HOST_KEY_UP: return pressed(KEY(VK_UP, SDL_SCANCODE_UP));
    case RECOMP_INPUT_HOST_KEY_DOWN: return pressed(KEY(VK_DOWN, SDL_SCANCODE_DOWN));
    case RECOMP_INPUT_HOST_KEY_LEFT: return pressed(KEY(VK_LEFT, SDL_SCANCODE_LEFT));
    case RECOMP_INPUT_HOST_KEY_RIGHT: return pressed(KEY(VK_RIGHT, SDL_SCANCODE_RIGHT));
    case RECOMP_INPUT_HOST_KEY_RETURN: return pressed(KEY(VK_RETURN, SDL_SCANCODE_RETURN));
    case RECOMP_INPUT_HOST_KEY_BACKSPACE: return pressed(KEY(VK_BACK, SDL_SCANCODE_BACKSPACE));
    case RECOMP_INPUT_HOST_KEY_SHIFT:
        return pressed(KEY(VK_LSHIFT, SDL_SCANCODE_LSHIFT)) || pressed(KEY(VK_RSHIFT, SDL_SCANCODE_RSHIFT));
    case RECOMP_INPUT_HOST_KEY_CONTROL:
        return pressed(KEY(VK_LCONTROL, SDL_SCANCODE_LCTRL)) || pressed(KEY(VK_RCONTROL, SDL_SCANCODE_RCTRL));
    case RECOMP_INPUT_HOST_KEY_F3: return pressed(KEY(VK_F3, SDL_SCANCODE_F3));
    case RECOMP_INPUT_HOST_KEY_1: return pressed(KEY('1', SDL_SCANCODE_1));
    case RECOMP_INPUT_HOST_KEY_2: return pressed(KEY('2', SDL_SCANCODE_2));
    case RECOMP_INPUT_HOST_KEY_F5: return pressed(KEY(VK_F5, SDL_SCANCODE_F5));
    case RECOMP_INPUT_HOST_KEY_F6: return pressed(KEY(VK_F6, SDL_SCANCODE_F6));
    case RECOMP_INPUT_HOST_KEY_F: return pressed(KEY('F', SDL_SCANCODE_F));
    case RECOMP_INPUT_HOST_KEY_G: return pressed(KEY('G', SDL_SCANCODE_G));
    case RECOMP_INPUT_HOST_KEY_COUNT: break;
    }
    return false;
}

bool recomp_input_host_mouse_drag(float *dx, float *dy)
{
    static bool dragging;
    static float last_x, last_y;
    float x = 0.0f, y = 0.0f;
    bool held = false;

    *dx = *dy = 0.0f;
    if (focused()) {
#ifdef _WIN32
        /* GetAsyncKeyState reads physical buttons; swapped buttons put the
           logical right one on the left. */
        const int right = GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON;
        POINT point = {0, 0};
        held = pressed(right) && GetCursorPos(&point);
        if (held && !dragging) {
            /* A drag starts only over the game's client area. */
            HWND window = GetForegroundWindow();
            POINT client = point;
            RECT area;
            held = ScreenToClient(window, &client) && GetClientRect(window, &area) &&
                PtInRect(&area, client);
        }
        x = (float)point.x;
        y = (float)point.y;
#else
        held = (SDL_GetMouseState(&x, &y) & SDL_BUTTON_RMASK) != 0u;
#endif
    }
    if (held && dragging) {
        *dx = x - last_x;
        *dy = y - last_y;
    }
    dragging = held;
    last_x = x;
    last_y = y;
    return held;
}
