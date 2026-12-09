/* SPDX-License-Identifier: GPL-3.0-or-later */
/* game_decomp_abi.h marshalling and game_decomp_test_harness.h comparisons. */
#include "game_decomp_abi.h"
#include "game_decomp_test_harness.h"

#define CALLEE 0x00045670u
#define RETURN 0x00012345u

/* Plays a stdcall callee with RET 8 that returns ECX + EDX + arg0. */
static void mock_callee(uint32_t address)
{
    RecompRegisters *const r = &recomp_runtime.registers;

    if (address != CALLEE) return;
    r->eax = r->ecx + r->edx + test_read_u32(r->esp + 4u);
    r->esp += 4u + 8u;
}

static int test_ram_helpers(void)
{
    const float in[4] = {1.0f, -2.5f, 3.25f, 0.0f};
    float out[4];

    game_guest_write_u32(0x00200000u, 0xdeadbeefu);
    game_guest_write_u16(0x00200004u, 0x1234u);
    game_guest_write_u8(0x00200006u, 0x56u);
    game_guest_write_f32(0x00200008u, -0.75f);
    TEST_CHECK(test_read_u32(0x00200000u) == 0xdeadbeefu, "u32");
    TEST_CHECK(game_guest_read_u16(0x00200004u) == 0x1234u, "u16");
    TEST_CHECK(game_guest_read_u8(0x00200006u) == 0x56u, "u8");
    TEST_CHECK(test_same_f32_bits(game_guest_read_f32(0x00200008u), -0.75f), "f32");
    /* The cached and physical aliases reach the same RAM. */
    TEST_CHECK(game_guest_read_u32(0x80200000u) == 0xdeadbeefu, "cached alias");
    TEST_CHECK(game_guest_read_u32(0xf0200000u) == 0xdeadbeefu, "physical alias");

    game_guest_write_vec4(0x00200010u, in);
    game_guest_read_vec4(0x00200010u, out);
    TEST_CHECK(memcmp(in, out, sizeof in) == 0, "vec4 round trip");
    game_guest_write_vec4(0x00200020u, in);
    game_guest_vec4_op(0x00200030u, 0x00200010u, 0x00200020u, false);
    TEST_CHECK(test_vec3_any_nan_is(0x00200030u, 2.0f, -5.0f, 6.5f), "vec4 add");
    game_guest_vec4_op(0x00200030u, 0x00200010u, 0x00200020u, true);
    TEST_CHECK(test_vec3_any_nan_is(0x00200030u, 0.0f, 0.0f, 0.0f), "vec4 sub");
    game_guest_add_f32(0x00200040u, 0x00200010u, 0x00200014u);
    TEST_CHECK(test_read_f32(0x00200040u) == -1.5f, "add f32");
    game_guest_sub_f32(0x00200040u, 0x00200010u, 0x00200014u);
    TEST_CHECK(test_read_f32(0x00200040u) == 3.5f, "sub f32");
    game_guest_inc_f32(0x00200040u, 0.5f);
    game_guest_dec_f32(0x00200040u, 2.0f);
    TEST_CHECK(test_read_f32(0x00200040u) == 2.0f, "inc/dec f32");
    return 1;
}

static int test_flags_and_conversions(void)
{
    const float quiet = test_bits_f32(0x7fc00001u);

    TEST_CHECK(game_ucomiss_ah(1.0f, 2.0f) == 0x03u, "below");
    TEST_CHECK(game_ucomiss_ah(2.0f, 1.0f) == 0x02u, "above");
    TEST_CHECK(game_ucomiss_ah(1.0f, 1.0f) == 0x42u, "equal");
    TEST_CHECK(game_ucomiss_ah(quiet, 1.0f) == 0x47u, "unordered");
    TEST_CHECK(game_set_ah(0x11223344u, 0x47u) == test_with_ah(0x11223344u, 0x47u), "set ah");
    TEST_CHECK(game_set_low8(0x11223344u, 0x1ffu) == 0x112233ffu, "low8");
    TEST_CHECK(game_set_low16(0x11223344u, 0x1abcdu) == 0x1122abcdu, "low16");
    TEST_CHECK(game_cvttss2si(-1.9f) == -1, "truncate toward zero");
    TEST_CHECK(game_cvttss2si(2147483648.0f) == INT32_MIN, "overflow");
    TEST_CHECK(game_cvttss2si(-2147483648.0f) == INT32_MIN, "lowest exact");
    TEST_CHECK(game_cvttss2si(quiet) == INT32_MIN, "nan");
    TEST_CHECK(game_f32_to_bits(game_bits_to_f32(0x7fc00001u)) == 0x7fc00001u, "nan payload");
    TEST_CHECK(game_sqrt_refined(0.0f) == 0.0f, "sqrt zero");
    TEST_CHECK(fabsf(game_sqrt_refined(16.0f) - 4.0f) < 1e-3f, "sqrt 16");
    TEST_CHECK(fabsf(game_rsqrt_refined(4.0f) - 0.5f) < 1e-4f, "rsqrt 4");
    return 1;
}

