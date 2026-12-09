/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Shared guest-RAM runtime and fixture harness for hand-decompiled unit test
   executables, ported from DOA2U (#483) without its game fixtures. Provides
   the 64 MiB guest RAM backing store, the recomp_memory* entry points, typed
   RAM accessors, bit-exact and any-NaN float comparisons, a register fixture,
   and a guest call log fed by a mock recomp_dispatch_indirect_site, so each
   test file defines only its own call mocks and cases. Include it from
   exactly one translation unit: it defines the runtime globals. */
#ifndef RECOMP_GAME_DECOMP_TEST_HARNESS_H
#define RECOMP_GAME_DECOMP_TEST_HARNESS_H

#include "runtime.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

RecompRuntime recomp_runtime;
uint8_t *recomp_fast_ram;
static uint8_t *test_ram;

static inline uint32_t test_phys_addr(uint32_t address)
{
    return address & (RECOMP_XBOX_RAM_SIZE - 1u);
}

uint8_t *recomp_memory(uint32_t address, size_t width)
{
    const uint32_t off = test_phys_addr(address);

    if (test_ram == NULL || width > RECOMP_XBOX_RAM_SIZE - off) abort();
    return test_ram + off;
}

uint32_t *recomp_memory_u32_checked(uint32_t address)
{
    return (uint32_t *)(void *)recomp_memory(address, sizeof(uint32_t));
}

void recomp_guest_memcpy(uint32_t dst, uint32_t src, size_t size)
{
    memmove(recomp_memory(dst, size), recomp_memory(src, size), size);
}

void recomp_guest_memset(uint32_t dst, int value, size_t size)
{
    memset(recomp_memory(dst, size), value, size);
}

void recomp_guest_load(void *dst, uint32_t src, size_t size)
{
    memcpy(dst, recomp_memory(src, size), size);
}

void recomp_guest_store(uint32_t dst, const void *src, size_t size)
{
    memcpy(recomp_memory(dst, size), src, size);
}

/* ---- Typed guest RAM helpers -------------------------------------------- */

static inline void test_write_f32(uint32_t a, float v)
{
    memcpy(recomp_memory(a, 4u), &v, 4u);
}

static inline float test_read_f32(uint32_t a)
{
    float v;

    memcpy(&v, recomp_memory(a, 4u), 4u);
    return v;
}

static inline void test_write_u32(uint32_t a, uint32_t v)
{
    memcpy(recomp_memory(a, 4u), &v, 4u);
}

static inline uint32_t test_read_u32(uint32_t a)
{
    uint32_t v;

    memcpy(&v, recomp_memory(a, 4u), 4u);
    return v;
}

static inline void test_write_u16(uint32_t a, uint16_t v)
{
    memcpy(recomp_memory(a, 2u), &v, 2u);
}

static inline uint16_t test_read_u16(uint32_t a)
{
    uint16_t v;

    memcpy(&v, recomp_memory(a, 2u), 2u);
    return v;
}

static inline void test_write_u8(uint32_t a, uint8_t v)
{
    *recomp_memory(a, 1u) = v;
}

static inline uint8_t test_read_u8(uint32_t a)
{
    return *recomp_memory(a, 1u);
}

static inline void test_fill(uint32_t a, uint8_t value, size_t size)
{
    memset(recomp_memory(a, size), value, size);
}

static inline uint32_t test_f32_bits(float v)
{
    uint32_t b;

    memcpy(&b, &v, 4u);
    return b;
}

static inline uint64_t test_f64_bits(double v)
{
    uint64_t b;

    memcpy(&b, &v, 8u);
    return b;
}

static inline float test_bits_f32(uint32_t b)
{
    float v;

    memcpy(&v, &b, 4u);
    return v;
}

/* Exact bit-pattern float/double compares (distinguishes NaN payloads). */
static inline bool test_same_f32_bits(float a, float b)
{
    return test_f32_bits(a) == test_f32_bits(b);
}

static inline bool test_same_f64_bits(double a, double b)
{
    return test_f64_bits(a) == test_f64_bits(b);
}

/* Bit-exact for finite/infinite/zero; treats any two NaNs as equal. */
static inline bool test_same_f32_any_nan(float a, float b)
{
    return (isnan(a) && isnan(b)) || test_f32_bits(a) == test_f32_bits(b);
}

static inline void test_write_vec(uint32_t a, const float *v, unsigned n)
{
    for (unsigned i = 0u; i < n; ++i) test_write_f32(a + i * 4u, v[i]);
}

static inline void test_write_vec4(uint32_t a, float x, float y, float z,
    float w)
{
    test_write_f32(a, x);
    test_write_f32(a + 4u, y);
    test_write_f32(a + 8u, z);
    test_write_f32(a + 12u, w);
}

static inline bool test_vec_bits_is(uint32_t a, const float *v, unsigned n)
{
    return memcmp(recomp_memory(a, n * 4u), v, n * 4u) == 0;
}

static inline bool test_vec3_any_nan_is(uint32_t a, float x, float y, float z)
{
    return test_same_f32_any_nan(test_read_f32(a), x) &&
        test_same_f32_any_nan(test_read_f32(a + 4u), y) &&
        test_same_f32_any_nan(test_read_f32(a + 8u), z);
}

static inline void test_mat_write(uint32_t a, const float m[16])
{
    memcpy(recomp_memory(a, 64u), m, 64u);
}

static inline void test_mat_translate(uint32_t a, float x, float y, float z)
{
    const float m[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        x, y, z, 1.0f,
    };

    test_mat_write(a, m);
}

static inline void test_mat_identity(uint32_t a)
{
    test_mat_translate(a, 0.0f, 0.0f, 0.0f);
}

static inline void test_x87_push(double v)
{
    recomp_runtime.fpu_top = (recomp_runtime.fpu_top - 1u) & 7u;
    recomp_runtime.fpu_stack[recomp_runtime.fpu_top] = v;
}

/* ---- Register fixture --------------------------------------------------- */

#define TEST_FIX_ESP 0x00100100u
#define TEST_FIX_EAX 0xaabbccddu
#define TEST_FIX_ECX 0x0c0c0c0cu
#define TEST_FIX_EDX 0x0d0d0d0du
#define TEST_FIX_EBX 0x0b0b0b0bu
#define TEST_FIX_ESI 0x05050505u
#define TEST_FIX_EDI 0x0e0e0e0eu
#define TEST_FIX_EBP 0x11223344u

static inline void test_reset_regs(uint16_t control_word)
{
    memset(&recomp_runtime, 0, sizeof recomp_runtime);
    recomp_runtime.registers.esp = TEST_FIX_ESP;
    recomp_runtime.registers.eax = TEST_FIX_EAX;
    recomp_runtime.registers.ecx = TEST_FIX_ECX;
    recomp_runtime.registers.edx = TEST_FIX_EDX;
    recomp_runtime.registers.ebx = TEST_FIX_EBX;
    recomp_runtime.registers.esi = TEST_FIX_ESI;
    recomp_runtime.registers.edi = TEST_FIX_EDI;
    recomp_runtime.registers.ebp = TEST_FIX_EBP;
    recomp_runtime.fpu_control_word = control_word;
    test_fill(TEST_FIX_ESP - 0x100u, 0xa5u, 0x200u);
}

/* After a cdecl RET from a function entered at TEST_FIX_ESP: EAX/ECX/EDX as
   given, the return address popped and callee-saved registers untouched. */
static inline bool test_regs_are(uint32_t eax, uint32_t ecx, uint32_t edx)
{
    return recomp_runtime.registers.eax == eax &&
        recomp_runtime.registers.ecx == ecx &&
        recomp_runtime.registers.edx == edx &&
        recomp_runtime.registers.esp == TEST_FIX_ESP + 4u &&
        recomp_runtime.registers.ebx == TEST_FIX_EBX &&
        recomp_runtime.registers.esi == TEST_FIX_ESI &&
        recomp_runtime.registers.edi == TEST_FIX_EDI &&
        recomp_runtime.registers.ebp == TEST_FIX_EBP;
}

static inline uint32_t test_with_ah(uint32_t eax, uint32_t ah)
{
    return (eax & 0xffff00ffu) | (ah << 8);
}

#define TEST_CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __func__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); return 0; \
} } while (0)

