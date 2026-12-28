/*
  Copyright (c) 2005-2009, The Musepack Development Team
  All rights reserved.

  Redistribution and use in source and binary forms, with or without
  modification, are permitted provided that the following conditions are
  met:

  * Redistributions of source code must retain the above copyright
  notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above
  copyright notice, this list of conditions and the following
  disclaimer in the documentation and/or other materials provided
  with the distribution.

  * Neither the name of the The Musepack Development Team nor the
  names of its contributors may be used to endorse or promote
  products derived from this software without specific prior
  written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
  A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
  OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
  LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
  DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
  THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
  OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/
// Adapted from Musepack libmpcdec r475. See README.md for changes.
#ifndef FLIPTUNE_MPC_CORE_H
#define FLIPTUNE_MPC_CORE_H

#include <stdbool.h>
#include <stdint.h>

// Fixed point only. The synthesis output has 29 fractional bits.
#define MPC_FIXED_POINT 1
enum { MPC_FRAME_LENGTH = 36 * 32, MPC_DECODER_SYNTH_DELAY = 481, MPC_V_MEM = 36 * 64, MPC_HISTORY = 15 * 64 };

typedef struct {
    int16_t L[36], R[36];
} mpc_quantizer;

typedef struct {
    const uint8_t *data;     // three guard bytes after the buffer
    unsigned pos, end;       // bit offsets, pos > end on overrun
} mpc_bits_reader;

typedef struct {
    int max_band;
    bool ms;
    uint8_t channels;
    uint32_t rng1, rng2;
    int32_t SCF_Index_L[32][3], SCF_Index_R[32][3];
    mpc_quantizer Q[32];
    int32_t Res_L[32], Res_R[32];
    uint8_t DSCF_Flag_L[32], DSCF_Flag_R[32];
    uint8_t SCFI_L[32], SCFI_R[32], MS_Flag[32];
    unsigned last_max_band;
    // Persistent histories on either side of one shared synthesis workspace.
    int32_t V[MPC_HISTORY + MPC_V_MEM + MPC_HISTORY];
    int32_t Y_L[MPC_FRAME_LENGTH], Y_R[MPC_FRAME_LENGTH];
} mpc_decoder;

void mpc_init_tables(void);
bool mpc_unpack_sv7(mpc_decoder *d, mpc_bits_reader *r, bool skip);
bool mpc_unpack_sv8(mpc_decoder *d, mpc_bits_reader *r, bool key);
void mpc_requantize(mpc_decoder *d);
void mpc_synthesize(mpc_decoder *d);
uint32_t mpc_random_int(mpc_decoder *d);

#endif
