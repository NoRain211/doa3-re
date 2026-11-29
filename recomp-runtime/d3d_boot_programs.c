#include "d3d_boot_programs.h"

#include <string.h>

bool recomp_d3d_boot_program_read(const uint32_t *block, uint32_t count,
    uint32_t fvf, RecompD3dBootProgram *program)
{
    if (block == NULL || program == NULL || count == 0u ||
        count > RECOMP_D3D_PROGRAM_TOKENS) {
        return false;
    }
    const uint32_t header = block[0];
    if ((header & 0xffffu) != 0x2078u || (header >> 16u) != count) {
        return false;
    }
    /* recomp_d3d_vertex_program_source rejects any other end bits. */
    for (uint32_t instruction = 0u; instruction < count; ++instruction) {
        const uint32_t end = block[1u + instruction * 4u + 3u];
        if ((end & 3u) != (instruction + 1u == count ? 1u : 0u)) {
            return false;
        }
    }
    program->fvf = fvf;
    program->count = count;
    memcpy(program->tokens, block + 1u, (size_t)count * sizeof program->tokens[0]);
    return true;
}
