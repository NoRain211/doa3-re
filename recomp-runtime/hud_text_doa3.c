/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hud_text.h"
#include "d3d_frame_adapter.h"
#include "doa3_build.h"
#include "kernel_abi.h"
#include "xbox_memory_layout.h"

#include <stdio.h>
#include <string.h>

/* The game's lettering for the runner's HUD readouts. Addresses are USA 3.0,
 * Japan 3.1 and Europe 3.2 (DOA3(usa, japan, europe)); docs/doa3-hud-text.md
 * gives the evidence for each.
 *
 * DOA3 prints text with its own sprite letters, not a host font. The help line
 * (FUN_000568a0, which every menu screen calls) is the smallest caller and the
 * model here: a 0x20-byte descriptor is filled in and handed to the text
 * engine (FUN_00055ad0), which looks each character up in the glyph table
 * (0x003017a8, one u16 sprite id per byte), turns it into a sprite record
 * (0x002fd668: left, top, right, bottom as u16, then the texture slot) and
 * queues it through the frame's 2D command list. The engine computes the run's
 * width itself, so the descriptor's alignment byte places left, centred and
 * right runs alike.
 *
 * Descriptor, as the help line sets it:
 *   +0x00  char *text (NUL-terminated bytes; '@+' and '@-' move x by a digit,
 *          '\n' starts a line, bytes >= 0x80 pair up as one character)
 *   +0x04  float 1.0          a per-run strength the engine multiplies
 *   +0x08  float 1.0
 *   +0x0c  float scale x
 *   +0x10  float scale y (also the line height, which places vertical alignment)
 *   +0x14  u16 x
 *   +0x16  u16 y; the engine advances it on '\n'
 *   +0x18  u8 2               a sort key the 2D pass orders draws by
 *   +0x19  u8 alignment: low nibble 0/1/2 left/centre/right of x, high nibble
 *          0/1/2 the run's bottom/middle/top at y
 *   +0x1b  u8 tracking between characters
 *   +0x1c  u8 0               direct characters (1 converts Shift-JIS first)
 * The help line leaves 1.0 in +0x04 to +0x10 and 2 in +0x18; this module sets
 * every field it relies on, so a run cannot inherit leftover tracking or mode.
 *
 * A run's colour is the frame's sprite tint (0x00306390), one ARGB dword that
 * FUN_000692f0 writes and every menu screen sets before its own text; the 2D
 * end resets it to white. The tint multiplies each glyph, so this module sets
 * it for the run and puts the previous value back.
 *
 * The 2D pass (FUN_00066090) runs every frame: it queues sprites, flushes
 * them (FUN_0006c480, the only reader of the command list) and then ends the
 * list (FUN_0006c430), which zeroes the sprite put counter and frees the
 * command list. So a run queued just before the pass is drawn by the game's
 * own flush and leaves nothing for the game to see: no guest state has to be
 * put back. That is the one temporary seam here, on the pass's entry
 * (0x00065500), wrapped in program_forwards.c like the main menu's own game
 * hooks; the lifter emits the body as sub_00065500_gen and every call reaches
 * this file. The wrapper changes the generated program, so the USA entry's
 * "program" hash in tools/build_game.py moves with it.
 *
 * Japan 3.1 and Europe 3.2 compile the same engine differently: the engine
 * (Japan 0x00059970, Europe 0x00059890) takes the descriptor in ESI, not on
 * the stack, and its descriptor grows a dword font index at +0x20 (0, the
 * default font, as the help line leaves it). The 2D pass (Japan 0x00069560,
 * Europe 0x00069390) takes its one argument in EAX; the wrapper passes it on
 * untouched. */

enum {
    TEXT_DRAW = DOA3(0x00055ad0u, 0x00059970u, 0x00059890u), /* queues the run */
    GLYPHS = DOA3(0x003017a8u, 0x00309480u, 0x00309e90u),    /* u16 sprite id per character, 0 = none */
    SPRITE_RECORDS = DOA3(0x002fd668u, 0x003049b8u, 0x003053b8u), /* 12 bytes per id: l, t, r, b (u16); slot index */
    SPRITE_SLOTS = DOA3(0x0048f288u, 0x005a75a0u, 0x005a7fe0u),   /* 8 bytes per slot: texture, palette */
    /* The frame's 2D command list, live between the pass's begin and its end. */
    COMMAND_START = DOA3(0x0049a98cu, 0x00c659b4u, 0x00c20a24u),
    COMMAND_PUT = COMMAND_START + 4u,
    SPRITE_PUT = DOA3(0x0049a8d0u, 0x005b12b0u, 0x005b1cf0u),     /* sprites queued this frame */
    SPRITE_CAPACITY = SPRITE_PUT - 4u,
    TEXT_TINT = DOA3(0x00306390u, 0x00303cc4u, 0x003046c4u),      /* ARGB sprite tint; the 2D end resets it to white */
    DESCRIPTOR_BYTES = DOA3(0x20u, 0x24u, 0x24u),
    SORT_KEY = 2u,                  /* the help line's */
    GLYPH_A = 'A',
};

static uint32_t text_buffer;   /* RECOMP_HUD_TEXT_CHARS bytes */
static uint32_t descriptor;    /* the text engine's descriptor */
static uint32_t frame_mark;    /* u32: the frame the callbacks last drew in */
static bool installed;

static uint32_t u32(uint32_t address) { return *recomp_memory_u32(address); }
static uint16_t u16(uint32_t address) { uint16_t v; memcpy(&v, recomp_memory(address, 2u), 2u); return v; }
static void set_u16(uint32_t address, uint16_t v) { memcpy(recomp_memory(address, 2u), &v, 2u); }
static void set_u32(uint32_t address, uint32_t v) { *recomp_memory_u32(address) = v; }
static void set_f32(uint32_t address, float v) { memcpy(recomp_memory(address, 4u), &v, 4u); }

