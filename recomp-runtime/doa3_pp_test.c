#include "doa3_pp.h"

#include <stdio.h>
#include <stdlib.h>

static uint8_t ram[0x01000000];
RecompRuntime recomp_runtime;
uint8_t *recomp_fast_ram;

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); exit(1); \
} } while (0)

uint8_t *recomp_memory(uint32_t address, size_t size)
{
    CHECK(address <= sizeof ram && size <= sizeof ram - address);
    return ram + address;
}

uint32_t *recomp_memory_u32_checked(uint32_t address)
{
    return (uint32_t *)recomp_memory(address, 4);
}

/* Fighter 1: action, then the word, as the mod's routine leaves them. */
static void check(uint16_t action, uint16_t word, uint16_t kept)
{
    *recomp_memory_u16(0x0059cf86u + 0x68u) = action;
    *recomp_memory_u16(0x009b285au) = word;
    recomp_runtime.registers.edi = 1;
    recomp_runtime.registers.esp = 0x1000;
    recomp_doa3_pp_keep_half();
    CHECK(*recomp_memory_u16(0x009b285au) == kept);
    CHECK(recomp_runtime.registers.eax == action && recomp_runtime.registers.ecx == kept);
    CHECK(recomp_runtime.registers.edx == 2 && recomp_runtime.registers.esp == 0x1004);
}

int main(void)
{
    check(0x423e, 0x0101, 0x0080);
    check(0x4241, 0xffff, 0x7fff);
    check(0x0005, 0x1234, 0);
    puts("DOA3++ keep half: passed");
    return 0;
}
