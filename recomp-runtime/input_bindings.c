/* The binding store: which key or host pad button presses each pad button,
   its names, and the JSON and environment files that replace the defaults.
   Sampling the keys and pads is input_host_win32.c's. */
#include "input_bindings.h"
#include "input_keyboard_win32.h"
#include "input_pulse_source.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static SRWLOCK bindings_lock = SRWLOCK_INIT;
#define lock_bindings() AcquireSRWLockExclusive(&bindings_lock)
#define unlock_bindings() ReleaseSRWLockExclusive(&bindings_lock)
#else
#include <pthread.h>
static pthread_mutex_t bindings_lock = PTHREAD_MUTEX_INITIALIZER;
#define lock_bindings() pthread_mutex_lock(&bindings_lock)
#define unlock_bindings() pthread_mutex_unlock(&bindings_lock)
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    XBOX_DPAD_UP = 0x0001u,
    XBOX_DPAD_DOWN = 0x0002u,
    XBOX_DPAD_LEFT = 0x0004u,
    XBOX_DPAD_RIGHT = 0x0008u,
    XBOX_START = 0x0010u,
    XBOX_BACK = 0x0020u,
    XBOX_LEFT_THUMB = 0x0040u,
    KEY_BACK = 0x08,
    KEY_TAB = 0x09,
    KEY_RETURN = 0x0d,
    KEY_LEFT = 0x25,
    KEY_UP = 0x26,
    KEY_RIGHT = 0x27,
    KEY_DOWN = 0x28,
};

/* Host pad source names as private/controller.json spells them, in any case.
   SDL names face buttons by position, so Cross/Circle/Square/Triangle are
   A/B/X/Y in that file; on screen PlayStation pads use their own names. */