bool recomp_hud_text_ready(void)
{
    if (!installed) return false;
    const uint16_t id = u16(GLYPHS + 2u * GLYPH_A);
    if (id == 0u) return false;
    const uint32_t slot = u32(SPRITE_RECORDS + 12u * id + 8u);
    return u32(SPRITE_SLOTS + 8u * slot) != 0u;
}

/* True while the frame's 2D list can take the run: the pass has begun and the
   sprite queue is not full. */
static bool frame_open(void)
{
    const uint32_t start = u32(COMMAND_START), put = u32(COMMAND_PUT);
    if (start == 0u || put < start) return false;
    return u32(SPRITE_PUT) < u32(SPRITE_CAPACITY);
}

/* Printable ASCII as itself, a newline as the engine's line break, and one '?'
   for anything else. '@' is the engine's escape prefix and would make it read
   past the end of the text, so it reads as '?'. A UTF-8 sequence is one '?'. */
static bool prepare(const char *text)
{
    size_t n = 0u;

    if (text == NULL || !installed) return false;
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0' && n < RECOMP_HUD_TEXT_CHARS - 1u; ++c) {
        uint8_t value = '?';
        if (*c == '\n') value = '\n';
        else if (*c >= 0x20u && *c <= 0x7eu && *c != '@') value = *c;
        else if (*c >= 0xc0u)
            while ((c[1] & 0xc0u) == 0x80u) ++c;
        *recomp_memory(text_buffer + (uint32_t)n, 1u) = value;
        ++n;
    }
    *recomp_memory(text_buffer + (uint32_t)n, 1u) = 0u;
    return n != 0u;
}

/* The engine's alignment byte: the low nibble places x, the high nibble y, and
   the high nibble 0 (the run's bottom at y) is what the help line uses. */
static uint8_t alignment_byte(unsigned align, unsigned valign)
{
    const unsigned x = align <= RECOMP_HUD_TEXT_RIGHT ? align : RECOMP_HUD_TEXT_LEFT;
    const unsigned y = valign == RECOMP_HUD_TEXT_MIDDLE ? 1u
                     : valign == RECOMP_HUD_TEXT_BOTTOM ? 0u : 2u;
    return (uint8_t)(x | y << 4);
}

static bool draw(int x, int y, unsigned align, unsigned valign, float scale, uint32_t colour)
{
    RecompFpuContext fpu;
    RecompRegisters registers;

    if (!recomp_hud_text_ready() || !frame_open()) return false;
    if (x < 0 || x > 0xffff || y < 0 || y > 0xffff) return false;

    memset(recomp_memory(descriptor, DESCRIPTOR_BYTES), 0, DESCRIPTOR_BYTES);
    set_u32(descriptor + 0x00u, text_buffer);
    set_f32(descriptor + 0x04u, 1.0f);
    set_f32(descriptor + 0x08u, 1.0f);
    set_f32(descriptor + 0x0cu, scale);
    set_f32(descriptor + 0x10u, scale);
    set_u16(descriptor + 0x14u, (uint16_t)x);
    set_u16(descriptor + 0x16u, (uint16_t)y);
    *recomp_memory(descriptor + 0x18u, 1u) = (uint8_t)SORT_KEY;
    *recomp_memory(descriptor + 0x19u, 1u) = alignment_byte(align, valign);

    /* The engine's x87 work and its registers are the caller's, not ours. A
       run's colour is the frame's sprite tint (0x00306390, which
       FUN_000692f0 writes and the 2D end resets to white), so put it back
       after the run. */
    const uint32_t tint = u32(TEXT_TINT);
    if (colour != 0u) set_u32(TEXT_TINT, colour);
    registers = recomp_runtime.registers;
    recomp_fpu_context_save(&fpu);
#ifdef RECOMP_DOA3_JP_BINDINGS
    recomp_runtime.registers.esi = descriptor;
    kernel_call_guest(TEXT_DRAW, NULL, 0u);
#else
    const uint32_t arguments[1] = {descriptor};
    kernel_call_guest(TEXT_DRAW, arguments, 1u);
#endif
    recomp_fpu_context_restore(&fpu);
    recomp_runtime.registers = registers;
    set_u32(TEXT_TINT, tint);
    return true;
}

static const RecompHudTextGuest guest = {prepare, draw};

void recomp_hud_text_install(void)
{
    if (installed) return;
    text_buffer = xbox_HeapAlloc(RECOMP_HUD_TEXT_CHARS, 4u);
    descriptor = xbox_HeapAlloc(DESCRIPTOR_BYTES, 4u);
    frame_mark = xbox_HeapAlloc(4u, 4u);
    if (text_buffer == 0u || descriptor == 0u || frame_mark == 0u) {
        fprintf(stderr, "recomp hud text: no guest memory for the text engine\n");
        return;
    }
    set_u32(frame_mark, 0xffffffffu);
    installed = true;
    recomp_hud_text_bind(&guest);
    fprintf(stderr, "recomp hud text: installed, %d characters a line\n", RECOMP_HUD_TEXT_CHARS);
}

/* The frame's 2D pass: the callbacks draw into the list the pass's flush reads,
   once per presented frame, and the pass's end clears what they queued. */
void recomp_hud_text_frame(RecompFunction original)
{
    if (installed && recomp_hud_text_has_draws() && frame_open()) {
        const uint32_t swaps = recomp_d3d_frame_adapter_swap_counter();
        if (swaps != u32(frame_mark)) {
            set_u32(frame_mark, swaps);
            recomp_hud_text_run_draws();
        }
    }
    original();
}
