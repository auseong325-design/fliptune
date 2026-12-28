// DSi credits. The plates, geometry and comb are in ARM9i, so the page
// can open without a cartridge, a toy pack, or a path from the loader.
#ifndef FLIPTUNE_STAGE_H
#define FLIPTUNE_STAGE_H
#include <stdbool.h>
#include <stdint.h>

enum { CURTAIN_CARDS = 12 };

void curtain_open(bool still);
void curtain_close(void);
void curtain_rest(void);                  // console lid shut or sleep timer
void curtain_frame(unsigned gain, bool economy);
void curtain_play(void);
void curtain_lid(void);
void curtain_rewind(void);
void curtain_wind(int degrees);
void curtain_turn(int degrees);
void curtain_pen(int x, int y, bool tap, bool lift);
bool curtain_turning(void);
int curtain_page(void);
int curtain_progress(void);                // percentage of the finite cylinder
int curtain_light(void);                   // 0..255 around a change of credits
void curtain_backdrop(bool top, uint16_t *screen, int y, int rows);

#endif
