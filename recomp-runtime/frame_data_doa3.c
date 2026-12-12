/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "frame_data_doa3.h"
#include "d3d_frame_adapter.h"
#include "doa3_build.h"
#include "frame_data.h"
#include "game_state.h"
#include "hold_feedback.h"
#include "hud_text.h"
#include "kernel_abi.h"
#include "overlay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Sparring's training readouts: frame data, the frame meter, hold feedback
   and skill info (ported from the DOA2U port). Each is off unless its
   RECOMP_FRAME_DATA, RECOMP_FRAME_METER, RECOMP_HOLD_FEEDBACK or
   RECOMP_SKILL_INFO is set, and all are off online, where a rollback would
   run a frame's sampling twice. Nothing here writes guest memory.

   USA 3.0 only. Every address below was read from the USA executable
   (docs/doa3-hud-text.md gives the evidence); Japan 3.1 and Europe 3.2 have
   the fighters and both resolvers matched, but not the phase, actionable and
   frame record fields, so those builds bind nothing (DOA3(usa, 0, 0)).

   Fighter s is FIGHTERS + 0x68 s: + 0x03 its character data bank, + 0x2e its
   move id, + 0x32 1 when it plays its partner's move (paired), + 0x33 its
   motion class, + 0x39 the move's phase (0 startup, 1 active, 2 recovery),
   + 0x3c 1 from a move's start until its script starts, + 0x48 1 once guard
   or hit stun has ended, + 0x49 1 while its attack can be held.

   Character data: the section table of bank b is the pointer at SECTIONS +
   0x1c b (bank 0 for a bank past 3), 0x21 section pointers. Section 0 has 8
   bytes a move (its hit slot at + 4) for move ids under 0x4000; section 2
   0x24 bytes a hit slot (attack category u16 at + 0x18, strike priority at
   + 0x1e); section 3 the catch rows, a u16 at (slot * 12 + category) * 2;
   section 0x14 12 bytes a move, its first three words startup, active and
   recovery frames, which the game multiplies by the float at FRAME_SCALE,
   rounding, while FRAME_SCALE_ON is set (0x000A70E0).

   Two temporary seams, wrapped in program_forwards.c: the interaction
   resolver (0x000B4580, once a game frame, skipped while the fight tasks are
   suspended), after which both fighters are sampled, and the hold resolver
   (0x000AD860, cdecl with the holder at esp+4, al 1 when the hold starts a
   reversal; it writes the hold's timing grade to HOLD_GRADE + attacker). */
enum {
    BOUND = DOA3(1, 0, 0),
    FIGHTERS = DOA3(0x00484c48u, 0u, 0u),
    FIGHTER_STRIDE = 0x68u,
    F_BANK = 0x03u,
    F_MOVE = 0x2eu,
    F_PAIRED = 0x32u,
    F_CLASS = 0x33u,
    F_PHASE = 0x39u,
    F_NEW_MOTION = 0x3cu,
    F_ACTIONABLE = 0x48u,
    F_HOLDABLE = 0x49u,
    BATTLE_MODE = DOA3(0x0048a528u, 0u, 0u),
    MODE_SPARRING = 7u,
    MODE_SPARRING_TRAINING = 11u,
    SECTIONS = DOA3(0x004889bcu, 0u, 0u),
    BANK_STRIDE = 0x1cu,
    BANKS = 4u,
    SECTION_MOVES = 0u,
    SECTION_HITS = 2u,
    SECTION_CATCH = 3u,
    SECTION_FRAMES = 0x14u,
    HIT_STRIDE = 0x24u,
    HIT_CATEGORY = 0x18u,
    HIT_PRIORITY = 0x1eu,
    CATCH_ROW = 12u,
    REACTION_MOVES = 0x4000u,
    FRAME_SCALE_ON = DOA3(0x0048e613u, 0u, 0u),
    FRAME_SCALE = DOA3(0x002fd558u, 0u, 0u),
    HOLD_GRADE = DOA3(0x0085baa8u, 0u, 0u),
    HOLD_FIRST = 0x72u,
    HOLD_LAST = 0x77u,
    HOLD_HIGH = 0x72u,              /* Sparring's own COM action list names these four */
    HOLD_MIDDLE_PUNCH = 0x74u,
    HOLD_MIDDLE_KICK = 0x75u,
    HOLD_LOW = 0x76u,
    NO_CATCH = 0xffffu,
    SPECIAL_CATEGORY = 0xffebu,
    NO_CATEGORY = 0xffu,
    SHOW_FRAMES = 120u,
};

static const uint16_t hold_moves[RECOMP_HOLD_KINDS] = {HOLD_HIGH, HOLD_MIDDLE_PUNCH, HOLD_MIDDLE_KICK, HOLD_LOW};

static struct {
    bool frame_data, meter, hold, skill;
    bool online;
    bool tracking;          /* frames are being pushed (in Sparring) */
    bool judged;            /* the current attack already got its verdict */
    bool caught;
    unsigned expected;
    int grade;
    unsigned frames;        /* game frames the hold message has left */
} fd3;

static bool env_on(const char *name)
{
    const char *text = getenv(name);
    return text != NULL && *text != '\0' && strcmp(text, "0") != 0;
}

/* Section pointers can be stale between matches, and recomp_memory stops the
   game on a bad address, so anything outside guest RAM reads as a fallback. */
static bool in_ram(uint32_t address, uint32_t width)
{
    const uint32_t window = address & ~(RECOMP_XBOX_RAM_SIZE - 1u);
    const uint32_t offset = address & (RECOMP_XBOX_RAM_SIZE - 1u);
    return address != 0u && width <= RECOMP_XBOX_RAM_SIZE - offset &&
        (window == 0u || window == RECOMP_XBOX_CACHED_ALIAS || window == RECOMP_XBOX_PHYSICAL_ALIAS);
}

static unsigned peek8(uint32_t address, unsigned fallback)
{
    return in_ram(address, 1u) ? *recomp_memory(address, 1u) : fallback;
}

static unsigned peek16(uint32_t address, unsigned fallback)
{
    return in_ram(address, 2u) ? *recomp_memory_u16(address) : fallback;
}

static uint32_t peek32(uint32_t address, uint32_t fallback)
{
    return in_ram(address, 4u) ? *recomp_memory_u32(address) : fallback;
}

static uint32_t fighter(unsigned side) { return FIGHTERS + FIGHTER_STRIDE * side; }

/* As 0x0009E9A0 for the sections used here: 0 when absent. */
static uint32_t section(unsigned side, unsigned index)
{
    unsigned bank = peek8(fighter(side) + F_BANK, 0u);
    if (bank >= BANKS) bank = 0u;
    const uint32_t table = peek32(SECTIONS + BANK_STRIDE * bank, 0u);
    const uint32_t pointer = in_ram(table, 0x21u * 4u) ? peek32(table + 4u * index, 0u) : 0u;
    return in_ram(pointer, 1u) ? pointer : 0u;
}

/* A move's hit slot, from the side whose bank a paired move plays. */
static unsigned hit_slot(unsigned side, unsigned move)
{
    if (move >= REACTION_MOVES) return 0xffu;
    const unsigned bank_side = peek8(fighter(side) + F_PAIRED, 0u) == 1u ? side ^ 1u : side;
    const uint32_t moves = section(bank_side, SECTION_MOVES);
    return moves != 0u ? peek8(moves + 8u * move + 4u, 0xffu) : 0xffu;
}

static bool frame_record(unsigned side, unsigned move, uint16_t record[3])
{
    /* A paired move's frames come from its partner's bank; which side the
       loader is given is not confirmed, so those moves show none. */
    if (move >= REACTION_MOVES || peek8(fighter(side) + F_PAIRED, 0u) != 0u) return false;
    const uint32_t frames = section(side, SECTION_FRAMES);
    if (frames == 0u || !in_ram(frames + 12u * move, 6u)) return false;
    const bool scaled = peek8(FRAME_SCALE_ON, 0u) != 0u;
    float scale = 1.0f;
    if (scaled) memcpy(&scale, recomp_memory(FRAME_SCALE, 4u), sizeof scale);
    for (unsigned i = 0u; i < 3u; ++i) {
        const unsigned word = peek16(frames + 12u * move + 2u * i, 0u);
        record[i] = scaled ? (uint16_t)((float)word * scale + 0.5f) : (uint16_t)word;
    }
    return true;
}

static void sample(unsigned side, RecompFrameFighter *f)
{
    const uint32_t at = fighter(side);
    memset(f, 0, sizeof *f);
    f->move = (uint16_t)peek16(at + F_MOVE, 0u);
    f->motion = (uint8_t)peek8(at + F_CLASS, 0u);
    f->phase = (uint8_t)peek8(at + F_PHASE, 0u);
    f->new_motion = peek8(at + F_NEW_MOTION, 0u) != 0u;
    f->actionable = peek8(at + F_ACTIONABLE, 0u) == 1u;
    if (!recomp_frame_data_attacking(f->motion)) return;
    f->has_record = frame_record(side, f->move, f->record);
    /* Strike priority as the clash compare (0x000A6F50) reads it. */
    if (f->motion == RECOMP_MOTION_STRIKE || f->motion == RECOMP_MOTION_STRIKE_MOVING) {
        const unsigned slot = hit_slot(side, f->move);
        const uint32_t hits = section(side, SECTION_HITS);
        if (slot != 0xffu && hits != 0u && in_ram(hits + HIT_STRIDE * slot + HIT_PRIORITY, 1u)) {
            f->has_priority = true;
            f->priority = (uint8_t)peek8(hits + HIT_STRIDE * slot + HIT_PRIORITY, 0u);
        }
    }
}

static bool sparring(void)
{
    const unsigned mode = peek8(BATTLE_MODE, 0u);
    return (mode == MODE_SPARRING || mode == MODE_SPARRING_TRAINING) && recomp_game_fight_shown();
}

static bool any_on(void)
{
    return BOUND && !fd3.online && (fd3.frame_data || fd3.meter || fd3.hold || fd3.skill);
}

static void reset_hold(void)
{
    fd3.frames = 0u;
    fd3.judged = false;
}

void recomp_frame_data_resolve(RecompFunction original)
{
    original();
    if (!any_on()) return;
    if (!sparring()) {
        if (fd3.tracking) recomp_frame_data_reset();
        fd3.tracking = false;
        reset_hold();
        return;
    }
    if (!fd3.tracking) recomp_frame_data_reset();
    fd3.tracking = true;
    RecompFrameFighter fighters[2];
    sample(0u, &fighters[0]);
    sample(1u, &fighters[1]);
    recomp_frame_data_push(fighters);
}

/* ---- Hold feedback ------------------------------------------------------ */

/* The attacker's category as 0x000AD320 reads it: its own section 2 at the
   hit slot of its move. */
static unsigned attack_category(unsigned attacker)
{
    const unsigned slot = hit_slot(attacker, peek16(fighter(attacker) + F_MOVE, 0xffffu));
    const uint32_t hits = section(attacker, SECTION_HITS);
    if (slot == 0xffu || hits == 0u) return NO_CATEGORY;
    return peek16(hits + HIT_STRIDE * slot + HIT_CATEGORY, NO_CATEGORY);
}

/* The holder's catch-row entry for a hold motion, as 0x000A7540 reads it
   before its middle-hold fallback. */
static uint16_t catch_entry(unsigned holder, unsigned move, unsigned category)
{
    const unsigned slot = hit_slot(holder, move);
    const uint32_t rows = section(holder, SECTION_CATCH);
    if (slot == 0xffu || rows == 0u) return NO_CATCH;
    return (uint16_t)peek16(rows + 2u * (slot * CATCH_ROW + category), NO_CATCH);
}

/* A hold judged only against an attack it can catch: the holder in a hold
   motion, the attacker in a strike inside its holdable window, the gate
   0x000AD7A0 uses. */
static bool hold_attempt(unsigned holder, unsigned *category, unsigned *move)
{
    const uint32_t at = fighter(holder), other = fighter(holder ^ 1u);
    *move = peek16(at + F_MOVE, 0u);
    if (peek8(at + F_CLASS, 0u) != RECOMP_MOTION_HOLD || *move < HOLD_FIRST || *move > HOLD_LAST) return false;
    const unsigned attacker_class = peek8(other + F_CLASS, 0u);
    if (attacker_class != RECOMP_MOTION_STRIKE && attacker_class != RECOMP_MOTION_STRIKE_MOVING) return false;
    if (peek8(other + F_HOLDABLE, 0u) != 1u) return false;
    *category = attack_category(holder ^ 1u);
    return *category != NO_CATEGORY && *category < CATCH_ROW;
}

/* P1's holds: side 0, as Sparring's player. The resolver runs once a frame
   for each side, so side 0's call also counts the message down. */
void recomp_hold_feedback_resolver(RecompFunction original)
{
    const unsigned side = *recomp_memory_u32(recomp_runtime.registers.esp + 4u) & 0xffu;
    if (!BOUND || fd3.online || !fd3.hold || !sparring()) {
        reset_hold();
        original();
        return;
    }
    if (side != 0u) {
        original();
        return;
    }
    if (fd3.frames != 0u) --fd3.frames;
    unsigned category = NO_CATEGORY, move = 0u;
    const bool attempt = hold_attempt(side, &category, &move);
    original();
    if (!attempt) {
        fd3.judged = false;
        return;
    }
    if (fd3.judged) return;
    fd3.judged = true;
    const bool caught = (recomp_runtime.registers.eax & 0xffu) == 1u;
    int grade = 0;
    if (caught) {
        grade = (int)peek8(HOLD_GRADE + (side ^ 1u), 0u);
        if (grade < 1 || grade > 3) grade = 0;
    } else if (recomp_hold_feedback_catches(catch_entry(side, move, category))) {
        return; /* the row catches but the game refused: another rule, no advice */
    }
    uint16_t entries[RECOMP_HOLD_KINDS];
    for (unsigned kind = 0u; kind < RECOMP_HOLD_KINDS; ++kind)
        entries[kind] = catch_entry(side, hold_moves[kind], category);
    fd3.caught = caught;
    fd3.expected = recomp_hold_feedback_expected(entries);
    fd3.grade = grade;
    fd3.frames = SHOW_FRAMES;
}

/* ---- Drawing ------------------------------------------------------------ */

enum {
    LEFT_X = 40,
    SKILL_Y = 316,
    DATA_Y = 352,
    LINE_STEP = 17,
    METER_X = 40,
    METER_Y = 398,
    METER_ROW = 8,
    METER_GAP = 2,
    METER_CELL = 7,
    SUMMARY_Y = 420,
    HOLD_X = 320,
    HOLD_Y = 268,
};

static void draw_text(void)
{
    if (!any_on() || !sparring()) return;
    RecompHudTextStyle style;
    recomp_hud_text_style(&style);
    style.scale = 0.7f;
    char text[96];
    for (unsigned side = 0u; side < 2u; ++side) {
        if (fd3.skill) {
            recomp_frame_data_skill_text(side, text, sizeof text);
            recomp_hud_text_draw(text, LEFT_X, SKILL_Y + LINE_STEP * (int)side, &style);
        }
        if (fd3.frame_data) {
            recomp_frame_data_text(side, text, sizeof text);
            recomp_hud_text_draw(text, LEFT_X, DATA_Y + LINE_STEP * (int)side, &style);
        }
    }
    if (fd3.meter) {
        recomp_frame_meter_text(text, sizeof text);
        if (text[0] != '\0') recomp_hud_text_draw(text, LEFT_X, SUMMARY_Y, &style);
    }
    const char *lines[2] = {NULL, NULL};
    if (fd3.hold && fd3.frames != 0u && recomp_hold_feedback_message(fd3.caught, fd3.expected, fd3.grade, lines)) {
        style.scale = 1.0f;
        style.align = RECOMP_HUD_TEXT_CENTRE;
        style.colour = fd3.caught ? 0xff6ab8ffu : 0xffff6a6au;
        recomp_hud_text_draw(lines[0], HOLD_X, HOLD_Y, &style);
        style.colour = 0u;
        if (lines[1] != NULL) recomp_hud_text_draw(lines[1], HOLD_X, HOLD_Y + 2 * LINE_STEP, &style);
    }
}

static uint32_t phase_colour(uint8_t phase)
{
    switch (phase) {
    case RECOMP_METER_STARTUP: return 0xff2ecc71u;
    case RECOMP_METER_ACTIVE: return 0xffe74c3cu;
    case RECOMP_METER_RECOVERY: return 0xff3498dbu;
    case RECOMP_METER_HIT_STUN: return 0xfff1c40fu;
    case RECOMP_METER_GUARD_STUN: return 0xff9b59b6u;
    case RECOMP_METER_KNOCKDOWN: return 0xff95a5a6u;
    default: return 0xff3a3a3au;
    }
}

void recomp_frame_meter_overlay(const RecompD3dPresenterTarget *target)
{
    if (!any_on() || !fd3.meter || !sparring()) return;
    RecompFrameMeterSnapshot snap;
    recomp_frame_meter_snapshot(&snap);
    if (!snap.visible) return;
    const float width = (float)(METER_CELL * RECOMP_FRAME_METER_FRAMES);
    recomp_overlay_rect((float)METER_X - 2.0f, (float)METER_Y - 2.0f, width + 4.0f,
        (float)(2 * METER_ROW + METER_GAP) + 4.0f, 0xa0000000u);
    for (unsigned side = 0u; side < 2u; ++side)
        for (unsigned i = 0u; i < snap.length; ++i)
            recomp_overlay_rect((float)(METER_X + METER_CELL * (int)i),
                (float)(METER_Y + (METER_ROW + METER_GAP) * (int)side), (float)(METER_CELL - 1), (float)METER_ROW,
                phase_colour(snap.phases[side][i]));
    recomp_overlay_submit(target, recomp_overlay_display_aspect());
}

void recomp_frame_data_doa3_install(bool online)
{
    memset(&fd3, 0, sizeof fd3);
    fd3.online = online;
    fd3.frame_data = env_on("RECOMP_FRAME_DATA");
    fd3.meter = env_on("RECOMP_FRAME_METER");
    fd3.hold = env_on("RECOMP_HOLD_FEEDBACK");
    fd3.skill = env_on("RECOMP_SKILL_INFO");
    recomp_frame_data_reset();
    if (!any_on()) return;
    recomp_hud_text_add_draw(draw_text);
    recomp_d3d_overlay_hooks[RECOMP_D3D_OVERLAY_FRAME_METER] = recomp_frame_meter_overlay;
}
