#ifndef RECOMP_D3D_BOOT_PROGRAMS_H
#define RECOMP_D3D_BOOT_PROGRAMS_H

#include "d3d_presenter.h"

#include <stdbool.h>
#include <stdint.h>

/* A guest vertex program block as CreateVertexShader reads it: a header word
   (count << 16 | 0x2078), then count NV2A instructions. The game never
   patches these blocks, so the device adapter can copy them at creation and
   the presenter builds their draw shaders before the first draw. */

/* Copies block into program when its header and instruction end bits match
   (the rule recomp_d3d_vertex_program_source enforces). False leaves program
   untouched; its shader then compiles on first use. */
bool recomp_d3d_boot_program_read(const uint32_t *block, uint32_t count,
    uint32_t fvf, RecompD3dBootProgram *program);

#endif