static int test_x87_stack(void)
{
    test_reset_regs(0x037fu);
    game_x87_push(1.0);
    game_x87_push(2.0);
    TEST_CHECK(recomp_runtime.fpu_top == 6u, "push wraps below 0");
    TEST_CHECK(game_x87_st0() == 2.0, "st0");
    game_x87_set_st0(3.0);
    TEST_CHECK(game_x87_fcomip_pop2(), "fcomip 3 > 1");
    TEST_CHECK(recomp_runtime.fpu_top == 0u, "pop2");
    game_x87_push(0.1);
    game_x87_fstp_f32(0x00200050u);
    TEST_CHECK(test_same_f32_bits(test_read_f32(0x00200050u), 0.1f), "fstp rounds to f32");
    TEST_CHECK(recomp_runtime.fpu_top == 0u, "fstp pops");
    test_x87_push(5.0);
    TEST_CHECK(game_x87_pop() == 5.0 && recomp_runtime.fpu_top == 0u, "harness push");
    return 1;
}

static int test_stack_and_calls(void)
{
    const uint32_t args[2] = {0x100u, 0x200u};
    const TestCall *call;
    uint32_t result;

    test_reset_regs(0x037fu);
    game_guest_push32(0xcafef00du);
    TEST_CHECK(recomp_runtime.registers.esp == TEST_FIX_ESP - 4u, "push esp");
    TEST_CHECK(game_guest_pop32() == 0xcafef00du, "pop value");
    TEST_CHECK(recomp_runtime.registers.esp == TEST_FIX_ESP, "pop esp");

    /* game_call_from: ECX/EDX set, args pushed last-first under the return
       address, EAX returned and ESP restored whatever the callee popped. */
    test_dispatch_mock = mock_callee;
    test_ncalls = 0u;
    result = game_call_from(RETURN, 0x00100400u, CALLEE, 1u, 2u, args, 2u);
    TEST_CHECK(result == 0x103u, "eax %#x", result);
    TEST_CHECK(recomp_runtime.registers.esp == TEST_FIX_ESP, "esp restored");
    call = test_nth_call(CALLEE, 0u);
    TEST_CHECK(call != NULL && test_count_calls(CALLEE) == 1u, "logged once");
    TEST_CHECK(call->esp == 0x00100400u - 12u, "callee esp %#x", call->esp);
    TEST_CHECK(call->ret == RETURN, "return address");
    TEST_CHECK(call->arg[0] == 0x100u && call->arg[1] == 0x200u, "argument order");
    TEST_CHECK(call->ecx == 1u && call->edx == 2u, "ecx/edx");
    TEST_CHECK(call->ebx == TEST_FIX_EBX && call->ebp == TEST_FIX_EBP, "callee-saved");

    /* game_call_arg1 leaves ESP where the callee's RET put it back. */
    test_reset_regs(0x037fu);
    game_call_arg1(0x00100400u, RETURN, CALLEE, 7u);
    TEST_CHECK(recomp_runtime.registers.esp == 0x00100400u, "call_at esp");
    TEST_CHECK(recomp_runtime.registers.eax == TEST_FIX_ECX + TEST_FIX_EDX + 7u, "call_at eax");

    /* kernel_arg / game_kernel_arg_f32 read past the return address. */
    test_reset_regs(0x037fu);
    test_write_f32(TEST_FIX_ESP + 8u, 1.5f);
    TEST_CHECK(game_kernel_arg_f32(2u) == 1.5f, "arg f32");

    /* test_regs_are describes a cdecl RET from the fixture. */
    recomp_runtime.registers.esp += 4u;
    TEST_CHECK(test_regs_are(TEST_FIX_EAX, TEST_FIX_ECX, TEST_FIX_EDX), "regs after ret");
    recomp_runtime.registers.esi ^= 1u;
    TEST_CHECK(!test_regs_are(TEST_FIX_EAX, TEST_FIX_ECX, TEST_FIX_EDX), "clobber seen");
    test_dispatch_mock = NULL;
    return 1;
}

static int test_compares(void)
{
    const float qnan = test_bits_f32(0x7fc00000u);
    const float payload = test_bits_f32(0x7fc00001u);

    TEST_CHECK(!test_same_f32_bits(qnan, payload), "bits see payload");
    TEST_CHECK(test_same_f32_any_nan(qnan, payload), "any nan");
    TEST_CHECK(!test_same_f32_bits(0.0f, -0.0f), "signed zero");
    TEST_CHECK(!test_same_f32_any_nan(0.0f, -0.0f), "signed zero any nan");
    TEST_CHECK(test_same_f64_bits(1.0, 1.0) && !test_same_f64_bits(0.0, -0.0), "f64");
    test_mat_translate(0x00200100u, 1.0f, 2.0f, 3.0f);
    TEST_CHECK(test_read_f32(0x00200100u + 48u) == 1.0f && test_read_f32(0x00200100u + 60u) == 1.0f,
        "translate row");
    test_write_u16(0x00200200u, 0xbeefu);
    test_write_u8(0x00200202u, 0x7fu);
    TEST_CHECK(test_read_u16(0x00200200u) == 0xbeefu && test_read_u8(0x00200202u) == 0x7fu, "u16/u8");
    {
        const float v[3] = {1.0f, 2.0f, 3.0f};
        test_write_vec(0x00200300u, v, 3u);
        TEST_CHECK(test_vec_bits_is(0x00200300u, v, 3u), "vec bits");
    }
    return 1;
}

static int suite(void)
{
    return test_ram_helpers() && test_flags_and_conversions() &&
        test_x87_stack() && test_stack_and_calls() && test_compares();
}

int main(void)
{
    return test_run_ram_modes(suite, "game_decomp_harness");
}
