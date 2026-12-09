/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "select_memory.h"
#include "atomic_file.h"
#include "doa3_build.h"
#include "kernel_abi.h"
#include "stage_select.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Remembered picks (DOA2U #378, opt-in as in #440; docs/doa3-select.md).
   The front end's context holds a 0x38-byte record per pad from +0x10: +0x14
   the character, +0x16 the cursor (a grid index), +0x19 the fighters it has
   confirmed, and from +0 a costume row per cursor.

   A pad's reset (USA 0x000c5460, thiscall record and cursor; Japan and Europe
   take the record in ESI and the cursor in AL) puts the cursor on the pad's
   default character when given 0xff, and clears the costume rows. Japan and
   Europe's select init (0x000ca620, 0x000ca6c0) resets every pad through it;
   USA's (0x000c55d0) has the same reset written inline, so USA also wraps
   the init. A late joiner and the return from a match after a Random pick
   reset through the function. After either, a pad with a remembered pick is
   moved onto its character, with the remembered costume row when the
   profile has earned it (the extra costumes' rows are not restored).

   The costume confirm (USA 0x000c7200, Japan 0x000cc760, Europe 0x000cc800:
   AL the record, then the context and the column) stores the pick. A pad's
   first confirm is its own fighter; later ones pick a tag partner or, in
   Sparring and Versus against the CPU, the other side's. Random (0xff) is not
   remembered. Stage Select's open and confirm come through stage_select.c's
   hooks. */
enum {
    MENU = DOA3(0x008610e0u, 0x009b79c0u, 0x00972a20u),
    GRID_INDEX = DOA3(0x00860d54u, 0x009b7688u, 0x009726e8u), /* u8 per character: its cursor */
    GRID_COUNT = DOA3(0x00368474u, 0x0029cb14u, 0x0029d524u), /* u32 cursors */
    GRID_ORDER = DOA3(0x00860d7cu, 0x009b76b0u, 0x00972710u), /* u8 per cursor: its grid entry */
    GRID_CHARACTER = DOA3(0x003683c0u, 0x0029ca60u, 0x0029d470u), /* 10 bytes per grid entry, +0 the character */
    TIER_COUNT = DOA3(0x0036806cu, 0x0029c70cu, 0x0029d11cu),     /* u8 per character */
    SLOT_CHARACTER = DOA3(0x00309cb8u, 0x002ff868u, 0x00300268u),
    EARNED = DOA3(0x00487806u, 0x0059fb16u, 0x005a0556u),         /* u8 per character: tiers earned */
    RECORDS = 0x10u,
    RECORD_SIZE = 0x38u,
    PADS = 4u,
    CHARACTER = 0x14u,
    CURSOR = 0x16u,
    CONFIRMED = 0x19u,
    CHARACTERS = 0x19u,
    COSTUME_ROWS = 0x12u,
    STAGES = 14u,
    VARIANTS = 3u,
    DEFAULT = 0xffu,
    GRID_ENTRY = 10u,
};

static struct { int character, row; } picks[PADS];
static int stage = -1, variant = -1;
static char path[1024];
static bool enabled;

static uint8_t byte_at(uint32_t address) { return *recomp_memory(address, 1u); }


static int number(const char *text, const char *key, int below)
{
    char pattern[32];
    snprintf(pattern, sizeof pattern, "\"%s\":", key);
    const char *at = strstr(text, pattern);
    if (at == NULL) return -1;
    char *end;
    const long value = strtol(at + strlen(pattern), &end, 10);
    return end != at + strlen(pattern) && value >= 0 && value < below ? (int)value : -1;
}

static void load(void)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) return;
    char text[1024];
    const size_t size = fread(text, 1u, sizeof text - 1u, file);
    fclose(file);
    text[size] = '\0';
    for (unsigned pad = 0u; pad < PADS; ++pad) {
        char key[24];
        snprintf(key, sizeof key, "pad%uCharacter", pad);
        picks[pad].character = number(text, key, CHARACTERS);
        snprintf(key, sizeof key, "pad%uCostume", pad);
        picks[pad].row = number(text, key, COSTUME_ROWS);
    }
    stage = number(text, "stage", STAGES);
    variant = number(text, "stageVariant", VARIANTS);
}

