#include "d3d_boot_programs.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Synthetic blocks only: one header word (count << 16 | 0x2078), then count
   instructions whose word 3 carries the end bit on the last one only. */
static void write_block(uint32_t *block, uint32_t count)
{
    block[0] = (count << 16u) | 0x2078u;
    for (uint32_t i = 0u; i < count; ++i) {
        block[1u + i * 4u] = 0u;
        block[1u + i * 4u + 1u] = 0x00010000u + i;
        block[1u + i * 4u + 2u] = 0x00020000u + i;
        block[1u + i * 4u + 3u] = 0xfff00000u | (i * 4u) | (i + 1u == count ? 1u : 0u);
    }
}

static int expect(const char *label, bool condition)
{
    if (condition) return 1;
    fprintf(stderr, "FAIL %s\n", label);
    return 0;
}

int main(void)
{
    uint32_t block[1u + RECOMP_D3D_PROGRAM_TOKENS * 4u];
    RecompD3dBootProgram program;
    int passed = 1;

    write_block(block, 3u);
    memset(&program, 0, sizeof program);
    passed &= expect("a matching block is copied",
        recomp_d3d_boot_program_read(block, 3u, 0x112u, &program) &&
        program.fvf == 0x112u && program.count == 3u &&
        memcmp(program.tokens, block + 1u, 3u * 16u) == 0);

    /* A rejected block leaves the caller's program as it was. */
    RecompD3dBootProgram untouched = program;
    untouched.count = 99u;

    block[0] = (3u << 16u) | 0x2079u;
    passed &= expect("a wrong tag is skipped",
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, &untouched) &&
        untouched.count == 99u);

    write_block(block, 3u);
    block[0] = (4u << 16u) | 0x2078u;
    passed &= expect("a count header that disagrees is skipped",
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, &untouched));

    write_block(block, 3u);
    block[1u + 2u * 4u + 3u] &= ~1u;
    passed &= expect("a missing end bit is skipped",
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, &untouched));

    write_block(block, 3u);
    block[1u + 3u] |= 1u;
    passed &= expect("an early end bit is skipped",
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, &untouched));

    write_block(block, 3u);
    block[1u + 1u * 4u + 3u] |= 2u;
    passed &= expect("a second end bit is skipped",
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, &untouched));

    write_block(block, 3u);
    passed &= expect("zero instructions is skipped",
        !recomp_d3d_boot_program_read(block, 0u, 0x112u, &untouched) &&
        !recomp_d3d_boot_program_read(NULL, 3u, 0x112u, &untouched) &&
        !recomp_d3d_boot_program_read(block, 3u, 0x112u, NULL));
    passed &= expect("a block over the device limit is skipped",
        !recomp_d3d_boot_program_read(block, RECOMP_D3D_PROGRAM_TOKENS + 1u, 0x112u,
            &untouched));

    write_block(block, RECOMP_D3D_PROGRAM_TOKENS);
    passed &= expect("the device limit itself is accepted",
        recomp_d3d_boot_program_read(block, RECOMP_D3D_PROGRAM_TOKENS, 0x112u,
            &program) && program.count == RECOMP_D3D_PROGRAM_TOKENS);

    if (passed) puts("PASS D3D boot vertex programs");
    return passed ? 0 : 1;
}