/* ---- Guest call log ----------------------------------------------------- */

typedef struct TestCall {
    uint32_t addr, esp, ret;
    uint32_t eax, ecx, edx, ebx, esi, edi, ebp;
    uint32_t arg[6];
} TestCall;

#define TEST_MAX_CALLS 2048u
static TestCall test_calls[TEST_MAX_CALLS];
static unsigned test_ncalls;

/* Records a call as the callee sees it on entry: return address at ESP, the
   arguments above it. */
static inline TestCall *test_log_call(uint32_t address)
{
    const RecompRegisters *const r = &recomp_runtime.registers;
    const uint32_t sp = r->esp;
    TestCall *c;

    if (test_ncalls >= TEST_MAX_CALLS) return NULL;
    c = &test_calls[test_ncalls++];
    c->addr = address;
    c->esp = sp;
    c->ret = test_read_u32(sp);
    c->eax = r->eax; c->ecx = r->ecx; c->edx = r->edx; c->ebx = r->ebx;
    c->esi = r->esi; c->edi = r->edi; c->ebp = r->ebp;
    for (unsigned i = 0u; i < 6u; ++i) {
        c->arg[i] = test_read_u32(sp + 4u + 4u * i);
    }
    return c;
}

static inline unsigned test_count_calls(uint32_t addr)
{
    unsigned n = 0u;

    for (unsigned i = 0u; i < test_ncalls; ++i) n += test_calls[i].addr == addr;
    return n;
}

