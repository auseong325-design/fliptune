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
#include <stdlib.h>
#include "mpc_core.h"
#include "mpc_bits.h"

// Bits per sample for chosen quantizer
static const uint8_t  Res_bit [18] = {
    0,  0,  0,  0,  0,  0,  0,  0,  7,  8,  9, 10, 11, 12, 13, 14, 15, 16
};

// Requantization coefficients
// 65536/step bzw. 65536/(2*D+1)

#define _(X) ((int32_t)((double)(X) * 16384))

static const int32_t  mpc_Cc [1 + 18] = {
    _(111.285962475327f),   // 32768/2/255*sqrt(3)
    _(65536.000000000000f), _(21845.333333333332f), _(13107.200000000001f), _(9362.285714285713f),
    _(7281.777777777777f),  _(4369.066666666666f),  _(2114.064516129032f),  _(1040.253968253968f),
    _(516.031496062992f),   _(257.003921568627f),   _(128.250489236790f),   _(64.062561094819f),
    _(32.015632633121f),    _(16.003907203907f),    _(8.000976681723f),     _(4.000244155527f),
    _(2.000061037018f),     _(1.000015259021f)
};

#undef _

// Requantization offset
// 2*D+1 = steps of quantizer
static const int16_t  mpc_Dc [1 + 18] = {
      2,
      0,     1,     2,     3,     4,     7,    15,    31,    63,
    127,   255,   511,  1023,  2047,  4095,  8191, 16383, 32767
};

#define Dc (mpc_Dc + 1)

// requant.c's SET_SCF at unity gain, starting at index -6 (SV8 offset).
// Index 1 = 1.0, step = 0.83298066476582673961. No run-time floating point.
static const int32_t scf[128] = {
    1929414019, 1607164572, 1338737013, 1115142047, 1857783528, 1547497758, 1289035711, 1073741824,
    1788812356, 1490046106, 1241179595, 1033878604, 861200887, 717363687, 597550081, 497747664,
    414614180, 345365595, 287682863, 239634262, 199610707, 166271859, 138501244, 115368858,
    96100028, 80049465, 66679657, 55542865, 46266132, 38538793, 32102070, 26740403,
    22274239, 18554010, 15455132, 12873826, 10723648, 8932591, 7440676, 6197939,
    5162763, 4300482, 3582218, 2983918, 2485546, 2070412, 1724613, 1436569,
    1196634, 996773, 830293, 691618, 576104, 479883, 399734, 332970,
    277358, 231034, 192446, 160304, 133530, 111228, 92651, 77176,
    64286, 53549, 44605, 37155, 30949, 25780, 21474, 17888,
    14900, 12411, 10338, 8612, 7173, 5975, 4977, 4146,
    3453, 2876, 2396, 1996, 1662, 1385, 1153, 961,
    800, 666, 555, 462, 385, 321, 267, 222,
    185, 154, 128, 107, 89, 74, 61, 51,
    43, 35, 29, 24, 20, 17, 14, 11,
    9, 8, 6, 5, 4, 3, 3, 2,
    2, 1, 1, 1, 1, 0, 0, 0,
};
static const uint8_t scf_shift[128] = {
    29, 29, 29, 29, 30, 30, 30, 30, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
    31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
};

static inline int32_t factor(int res, int index)
{
    if (!res) return 0;
    return (int32_t)(((int64_t)mpc_Cc[res + 1] * scf[index + 6]) >> scf_shift[index + 6]);
}

// The same fixed-point requantization in groups of 12. A zero resolution
// contributes zero, including when just one of mid and side is present.
void mpc_requantize(mpc_decoder *d)
{
    // Synthesis overwrites the subbands with PCM. Clear every unused
    // band each time, including those above the stream maximum.
    for (int band = 0; band < 32; band++) {
        if (!d->Res_L[band] && !d->Res_R[band]) {
            for (int i = band; i < MPC_FRAME_LENGTH; i += 32)
                d->Y_L[i] = d->Y_R[i] = 0;
            continue;
        }
        for (int group = 0; group < 3; group++) {
            int32_t l = factor(d->Res_L[band], d->SCF_Index_L[band][group]);
            int32_t r = factor(d->Res_R[band], d->SCF_Index_R[band][group]);
            for (int i = group * 12; i < group * 12 + 12; i++) {
                int32_t a = l * d->Q[band].L[i], b = r * d->Q[band].R[i];
                int at = i * 32 + band;
                d->Y_L[at] = d->MS_Flag[band] ? a + b : a;
                d->Y_R[at] = d->MS_Flag[band] ? a - b : b;
            }
        }
    }
}