static void save(void)
{
    char temporary[1100];
    FILE *file = recomp_atomic_open(path, temporary, sizeof temporary);
    if (file == NULL) return;
    bool written = fputs("{", file) >= 0;
    for (unsigned pad = 0u; pad < PADS; ++pad)
        written = written && fprintf(file, "\"pad%uCharacter\":%d,\"pad%uCostume\":%d,",
            pad, picks[pad].character, pad, picks[pad].row) > 0;
    written = written && fprintf(file, "\"stage\":%d,\"stageVariant\":%d}\n", stage, variant) > 0;
    if (!recomp_atomic_commit(file, temporary, path, written))
        fprintf(stderr, "recomp select memory: could not save %s\n", path);
}

static uint8_t open_row(uint8_t default_row)
{
    if (stage < 0) return default_row;
    const uint8_t row = recomp_stage_select_row_for_entry((uint8_t)stage);
    if (row == 0xffu) return default_row;
    if (variant >= 0) recomp_stage_select_show_variant(row, (uint8_t)variant);
    return row;
}

static void note_stage(uint8_t entry, uint8_t chosen)
{
    stage = entry;
    variant = chosen < VARIANTS ? chosen : -1;
    save();
}

void recomp_select_memory_install(const char *file, bool online)
{
    const char *value = getenv("RECOMP_REMEMBER_PICKS");
    enabled = false;
    recomp_stage_select_set_open_hook(NULL);
    recomp_stage_select_set_confirm_hook(NULL);
    if (value == NULL || strcmp(value, "1") != 0) return;
    if (online) {
        fprintf(stderr, "recomp select memory: off for this session\n");
        return;
    }
    snprintf(path, sizeof path, "%s", file);
    for (unsigned pad = 0u; pad < PADS; ++pad) picks[pad].character = picks[pad].row = -1;
    stage = variant = -1;
    load();
    recomp_stage_select_set_open_hook(open_row);
    recomp_stage_select_set_confirm_hook(note_stage);
    enabled = true;
}

/* The record's pad, or PADS for anything else. */
static unsigned pad_of(uint32_t record)
{
    const uint32_t offset = record - (MENU + RECORDS);
    return offset % RECORD_SIZE == 0u && offset / RECORD_SIZE < PADS ? offset / RECORD_SIZE : PADS;
}

/* Moves a reset pad onto its remembered character and costume row. */
static void apply(unsigned pad)
{
    if (pad >= PADS || picks[pad].character < 0) return;
    const uint8_t character = (uint8_t)picks[pad].character;
    const uint8_t cursor = byte_at(GRID_INDEX + character);
    /* A character the grid does not hold (still locked) keeps the default. */
    if (cursor >= *recomp_memory_u32(GRID_COUNT) ||
        byte_at(GRID_CHARACTER + GRID_ENTRY * byte_at(GRID_ORDER + cursor)) != character)
        return;
    const uint32_t record = MENU + RECORDS + pad * RECORD_SIZE;
    *recomp_memory(record + CURSOR, 1u) = cursor;
    *recomp_memory(record + CHARACTER, 1u) = character;
    const uint8_t earned = byte_at(EARNED + byte_at(SLOT_CHARACTER + character)), tiers = byte_at(TIER_COUNT + character);
    if (picks[pad].row >= 0 && picks[pad].row < (earned < tiers ? earned : tiers))
        *recomp_memory(record + cursor, 1u) = (uint8_t)picks[pad].row;
}

void recomp_select_memory_reset(RecompFunction original)
{
#ifdef RECOMP_DOA3_JP_BINDINGS
    const uint32_t record = recomp_runtime.registers.esi;
    const uint8_t cursor = (uint8_t)recomp_runtime.registers.eax;
#else
    const uint32_t record = recomp_runtime.registers.ecx;
    const uint8_t cursor = (uint8_t)kernel_arg(1u);
#endif
    original();
    if (enabled && cursor == DEFAULT) apply(pad_of(record));
}

void recomp_select_memory_init(RecompFunction original)
{
    original();
    if (!enabled) return;
    for (unsigned pad = 0u; pad < PADS; ++pad) apply(pad);
}

void recomp_select_memory_confirm(RecompFunction original)
{
    const unsigned pad = recomp_runtime.registers.eax & 0xffu;
    const uint32_t record = MENU + RECORDS + pad * RECORD_SIZE;
    const bool first = pad < PADS && byte_at(record + CONFIRMED) == 0u;
    original();
    if (!enabled || !first) return;
    const uint8_t character = byte_at(record + CHARACTER);
    if (character >= CHARACTERS) return;
    picks[pad].character = character;
    picks[pad].row = byte_at(record + byte_at(record + CURSOR));
    save();
}
