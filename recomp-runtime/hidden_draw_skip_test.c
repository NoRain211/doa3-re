/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hidden_draw_skip.h"

#include <stdio.h>
#include <string.h>

RecompRuntime recomp_runtime;

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; \
} } while (0)

static bool hidden;
static bool hidden_source(void) { return hidden; }

/* Plays a lifted body: counts the call and returns with RET body_ret. */
static unsigned body_calls;
static uint32_t body_ret;
static void body(void)
{
    ++body_calls;
    recomp_runtime.registers.esp += 4u + body_ret;
}

/* The program_forwards*.c shape, through the macro. */
extern void sub_00012345_gen(void);
RECOMP_HIDDEN_DRAW_SKIP(00012345, 8u)

/* Stands in for the lifted body, with RET 8. */
void sub_00012345_gen(void)
{
    body_ret = 8u;
    body();
}

static void enter(uint32_t ret_bytes)
{
    memset(&recomp_runtime, 0, sizeof recomp_runtime);
    recomp_runtime.registers.esp = 0x00100000u;
    recomp_runtime.registers.eax = 0xaabbccddu;
    recomp_runtime.registers.ebx = 0x0b0b0b0bu;
    body_calls = 0u;
    body_ret = ret_bytes;
}

static void test_runs_body_unless_hidden(void)
{
    recomp_hidden_draw_skip_set_enabled(true);

    recomp_hidden_draw_skip_set_source(NULL);
    hidden = true;
    enter(4u);
    recomp_hidden_draw_skip_call(body, 4u);
    CHECK(body_calls == 1u);
    CHECK(recomp_runtime.registers.esp == 0x00100008u);

    recomp_hidden_draw_skip_set_source(hidden_source);
    hidden = false;
    enter(4u);
    recomp_hidden_draw_skip_call(body, 4u);
    CHECK(body_calls == 1u);
    CHECK(recomp_runtime.registers.esp == 0x00100008u);
}

static void test_skip_pops_exact_ret_n(void)
{
    static const uint32_t rets[] = {0u, 4u, 8u, 12u, 0x18u};
    const uint64_t before = recomp_hidden_draw_skip_count();

    recomp_hidden_draw_skip_set_enabled(true);
    recomp_hidden_draw_skip_set_source(hidden_source);
    hidden = true;
    for (size_t i = 0u; i < sizeof rets / sizeof rets[0]; ++i) {
        enter(rets[i]);
        recomp_hidden_draw_skip_call(body, rets[i]);
        CHECK(body_calls == 0u);
        CHECK(recomp_runtime.registers.esp == 0x00100000u + 4u + rets[i]);
        /* A skip touches nothing but ESP. */
        CHECK(recomp_runtime.registers.eax == 0xaabbccddu);
        CHECK(recomp_runtime.registers.ebx == 0x0b0b0b0bu);
    }
    CHECK(recomp_hidden_draw_skip_count() == before + 5u);
}

static void test_disabled_never_skips(void)
{
    const uint64_t before = recomp_hidden_draw_skip_count();

    recomp_hidden_draw_skip_set_source(hidden_source);
    hidden = true;
    recomp_hidden_draw_skip_set_enabled(false);
    CHECK(!recomp_hidden_draw_skip_enabled());
    enter(4u);
    recomp_hidden_draw_skip_call(body, 4u);
    CHECK(body_calls == 1u);
    CHECK(recomp_runtime.registers.esp == 0x00100008u);
    CHECK(recomp_hidden_draw_skip_count() == before);
    recomp_hidden_draw_skip_set_enabled(true);
}

static void test_macro_wrapper(void)
{
    recomp_hidden_draw_skip_set_enabled(true);
    recomp_hidden_draw_skip_set_source(hidden_source);

    hidden = false;
    enter(0u);
    sub_00012345();
    CHECK(body_calls == 1u);
    CHECK(recomp_runtime.registers.esp == 0x0010000cu);

    hidden = true;
    enter(0u);
    sub_00012345();
    CHECK(body_calls == 0u);
    CHECK(recomp_runtime.registers.esp == 0x0010000cu);
}

int main(int argc, char **argv)
{
    /* ctest runs "env-off" with RECOMP_NETPLAY_SKIP_HIDDEN_DRAWS=0 set and
       the default run with it unset; both read it before any override. */
    if (argc > 1 && strcmp(argv[1], "env-off") == 0) {
        CHECK(!recomp_hidden_draw_skip_enabled());
    } else {
        CHECK(recomp_hidden_draw_skip_enabled());
        test_runs_body_unless_hidden();
        test_skip_pops_exact_ret_n();
        test_disabled_never_skips();
        test_macro_wrapper();
    }
    if (failures != 0) return 1;
    printf("hidden_draw_skip: all passed\n");
    return 0;
}
