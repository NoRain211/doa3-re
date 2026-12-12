/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Shared guest-ABI primitives for hand-decompiled game_*.c modules, ported
   from DOA2U (#483) without its game addresses: recomp_types.h macro hygiene,
   typed guest RAM loads and stores, x86 register, stack and call helpers,
   SSE UCOMISS/LAHF and CVTTSS2SI semantics, Intel RSQRTSS Newton refinement
   and x87 stack helpers. Game addresses belong in the module that uses them. */
#ifndef RECOMP_GAME_DECOMP_ABI_H
#define RECOMP_GAME_DECOMP_ABI_H

#include "kernel_abi.h"
#include "recomp_types.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* recomp_types.h maps guest register names onto recomp_runtime.registers and
   redirects memcpy/memset to guest-memory copies for generated code. Drop
   both sets once here so every hand-decompiled module uses standard C names. */
#undef memcpy
#undef memset
#undef eax
#undef ecx
#undef edx
#undef ebx
#undef esi
#undef edi
#undef esp
#undef ebp
#undef g_esp
#undef g_ebp
#undef g_seh_ebp

/* ---- Guest RAM helpers -------------------------------------------------- */

/* Inline flat RAM path when available; recomp_memory otherwise, so watches,
   access logs and pending device writes still see the access. */
static inline uint8_t *game_guest_memory(uint32_t address, size_t width)
{
    uint8_t *ram = recomp_memory_ram(address, width);

    return ram != NULL ? ram : recomp_memory(address, width);
}

static inline uint32_t game_guest_read_u32(uint32_t address)
{
    return *recomp_memory_u32(address);
}

static inline uint16_t game_guest_read_u16(uint32_t address)
{
    uint16_t value;

    memcpy(&value, game_guest_memory(address, sizeof value), sizeof value);
    return value;
}

static inline uint8_t game_guest_read_u8(uint32_t address)
{
    return *game_guest_memory(address, 1u);
}

static inline float game_guest_read_f32(uint32_t address)
{
    float value;

    memcpy(&value, game_guest_memory(address, sizeof value), sizeof value);
    return value;
}

static inline void game_guest_write_u32(uint32_t address, uint32_t value)
{
    *recomp_memory_u32(address) = value;
}

static inline void game_guest_write_u16(uint32_t address, uint16_t value)
{
    memcpy(game_guest_memory(address, sizeof value), &value, sizeof value);
}

static inline void game_guest_write_u8(uint32_t address, uint8_t value)
{
    *game_guest_memory(address, 1u) = value;
}

static inline void game_guest_write_f32(uint32_t address, float value)
{
    memcpy(game_guest_memory(address, sizeof value), &value, sizeof value);
}

static inline void game_guest_read_vec4(uint32_t address, float out[4])
{
    memcpy(out, game_guest_memory(address, 4u * sizeof(float)),
        4u * sizeof(float));
}

static inline void game_guest_write_vec4(uint32_t address, const float in[4])
{
    memcpy(game_guest_memory(address, 4u * sizeof(float)), in,
        4u * sizeof(float));
}

static inline void game_guest_add_f32(uint32_t out, uint32_t first,
    uint32_t second)
{
    game_guest_write_f32(out,
        game_guest_read_f32(first) + game_guest_read_f32(second));
}

static inline void game_guest_sub_f32(uint32_t out, uint32_t first,
    uint32_t second)
{
    game_guest_write_f32(out,
        game_guest_read_f32(first) - game_guest_read_f32(second));
}

static inline void game_guest_inc_f32(uint32_t address, float delta)
{
    game_guest_write_f32(address, game_guest_read_f32(address) + delta);
}

static inline void game_guest_dec_f32(uint32_t address, float delta)
{
    game_guest_write_f32(address, game_guest_read_f32(address) - delta);
}

static inline void game_guest_vec4_op(uint32_t out, uint32_t a, uint32_t b,
    bool subtract)
{
    float va[4], vb[4], vr[4];

    game_guest_read_vec4(a, va);
    game_guest_read_vec4(b, vb);
    for (unsigned i = 0u; i < 4u; ++i) {
        vr[i] = subtract ? va[i] - vb[i] : va[i] + vb[i];
    }
    game_guest_write_vec4(out, vr);
}

/* ---- Float bit casts, x86 flags & CVTTSS2SI ----------------------------- */

static inline uint32_t game_f32_to_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static inline float game_bits_to_f32(uint32_t bits)
{
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static inline float game_kernel_arg_f32(unsigned index)
{
    return game_bits_to_f32(kernel_arg(index));
}

static inline uint32_t game_set_low8(uint32_t reg, uint32_t value)
{
    return (reg & 0xffffff00u) | (value & 0xffu);
}

static inline uint32_t game_set_low16(uint32_t reg, uint32_t value)
{
    return (reg & 0xffff0000u) | (value & 0xffffu);
}

/* AH after UCOMISS left, right; LAHF: bit 1 always set (0x02), ZF=0x40,
   PF=0x04, CF=0x01. Unordered (NaN) sets ZF|PF|CF -> 0x47. */
static inline uint32_t game_ucomiss_ah(float left, float right)
{
    if (!(left == left) || !(right == right)) return 0x47u;
    if (left == right) return 0x42u;
    return left < right ? 0x03u : 0x02u;
}

static inline uint32_t game_set_ah(uint32_t eax, uint32_t ah)
{
    return (eax & 0xffff00ffu) | ((ah & 0xffu) << 8);
}

/* x86 CVTTSS2SI: truncates finite floats in [-2^31, 2^31) to int32_t; returns
   0x80000000 (INT32_MIN) for NaN or out-of-range inputs without C UB. */
static inline int32_t game_cvttss2si(float value)
{
    if (!(value >= -2147483648.0f && value < 2147483648.0f)) return INT32_MIN;
    return (int32_t)value;
}

/* ---- Intel RSQRTSS Newton refinement ------------------------------------ */

/* One Newton step on RSQRTSS, in DOA2U fast_rsqrt's (0x282f50) order:
   1.5 * e - 0.5 * (x * e^3). Check a DOA3 routine's order before reusing it. */
static inline float game_rsqrt_refined(float value)
{
    const float estimate = recomp_rsqrtss(value);
    const float cube = value * estimate * estimate * estimate;
    const float correction = cube * 0.5f;
    const float scaled = estimate * 1.5f;

    return scaled - correction;
}

static inline float game_sqrt_refined(float value)
{
    if (value == 0.0f) return 0.0f;
    return game_rsqrt_refined(value) * value;
}

/* ---- x87 & guest stack / call helpers ----------------------------------- */

static inline double game_x87_st0(void)
{
    return recomp_runtime.fpu_stack[recomp_runtime.fpu_top];
}

static inline void game_x87_set_st0(double value)
{
    recomp_runtime.fpu_stack[recomp_runtime.fpu_top] = value;
}

static inline void game_x87_push(double value)
{
    const uint32_t top = (recomp_runtime.fpu_top + 7u) & 7u;

    recomp_runtime.fpu_top = top;
    recomp_runtime.fpu_stack[top] = value;
}

static inline double game_x87_pop(void)
{
    const double value = recomp_runtime.fpu_stack[recomp_runtime.fpu_top];

    recomp_runtime.fpu_top = (recomp_runtime.fpu_top + 1u) & 7u;
    return value;
}

static inline void game_x87_fstp_f32(uint32_t address)
{
    game_guest_write_f32(address, (float)game_x87_pop());
}

/* FCOMIP ST(0), ST(1); FSTP ST(0): pops both operands, returns ST(0) > ST(1). */
static inline bool game_x87_fcomip_pop2(void)
{
    const double st0 = game_x87_st0();
    const double st1 = recomp_runtime.fpu_stack[(recomp_runtime.fpu_top + 1u) & 7u];

    recomp_runtime.fpu_top = (recomp_runtime.fpu_top + 2u) & 7u;
    return st0 > st1;
}

static inline void game_guest_push32(uint32_t value)
{
    recomp_runtime.registers.esp -= 4u;
    game_guest_write_u32(recomp_runtime.registers.esp, value);
}

static inline uint32_t game_guest_pop32(void)
{
    const uint32_t value = game_guest_read_u32(recomp_runtime.registers.esp);

    recomp_runtime.registers.esp += 4u;
    return value;
}

/* CALL target with arguments already pushed onto the guest stack. */
static inline void game_call_pushed(uint32_t return_address, uint32_t target)
{
    kernel_call_guest_at(return_address, target, NULL, 0u);
}

/* CALL target with ESP set to `esp` before pushing `arguments[0..count-1]`. */
static inline void game_call_at(uint32_t esp, uint32_t return_address,
    uint32_t target, const uint32_t *arguments, unsigned count)
{
    recomp_runtime.registers.esp = esp;
    kernel_call_guest_at(return_address, target, arguments, count);
}

static inline void game_call_arg1(uint32_t esp, uint32_t return_address,
    uint32_t target, uint32_t argument)
{
    game_call_at(esp, return_address, target, &argument, 1u);
}

/* CALL with explicit stack/ECX/EDX, restoring ESP afterwards and returning EAX. */
static inline uint32_t game_call_from(uint32_t return_address,
    uint32_t stack, uint32_t target, uint32_t ecx, uint32_t edx,
    const uint32_t *arguments, unsigned count)
{
    const uint32_t saved = recomp_runtime.registers.esp;
    uint32_t result;

    recomp_runtime.registers.esp = stack;
    recomp_runtime.registers.ecx = ecx;
    recomp_runtime.registers.edx = edx;
    kernel_call_guest_at(return_address, target, arguments, count);
    result = recomp_runtime.registers.eax;
    recomp_runtime.registers.esp = saved;
    return result;
}

#endif
