// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

static uint16_t VRAM_B[65536], VRAM_D[65536];
enum { VRAM_B_LCD, VRAM_D_LCD };
static inline void vramSetBankB(int bank) { (void)bank; }
static inline void vramSetBankD(int bank) { (void)bank; }
