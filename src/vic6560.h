// license:BSD-3-Clause
// copyright-holders:Peter Trauner
//
// vic6560.h -- the MOS 6560 VIC (NTSC), from MAME 0.288's
// src/devices/sound/mos6560.cpp, in C on lib/sched: its registers, its
// picture drawn into a bitmap of pens (0-15) as MAME draws it (lazily:
// at a register write, a read of the raster line, and the frame's end),
// and the open bus value it leaves (bus_r). MAME counts the raster line
// with a timer each line; here it's worked out from the time when it's
// read, which gives the same values with 60 timer calls a second instead
// of 15,660. The sound is the registers only: the plugin turns them into
// the console's SN76489's (vicsound.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sched/sched.h"

#define VIC_LINES 261                   // MOS6560_LINES
#define VIC_XSIZE 205                   // MOS6560_XSIZE (4 + 201)
#define VIC_PITCH 208                   // the screen's width, (205 + 7) & ~7: MAME's bitmap row
#define VIC_ROWS (VIC_LINES + 5)        // the 261 lines, and room for MAME's writes past them
#define VIC_VIS_X 4                     // the visible area: x 4-203, y 10-257
#define VIC_VIS_Y 10
#define VIC_VIS_W 200
#define VIC_VIS_H 248

typedef struct {
    uint8_t reg[16];
    int lastline;
    int charheight, matrix8x16, inverted, chars_x, chars_y, xsize, ysize, xpos, ypos, chargenaddr, videoaddr;
    uint8_t backgroundcolor, framecolor, helpercolor;   // the VIC's colours, 0-15
    uint8_t framepen;                   // and as drawn: through vic_pen
    uint8_t mono[2], monoinverted[2], multi[4], multiinverted[4];   // (pens)
    uint8_t last_data;
    sched_time_t wrap_time;             // the last frame's end (the raster line went to 0)
    int wrap_timer;
    uint32_t frames;                    // frames ended
    const uint8_t *page[16];            // the video space, 1 KB a page (16 KB, 14 bits)
    const uint8_t *color;               // the colour RAM (1 KB, values 0-15)
} vic_t;

extern vic_t vic;
extern uint8_t vic_bitmap[VIC_ROWS][VIC_PITCH];
extern const uint32_t vic_palette[16];  // 0xRRGGBB (MAME's PALETTE_MOS, VICE's)
// What the bitmap gets for each of the VIC's colours: the colour itself
// (MAME's pens, for the comparisons), or the console's colour (the cart,
// so the picture goes to lib/nescv as it is). Set before vic_reset().
extern uint8_t vic_pen[16];
// POT X and POT Y ($9008, $9009): what the control port gives them, as
// MAME's read_pot_x/y (a joystick, or nothing: $FF; paddles: their knobs),
// and how many times the CPU has read either (the plugin's way to see a
// game that wants paddles)
extern uint8_t vic_pot[2];
extern uint32_t vic_pot_reads;

// device_start, at time 0: the screen's scan period (frame / 261) and the clock
void vic_start(sched_time_t scan_period, uint32_t clock);
void vic_reset(void);
uint8_t vic_read(int offset);
void vic_write(int offset, uint8_t data);
static inline uint8_t vic_bus_r(void) { return vic.last_data; }
int vic_rasterline(void);
