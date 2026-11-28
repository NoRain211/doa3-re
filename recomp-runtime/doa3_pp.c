/* DOA3++ 1.46a, a mod of the Japan 3.1 XBE, writes one routine over a debug
   path string in .rdata and calls it from 0x000A9301, where Japan 3.1 clears
   the fighter's word at 0x009B2858. The lifter takes .rdata as data, so the
   routine is written here: a fighter in action 0x423E or 0x4241 keeps half
   the word instead. */
#include "doa3_pp.h"
#include "kernel_abi.h"

enum {
    PP_FIGHTER_ACTION = 0x0059cf86u, /* Japan fighter array 0x0059CF58 + 0x2E */
    PP_FIGHTER_STRIDE = 0x68u,
    PP_FIGHTER_WORDS = 0x009b2858u
};

void recomp_doa3_pp_keep_half(void)
{
    uint32_t index = recomp_runtime.registers.edi;
    uint32_t action = *recomp_memory_u16(PP_FIGHTER_ACTION + index * PP_FIGHTER_STRIDE);
    uint16_t *word = recomp_memory_u16(PP_FIGHTER_WORDS + index * 2u);
    uint32_t value = (action == 0x423eu || action == 0x4241u) ? *word >> 1 : 0u;

    *word = (uint16_t)value;
    /* The mod's routine leaves these in its scratch registers. */
    recomp_runtime.registers.ecx = value;
    recomp_runtime.registers.edx = index * 2u;
    kernel_return_caller_cleanup(action);
}