static inline const TestCall *test_nth_call(uint32_t addr, unsigned nth)
{
    for (unsigned i = 0u; i < test_ncalls; ++i) {
        if (test_calls[i].addr == addr && nth-- == 0u) return &test_calls[i];
    }
    return NULL;
}

/* Guest calls made through kernel_call_guest_at land here: logged, then
   handed to the test's mock (which plays the callee, RET N included). */
static void (*test_dispatch_mock)(uint32_t address);

void recomp_dispatch_indirect_site(uint32_t guest_address, uint32_t saved_esp,
    const char *member, int line)
{
    (void)saved_esp;
    (void)member;
    (void)line;
    test_log_call(guest_address);
    if (test_dispatch_mock != NULL) test_dispatch_mock(guest_address);
}

/* Runs `suite` once with recomp_memory's slow path and once with the inline
   fast-RAM path, as the runner switches between them. */
static inline int test_run_ram_modes(int (*suite)(void), const char *label)
{
    test_ram = (uint8_t *)calloc(1u, RECOMP_XBOX_RAM_SIZE);
    if (test_ram == NULL) {
        fprintf(stderr, "%s: failed to allocate guest RAM\n", label);
        return 1;
    }
    for (int fast = 0; fast < 2; ++fast) {
        memset(test_ram, 0, RECOMP_XBOX_RAM_SIZE);
        recomp_fast_ram = fast ? test_ram : NULL;
        test_ncalls = 0u;
        if (!suite()) {
            fprintf(stderr, "%s: failed (fast_ram=%d)\n", label, fast);
            free(test_ram);
            test_ram = NULL;
            recomp_fast_ram = NULL;
            return 1;
        }
    }
    free(test_ram);
    test_ram = NULL;
    recomp_fast_ram = NULL;
    printf("%s: all passed\n", label);
    return 0;
}

#endif