bool mpc_unpack_sv7(mpc_decoder *d, mpc_bits_reader *r, bool skip)
{
    // these arrays hold decoding results for bundled quantizers (3- and 5-step)
    static const int8_t idx30[] = { -1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1,-1, 0, 1};
    static const int8_t idx31[] = { -1,-1,-1, 0, 0, 0, 1, 1, 1,-1,-1,-1, 0, 0, 0, 1, 1, 1,-1,-1,-1, 0, 0, 0, 1, 1, 1};
    static const int8_t idx32[] = { -1,-1,-1,-1,-1,-1,-1,-1,-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    static const int8_t idx50[] = { -2,-1, 0, 1, 2,-2,-1, 0, 1, 2,-2,-1, 0, 1, 2,-2,-1, 0, 1, 2,-2,-1, 0, 1, 2};
    static const int8_t idx51[] = { -2,-2,-2,-2,-2,-1,-1,-1,-1,-1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2};

    int32_t n, idx, Max_used_Band = 0;

    /***************************** Header *****************************/

    // first subband
    d->Res_L[0] = mpc_bits_read(r, 4);
    d->Res_R[0] = mpc_bits_read(r, 4);
    if (!(d->Res_L[0] == 0 && d->Res_R[0] == 0)) {
        if (d->ms)
            d->MS_Flag[0] = mpc_bits_read(r, 1);
        Max_used_Band = 1;
    }

    // consecutive subbands
    for ( n = 1; n <= d->max_band; n++ ) {
        idx   = mpc_bits_huff_lut(r, & mpc_HuffHdr);
        d->Res_L[n] = (idx!=4) ? d->Res_L[n - 1] + idx : (int) mpc_bits_read(r, 4);

        idx   = mpc_bits_huff_lut(r, & mpc_HuffHdr);
        d->Res_R[n] = (idx!=4) ? d->Res_R[n - 1] + idx : (int) mpc_bits_read(r, 4);

        // The SV7 delta code is not modulo 17. Check both channels before
        // using the resolution as a quantizer or bit-width index.
        if (d->Res_L[n] < -1 || d->Res_L[n] > 17 ||
            d->Res_R[n] < -1 || d->Res_R[n] > 17) return false;
        if (!(d->Res_L[n] == 0 && d->Res_R[n] == 0)) {
            if (d->ms)
                d->MS_Flag[n] = mpc_bits_read(r, 1);
            Max_used_Band = n + 1;
        }
    }

    /****************************** SCFI ******************************/
    for ( n = 0; n < Max_used_Band; n++ ) {
        if (d->Res_L[n])
            d->SCFI_L[n] = mpc_bits_huff_dec(r, mpc_table_HuffSCFI);
        if (d->Res_R[n])
            d->SCFI_R[n] = mpc_bits_huff_dec(r, mpc_table_HuffSCFI);
    }

    /**************************** SCF/DSCF ****************************/
    for ( n = 0; n < Max_used_Band; n++ ) {
        int32_t * SCF = d->SCF_Index_L[n];
        int Res  = d->Res_L[n], SCFI = d->SCFI_L[n];
        do {
            if (Res) {
                switch (SCFI) {
                    case 1:
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[0] = (idx!=8) ? SCF[2] + idx : (int) mpc_bits_read(r, 6);
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[1] = (idx!=8) ? SCF[0] + idx : (int) mpc_bits_read(r, 6);
                        SCF[2] = SCF[1];
                        break;
                    case 3:
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[0] = (idx!=8) ? SCF[2] + idx : (int) mpc_bits_read(r, 6);
                        SCF[1] = SCF[0];
                        SCF[2] = SCF[1];
                        break;
                    case 2:
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[0] = (idx!=8) ? SCF[2] + idx : (int) mpc_bits_read(r, 6);
                        SCF[1] = SCF[0];
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[2] = (idx!=8) ? SCF[1] + idx : (int) mpc_bits_read(r, 6);
                        break;
                    case 0:
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[0] = (idx!=8) ? SCF[2] + idx : (int) mpc_bits_read(r, 6);
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[1] = (idx!=8) ? SCF[0] + idx : (int) mpc_bits_read(r, 6);
                        idx  = mpc_bits_huff_lut(r, & mpc_HuffDSCF);
                        SCF[2] = (idx!=8) ? SCF[1] + idx : (int) mpc_bits_read(r, 6);
                        break;
                    default:
                        return false;
                }
                for (unsigned j = 0; j < 3; j++)
                    if (SCF[j] < -6 || SCF[j] > 121) return false;
            }
            Res = d->Res_R[n];
            SCFI = d->SCFI_R[n];
        } while ( SCF == d->SCF_Index_L[n] && (SCF = d->SCF_Index_R[n]));
    }

    // SV7 has an explicit frame size. For a seek only the predictors
    // and the noise generator survive into the next frame.
    if (skip) {
        for (n = 0; n < Max_used_Band; n++) {
            int cnt = (d->Res_L[n] == -1) + (d->Res_R[n] == -1);
            for (int k = 0; k < cnt * 36; k++) mpc_random_int(d);
        }
        return r->pos <= r->end;
    }

    /***************************** Samples ****************************/
    for ( n = 0; n < Max_used_Band; n++ ) {
        int16_t *q = d->Q[n].L;
        int Res = d->Res_L[n];
        do {
            int32_t k;
            const mpc_lut_data *Table;
            switch (Res) {
                case 0:
                    break;
                case -1:
                    for (k=0; k<36; k++ ) {
                        uint32_t tmp = mpc_random_int(d);
                        q[k] = (int)((tmp >> 24) & 0xFF) + ((tmp >> 16) & 0xFF) + ((tmp >>  8) & 0xFF) + (int)(tmp & 0xFF) - 510;
                    }
                    break;
                case 1:
                    Table = & mpc_HuffQ[0][mpc_bits_read(r, 1)];
                    for ( k = 0; k < 36; k += 3) {
                        idx = mpc_bits_huff_lut(r, Table);
                        q[k] = idx30[idx];
                        q[k + 1] = idx31[idx];
                        q[k + 2] = idx32[idx];
                    }
                    break;
                case 2:
                    Table = & mpc_HuffQ[1][mpc_bits_read(r, 1)];
                    for ( k = 0; k < 36; k += 2) {
                        idx = mpc_bits_huff_lut(r, Table);
                        q[k] = idx50[idx];
                        q[k + 1] = idx51[idx];
                    }
                    break;
                case 3:
                case 4:
                case 5:
                case 6:
                case 7:
                    Table = & mpc_HuffQ[Res - 1][mpc_bits_read(r, 1)];
                    for ( k = 0; k < 36; k++ )
                        q[k] = mpc_bits_huff_lut(r, Table);
                    break;
                case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: case 16: case 17:
                    for ( k = 0; k < 36; k++ )
                        q[k] = (int32_t)mpc_bits_read(r, Res_bit[Res]) - Dc[Res];
                    break;
                default:
                    return false;
            }

            Res = d->Res_R[n];
        } while (q == d->Q[n].L && (q = d->Q[n].R));
    }
    return r->pos == r->end;
}

bool mpc_unpack_sv8(mpc_decoder *d, mpc_bits_reader *r, bool is_key_frame)
{
    // these arrays hold decoding results for bundled quantizers (3- and 5-step)
    static const int8_t idx50[125] = {-2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2};
    static const int8_t idx51[125] = {-2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2};
    static const int8_t idx52[125] = {-2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};

    int32_t n, Max_used_Band;
    const mpc_can_data * Table, * Tables[2];

    /***************************** Header *****************************/

    if (is_key_frame) {
        Max_used_Band = mpc_bits_log_dec(r, d->max_band + 1);
    } else {
        Max_used_Band = d->last_max_band + mpc_bits_can_dec(r, & mpc_can_Bands);
        if (Max_used_Band > 32) Max_used_Band -= 33;
    }
    if (Max_used_Band < 0 || Max_used_Band > d->max_band + 1) return false;
    d->last_max_band = Max_used_Band;

    if (Max_used_Band) {
        d->Res_L[Max_used_Band-1] = mpc_bits_can_dec(r, & mpc_can_Res[0]);
        d->Res_R[Max_used_Band-1] = mpc_bits_can_dec(r, & mpc_can_Res[0]);
        if (d->Res_L[Max_used_Band-1] > 15) d->Res_L[Max_used_Band-1] -= 17;
        if (d->Res_R[Max_used_Band-1] > 15) d->Res_R[Max_used_Band-1] -= 17;
        for ( n = Max_used_Band - 2; n >= 0; n--) {
            d->Res_L[n] = mpc_bits_can_dec(r, & mpc_can_Res[d->Res_L[n + 1] > 2]) + d->Res_L[n + 1];
            if (d->Res_L[n] > 15) d->Res_L[n] -= 17;
            d->Res_R[n] = mpc_bits_can_dec(r, & mpc_can_Res[d->Res_R[n + 1] > 2]) + d->Res_R[n + 1];
            if (d->Res_R[n] > 15) d->Res_R[n] -= 17;
        }

        if (d->ms) {
            unsigned cnt = 0, tot = 0;
            uint32_t tmp = 0;
            for( n = 0; n < Max_used_Band; n++)
                if ( d->Res_L[n] != 0 || d->Res_R[n] != 0 )
                    tot++;
            cnt = mpc_bits_log_dec(r, tot);
            if (cnt != 0 && cnt != tot)
                tmp = mpc_bits_enum_dec(r, cnt <= tot / 2 ? cnt : tot - cnt, tot);
            if (cnt * 2 > tot) tmp = ~tmp;
            for( n = Max_used_Band - 1; n >= 0; n--)
                if ( d->Res_L[n] != 0 || d->Res_R[n] != 0 ) {
                    d->MS_Flag[n] = tmp & 1;
                    tmp >>= 1;
                }
        }
    }

    for( n = Max_used_Band; n <= d->max_band; n++)
        d->Res_L[n] = d->Res_R[n] = 0;

    /****************************** SCFI ******************************/
    if (is_key_frame){
        for( n = 0; n < 32; n++)
            d->DSCF_Flag_L[n] = d->DSCF_Flag_R[n] = 1; // new block -> force key frame
    }

    Tables[0] = & mpc_can_SCFI[0];
    Tables[1] = & mpc_can_SCFI[1];
    for ( n = 0; n < Max_used_Band; n++ ) {
        int tmp = 0, cnt = -1;
        if (d->Res_L[n]) cnt++;
        if (d->Res_R[n]) cnt++;
        if (cnt >= 0) {
            tmp = mpc_bits_can_dec(r, Tables[cnt]);
            if (d->Res_L[n]) d->SCFI_L[n] = tmp >> (2 * cnt);
            if (d->Res_R[n]) d->SCFI_R[n] = tmp & 3;
        }
    }

    /**************************** SCF/DSCF ****************************/

    for ( n = 0; n < Max_used_Band; n++ ) {
        int32_t * SCF = d->SCF_Index_L[n];
        int Res = d->Res_L[n], SCFI = d->SCFI_L[n];
        uint8_t * DSCF_Flag = &d->DSCF_Flag_L[n];

        do {
            if ( Res ) {
                int m;
                if (*DSCF_Flag == 1) {
                    SCF[0] = (int32_t)mpc_bits_read(r, 7) - 6;
                    *DSCF_Flag = 0;
                } else {
                    unsigned tmp = mpc_bits_can_dec(r, & mpc_can_DSCF[1]);
                    if (tmp == 64)
                        tmp += mpc_bits_read(r, 6);
                    SCF[0] = (int)((SCF[2] - 25 + tmp) & 127) - 6;
                }
                for( m = 0; m < 2; m++){
                    if (((SCFI << m) & 2) == 0) {
                        unsigned tmp = mpc_bits_can_dec(r, & mpc_can_DSCF[0]);
                        if (tmp == 31)
                            tmp = 64 + mpc_bits_read(r, 6);
                        SCF[m + 1] = (int)((SCF[m] - 25 + tmp) & 127) - 6;
                    } else
                        SCF[m + 1] = SCF[m];
                }
            }
            Res = d->Res_R[n];
            SCFI = d->SCFI_R[n];
            DSCF_Flag = &d->DSCF_Flag_R[n];
        } while ( SCF == d->SCF_Index_L[n] && (SCF = d->SCF_Index_R[n]));
    }

    /***************************** Samples ****************************/
    for ( n = 0; n < Max_used_Band; n++ ) {
        int16_t *q = d->Q[n].L;
        int Res = d->Res_L[n];
        static const unsigned int thres[] = {0, 0, 3, 0, 0, 1, 3, 4, 8};
        static const int8_t HuffQ2_var[5*5*5] =
        {6, 5, 4, 5, 6, 5, 4, 3, 4, 5, 4, 3, 2, 3, 4, 5, 4, 3, 4, 5, 6, 5, 4, 5, 6, 5, 4, 3, 4, 5, 4, 3, 2, 3, 4, 3, 2, 1, 2, 3, 4, 3, 2, 3, 4, 5, 4, 3, 4, 5, 4, 3, 2, 3, 4, 3, 2, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1, 2, 3, 4, 3, 2, 3, 4, 5, 4, 3, 4, 5, 4, 3, 2, 3, 4, 3, 2, 1, 2, 3, 4, 3, 2, 3, 4, 5, 4, 3, 4, 5, 6, 5, 4, 5, 6, 5, 4, 3, 4, 5, 4, 3, 2, 3, 4, 5, 4, 3, 4, 5, 6, 5, 4, 5, 6};

        do {
            uint32_t k = 0, idx = 1;
            if (Res != 0) {
                if (Res == 2) {
                    Tables[0] = & mpc_can_Q [0][0];
                    Tables[1] = & mpc_can_Q [0][1];
                    idx = 2 * thres[Res];
                    for ( ; k < 36; k += 3) {
                        int tmp = mpc_bits_can_dec(r, Tables[idx > thres[Res]]);
                        q[k] = idx50[tmp];
                        q[k + 1] = idx51[tmp];
                        q[k + 2] = idx52[tmp];
                        idx = (idx >> 1) + HuffQ2_var[tmp];
                    }
                } else if (Res == 1) {
                    Table = & mpc_can_Q1;
                    for( ; k < 36; ){
                        uint32_t kmax = k + 18;
                        unsigned cnt = mpc_bits_can_dec(r, Table);
                        idx = 0;
                        if (cnt > 0 && cnt < 18)
                            idx = mpc_bits_enum_dec(r, cnt <= 9 ? cnt : 18 - cnt, 18);
                        if (cnt > 9) idx = ~idx;
                        for ( ; k < kmax; k++) {
                            q[k] = 0;
                            if ( idx & (1 << 17) )
                                q[k] = (int)(mpc_bits_read(r, 1) << 1) - 1;
                            idx <<= 1;
                        }
                    }
                } else if (Res == -1) {
                    for ( ; k<36; k++ ) {
                        uint32_t tmp = mpc_random_int(d);
                        q[k] = (int)((tmp >> 24) & 0xFF) + ((tmp >> 16) & 0xFF) + ((tmp >>  8) & 0xFF) + (int)(tmp & 0xFF) - 510;
                    }
                } else if (Res <= 4) {
                    Table = & mpc_can_Q[1][Res - 3];
                    for ( ; k < 36; k += 2 ) {
                        unsigned sym = (uint8_t)mpc_bits_can_dec(r, Table);
                        q[k] = (int)((sym & 15) ^ 8) - 8;
                        q[k + 1] = (int)((sym >> 4) ^ 8) - 8;
                    }
                } else if (Res <= 8) {
                    Tables[0] = & mpc_can_Q [Res - 3][0];
                    Tables[1] = & mpc_can_Q [Res - 3][1];
                    idx = 2 * thres[Res];
                    for ( ; k < 36; k++ ) {
                        q[k] = mpc_bits_can_dec(r, Tables[idx > thres[Res]]);
                        idx = (idx >> 1) + (unsigned)abs(q[k]);
                    }
                } else {
                    for ( ; k < 36; k++ ) {
                        q[k] = (unsigned char) mpc_bits_can_dec(r, & mpc_can_Q9up);
                        if (Res != 9)
                            q[k] = (q[k] << (Res - 9)) | mpc_bits_read(r, Res - 9);
                        q[k] -= Dc[Res];
                    }
                }
            }

            Res = d->Res_R[n];
        } while (q == d->Q[n].L && (q = d->Q[n].R));
    }
    return r->pos <= r->end;
}