static const char *const pad_source_names[RECOMP_INPUT_PAD_SOURCE_COUNT] = {
    [RECOMP_INPUT_PAD_SOURCE_A] = "A", [RECOMP_INPUT_PAD_SOURCE_B] = "B",
    [RECOMP_INPUT_PAD_SOURCE_X] = "X", [RECOMP_INPUT_PAD_SOURCE_Y] = "Y",
    [RECOMP_INPUT_PAD_SOURCE_BACK] = "Back", [RECOMP_INPUT_PAD_SOURCE_START] = "Start",
    [RECOMP_INPUT_PAD_SOURCE_LB] = "LB", [RECOMP_INPUT_PAD_SOURCE_RB] = "RB",
    [RECOMP_INPUT_PAD_SOURCE_LT] = "LT", [RECOMP_INPUT_PAD_SOURCE_RT] = "RT",
    [RECOMP_INPUT_PAD_SOURCE_LS] = "LS", [RECOMP_INPUT_PAD_SOURCE_RS] = "RS",
    [RECOMP_INPUT_PAD_SOURCE_UP] = "Up", [RECOMP_INPUT_PAD_SOURCE_DOWN] = "Down",
    [RECOMP_INPUT_PAD_SOURCE_LEFT] = "Left", [RECOMP_INPUT_PAD_SOURCE_RIGHT] = "Right",
    [RECOMP_INPUT_PAD_SOURCE_MISC] = "Misc", [RECOMP_INPUT_PAD_SOURCE_P1] = "P1",
    [RECOMP_INPUT_PAD_SOURCE_P2] = "P2", [RECOMP_INPUT_PAD_SOURCE_P3] = "P3",
    [RECOMP_INPUT_PAD_SOURCE_P4] = "P4", [RECOMP_INPUT_PAD_SOURCE_TOUCHPAD] = "Touchpad",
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
   (source[1], RECOMP_INPUT_PAD_SOURCE index); -1 for none. */
static struct {
    const char *name;
    uint16_t button;
    int analog;
    int defaults[2], source[2];
} bindings[RECOMP_INPUT_BIND_COUNT] = {
    {"up", XBOX_DPAD_UP, -1, {KEY_UP, RECOMP_INPUT_PAD_SOURCE_UP}},
    {"down", XBOX_DPAD_DOWN, -1, {KEY_DOWN, RECOMP_INPUT_PAD_SOURCE_DOWN}},
    {"left", XBOX_DPAD_LEFT, -1, {KEY_LEFT, RECOMP_INPUT_PAD_SOURCE_LEFT}},
    {"right", XBOX_DPAD_RIGHT, -1, {KEY_RIGHT, RECOMP_INPUT_PAD_SOURCE_RIGHT}},
    {"start", XBOX_START, -1, {KEY_RETURN, RECOMP_INPUT_PAD_SOURCE_START}},
    {"back", XBOX_BACK, -1, {KEY_BACK, RECOMP_INPUT_PAD_SOURCE_BACK}},
    {"a", 0, RECOMP_INPUT_ANALOG_A, {'Z', RECOMP_INPUT_PAD_SOURCE_A}},
    {"b", 0, RECOMP_INPUT_ANALOG_B, {'X', RECOMP_INPUT_PAD_SOURCE_B}},
    {"x", 0, RECOMP_INPUT_ANALOG_X, {'A', RECOMP_INPUT_PAD_SOURCE_X}},
    {"y", 0, RECOMP_INPUT_ANALOG_Y, {'S', RECOMP_INPUT_PAD_SOURCE_Y}},
    /* White sits left of Black on the Xbox pad, as Q is left of W. */
    {"white", 0, RECOMP_INPUT_ANALOG_WHITE, {'Q', RECOMP_INPUT_PAD_SOURCE_LB}},
    {"black", 0, RECOMP_INPUT_ANALOG_BLACK, {'W', RECOMP_INPUT_PAD_SOURCE_RB}},
    {"ltrig", 0, RECOMP_INPUT_ANALOG_LTRIG, {'E', RECOMP_INPUT_PAD_SOURCE_LT}},
    {"rtrig", 0, RECOMP_INPUT_ANALOG_RTRIG, {'R', RECOMP_INPUT_PAD_SOURCE_RT}},
    /* A keyboard has no stick to click; Tab opens the swimsuit menu as L3 does. */
    {"l3", XBOX_LEFT_THUMB, -1, {KEY_TAB, RECOMP_INPUT_PAD_SOURCE_LS}},
};

const char *recomp_input_host_binding_name(unsigned binding)
{
    return binding < RECOMP_INPUT_BIND_COUNT ? bindings[binding].name : NULL;
}

const char *recomp_input_host_source_name(bool pad, int source)
{
    if (pad) return source >= 0 && source < RECOMP_INPUT_PAD_SOURCE_COUNT ? pad_source_names[source] : NULL;
    if (source >= 'A' && source <= 'Z') return alnum_names[source - 'A' + 10];
    if (source >= '0' && source <= '9') return alnum_names[source - '0'];
    for (size_t i = 0; i < sizeof named_keys / sizeof named_keys[0]; ++i)
        if (named_keys[i].key == source) return named_keys[i].name;
    return NULL;
}

int recomp_input_host_source(bool pad, const char *name)
{
    const int count = pad ? RECOMP_INPUT_PAD_SOURCE_COUNT : RECOMP_INPUT_KEY_COUNT;
    for (int source = 0; name != NULL && source < count; ++source) {
        const char *known = recomp_input_host_source_name(pad, source);
        size_t i = 0;
        while (known != NULL && known[i] != '\0' &&
               tolower((unsigned char)known[i]) == tolower((unsigned char)name[i])) ++i;
        if (known != NULL && known[i] == '\0' && name[i] == '\0') return source;
    }
    return -1;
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

/* With bindings_lock held. */
static void apply_defaults_and_files(void)
{
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i)
        memcpy(bindings[i].source, bindings[i].defaults, sizeof bindings[i].source);
    const char *settings_path = getenv("RECOMP_KEYBOARD_SETTINGS");
    if (settings_path != NULL && *settings_path != '\0') load_keyboard_file_locked(settings_path);
    load_keymap_env_locked();
}

/* The defaults, then RECOMP_KEYBOARD_SETTINGS and RECOMP_KEYMAP, once. */
static void ensure_loaded(void)
{
    lock_bindings();
    static bool loaded;
    if (!loaded) {
        loaded = true;
        apply_defaults_and_files();
    }
    unlock_bindings();
}

void recomp_input_bindings_snapshot(bool pad, RecompInputBindingEntry entries[RECOMP_INPUT_BIND_COUNT])
{
    ensure_loaded();
    lock_bindings();
    for (size_t i = 0; i < RECOMP_INPUT_BIND_COUNT; ++i) {
        entries[i].source = bindings[i].source[pad];
        entries[i].button = bindings[i].button;
        entries[i].analog = bindings[i].analog;
    }
    unlock_bindings();
}

static const char *playstation_source_name(RecompInputPadFamily family, int source)
{
    switch (source) {
    case RECOMP_INPUT_PAD_SOURCE_A: return "Cross";
    case RECOMP_INPUT_PAD_SOURCE_B: return "Circle";
    case RECOMP_INPUT_PAD_SOURCE_X: return "Square";
    case RECOMP_INPUT_PAD_SOURCE_Y: return "Triangle";
    case RECOMP_INPUT_PAD_SOURCE_BACK:
        switch (family) {
        case RECOMP_INPUT_PAD_FAMILY_PS3: return "Select";
        case RECOMP_INPUT_PAD_FAMILY_PS4: return "Share";
        case RECOMP_INPUT_PAD_FAMILY_PS5: return "Create";
        default: return pad_source_names[RECOMP_INPUT_PAD_SOURCE_BACK];
        }
    case RECOMP_INPUT_PAD_SOURCE_START:
        return family == RECOMP_INPUT_PAD_FAMILY_PS3 ? "Start" : "Options";
    case RECOMP_INPUT_PAD_SOURCE_LB: return "L1";
    case RECOMP_INPUT_PAD_SOURCE_RB: return "R1";
    case RECOMP_INPUT_PAD_SOURCE_LT: return "L2";
    case RECOMP_INPUT_PAD_SOURCE_RT: return "R2";
    case RECOMP_INPUT_PAD_SOURCE_LS: return "L3";
    case RECOMP_INPUT_PAD_SOURCE_RS: return "R3";
    default: return recomp_input_host_source_name(true, source);
    }
}

const char *recomp_input_bindings_source_label(RecompInputPadFamily family, bool pad, int source)
{
    if (pad && family != RECOMP_INPUT_PAD_FAMILY_XBOX) return playstation_source_name(family, source);
    return recomp_input_host_source_name(pad, source);
}

int recomp_input_host_bound(unsigned binding, bool pad)
{
    ensure_loaded();
    if (binding >= RECOMP_INPUT_BIND_COUNT) return -1;
    lock_bindings();
    const int source = bindings[binding].source[pad];
    unlock_bindings();
    return source;
}

void recomp_input_host_bind(unsigned binding, bool pad, int source)
{
    ensure_loaded();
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
    ensure_loaded();
    lock_bindings();
    apply_bindings_locked(pad, sources, given);
    unlock_bindings();
}

bool recomp_input_host_load_keyboard_settings(const char *path)
{
    ensure_loaded();
    lock_bindings();
    const bool ok = load_keyboard_file_locked(path);
    unlock_bindings();
    return ok;
}
