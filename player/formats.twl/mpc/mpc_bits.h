/*
  Copyright (c) 2007-2009, The Musepack Development Team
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
#include "mpc_huffman.h"

// mpc.c keeps three lookahead bytes at the end of a bounded input window.
// On short input, pin the reader to one bit past the limit until frame exit.
static inline uint16_t mpc_peek(const mpc_bits_reader *r)
{
    const uint8_t *p = r->data + (r->pos >> 3);
    return (p[0] << 16 | p[1] << 8 | p[2]) >> (8 - (r->pos & 7));
}

static inline void mpc_drop(mpc_bits_reader *r, unsigned n)
{
    r->pos += n;
    if (r->pos > r->end) r->pos = r->end + 1;
}

// Reads 0..16 bits.
static inline unsigned mpc_bits_read(mpc_bits_reader *r, unsigned n)
{
    unsigned x = mpc_peek(r) >> (16 - n);
    mpc_drop(r, n);
    return x;
}

static inline int mpc_bits_huff_dec(mpc_bits_reader *r, const mpc_huffman *table)
{
    uint16_t code = mpc_peek(r);
    while (code < table->Code) table++;
    mpc_drop(r, table->Length);
    return table->Value;
}

static inline int mpc_bits_huff_lut(mpc_bits_reader *r, const mpc_lut_data *lut)
{
    uint16_t code = mpc_peek(r);
    mpc_huff_lut entry = lut->lut[code >> (16 - LUT_DEPTH)];
    if (!entry.Length)
    {
        const mpc_huffman *p = lut->table + (uint8_t)entry.Value;
        while (code < p->Code) p++;
        mpc_drop(r, p->Length);
        return p->Value;
    }
    mpc_drop(r, entry.Length);
    return entry.Value;
}

static inline int mpc_bits_can_dec(mpc_bits_reader *r, const mpc_can_data *can)
{
    uint16_t code = mpc_peek(r);
    mpc_huff_lut entry = can->lut[code >> (16 - LUT_DEPTH)];
    if (!entry.Length)
    {
        const mpc_huffman *p = can->table + (uint8_t)entry.Value;
        while (code < p->Code) p++;
        mpc_drop(r, p->Length);
        return can->sym[(p->Value - (code >> (16 - p->Length))) & 255];
    }
    mpc_drop(r, entry.Length);
    return entry.Value;
}

// Truncated binary code in [0,max]. Derive the lengths and unused codes
// from the single binomial table below instead of carrying two more tables.
static uint32_t mpc_bits_log_dec(mpc_bits_reader *r, uint32_t max)
{
    if (!max) return 0;
    unsigned length = 32 - __builtin_clz(max);    // at most 30 for C(32,16)
    uint32_t lost = (1u << length) - 1 - max;
    uint32_t code;
    if (length > 17) {
        code = mpc_bits_read(r, length - 17);
        code = (code << 16) | mpc_bits_read(r, 16);
    } else {
        code = mpc_bits_read(r, length - 1);
    }
    if (code >= lost) code = ((code << 1) | mpc_bits_read(r, 1)) - lost;
    return code;
}

static const uint32_t Cnk[32 / 2][32] =
{
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31},
    {0, 0, 1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 66, 78, 91, 105, 120, 136, 153, 171, 190, 210, 231, 253, 276, 300, 325, 351, 378, 406, 435, 465},
    {0, 0, 0, 1, 4, 10, 20, 35, 56, 84, 120, 165, 220, 286, 364, 455, 560, 680, 816, 969, 1140, 1330, 1540, 1771, 2024, 2300, 2600, 2925, 3276, 3654, 4060, 4495},
    {0, 0, 0, 0, 1, 5, 15, 35, 70, 126, 210, 330, 495, 715, 1001, 1365, 1820, 2380, 3060, 3876, 4845, 5985, 7315, 8855, 10626, 12650, 14950, 17550, 20475, 23751, 27405, 31465},
    {0, 0, 0, 0, 0, 1, 6, 21, 56, 126, 252, 462, 792, 1287, 2002, 3003, 4368, 6188, 8568, 11628, 15504, 20349, 26334, 33649, 42504, 53130, 65780, 80730, 98280, 118755, 142506, 169911},
    {0, 0, 0, 0, 0, 0, 1, 7, 28, 84, 210, 462, 924, 1716, 3003, 5005, 8008, 12376, 18564, 27132, 38760, 54264, 74613, 100947, 134596, 177100, 230230, 296010, 376740, 475020, 593775, 736281},
    {0, 0, 0, 0, 0, 0, 0, 1, 8, 36, 120, 330, 792, 1716, 3432, 6435, 11440, 19448, 31824, 50388, 77520, 116280, 170544, 245157, 346104, 480700, 657800, 888030, 1184040, 1560780, 2035800, 2629575},
    {0, 0, 0, 0, 0, 0, 0, 0, 1, 9, 45, 165, 495, 1287, 3003, 6435, 12870, 24310, 43758, 75582, 125970, 203490, 319770, 490314, 735471, 1081575, 1562275, 2220075, 3108105, 4292145, 5852925, 7888725},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 10, 55, 220, 715, 2002, 5005, 11440, 24310, 48620, 92378, 167960, 293930, 497420, 817190, 1307504, 2042975, 3124550, 4686825, 6906900, 10015005, 14307150, 20160075},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 11, 66, 286, 1001, 3003, 8008, 19448, 43758, 92378, 184756, 352716, 646646, 1144066, 1961256, 3268760, 5311735, 8436285, 13123110, 20030010, 30045015, 44352165},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 12, 78, 364, 1365, 4368, 12376, 31824, 75582, 167960, 352716, 705432, 1352078, 2496144, 4457400, 7726160, 13037895, 21474180, 34597290, 54627300, 84672315},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 13, 91, 455, 1820, 6188, 18564, 50388, 125970, 293930, 646646, 1352078, 2704156, 5200300, 9657700, 17383860, 30421755, 51895935, 86493225, 141120525},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 14, 105, 560, 2380, 8568, 27132, 77520, 203490, 497420, 1144066, 2496144, 5200300, 10400600, 20058300, 37442160, 67863915, 119759850, 206253075},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 15, 120, 680, 3060, 11628, 38760, 116280, 319770, 817190, 1961256, 4457400, 9657700, 20058300, 40116600, 77558760, 145422675, 265182525},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 16, 136, 816, 3876, 15504, 54264, 170544, 490314, 1307504, 3268760, 7726160, 17383860, 37442160, 77558760, 155117520, 300540195},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 17, 153, 969, 4845, 20349, 74613, 245157, 735471, 2042975, 5311735, 13037895, 30421755, 67863915, 145422675, 300540195}
};


static uint32_t mpc_bits_enum_dec(mpc_bits_reader *r, unsigned k, unsigned n)
{
    // The caller passes a non-empty minority of a set with up to 32 members.
    if (!k || n > 32 || k > n / 2) {
        r->pos = r->end + 1;
        return 0;
    }
    unsigned ways = Cnk[k - 1][n - 1] + (k == 1 ? 1 : Cnk[k - 2][n - 1]);
    unsigned code = mpc_bits_log_dec(r, ways - 1);
    uint32_t bits = 0;
    while (k && n) {
        unsigned c = Cnk[k - 1][--n];
        if (code >= c) {
            bits |= 1u << n;
            code -= c;
            k--;
        }
    }
    return bits;
}
