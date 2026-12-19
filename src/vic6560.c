// license:BSD-3-Clause
// copyright-holders:Peter Trauner
//
// vic6560.c -- the MOS 6560 VIC, from MAME 0.288's
// src/devices/sound/mos6560.cpp (vic6560.h has the story), in C.
//
// Copyright (c) Peter Trauner and the MAME team; the changes for Parrot
// Cart, the Parrot Cart contributors. BSD-3-Clause (LICENSE).
#include "vic6560.h"

#include <string.h>

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define VIC_HOT __attribute__((section(".time_critical.vic")))
#else
#define VIC_HOT
#endif

vic_t vic;
uint8_t vic_bitmap[VIC_ROWS][VIC_PITCH] __attribute__((aligned(4)));

// VICE's palette, as MAME has it
const uint32_t vic_palette[16] = {
    0x000000, 0xffffff, 0xf00000, 0x00f0f0, 0x600060, 0x00a000, 0x0000f0, 0xd0d000,
    0xc0a000, 0xffa000, 0xf08080, 0x00ffff, 0xff00ff, 0x00ff00, 0x00a0ff, 0xffff00,
};

uint8_t vic_pen[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
uint8_t vic_pot[2] = {0xff, 0xff};
uint32_t vic_pot_reads;

static sched_time_t s_scan, s_apc;

#define XPOS (((int)vic.reg[0] & 0x7f) * 4)
#define YPOS ((int)vic.reg[1] * 2)
#define CHARS_X ((int)vic.reg[2] & 0x7f)
#define CHARS_Y (((int)vic.reg[3] & 0x7e) >> 1)
#define INVERTED (!(vic.reg[0x0f] & 8))
#define CHARGENADDR (((int)vic.reg[5] & 0x0f) << 10)
#define VIDEOADDR ((((int)vic.reg[5] & 0xf0) << (10 - 4)) | (((int)vic.reg[2] & 0x80) << (9 - 7)))
#define HELPERCOLOR (vic.reg[0x0e] >> 4)
#define BACKGROUNDCOLOR (vic.reg[0x0f] >> 4)
#define FRAMECOLOR (vic.reg[0x0f] & 0x07)

static inline uint8_t read_videoram(int a) {
    return vic.last_data = vic.page[(a >> 10) & 15][a & 0x3ff];
}
static inline uint8_t read_colorram(int a) { return vic.color[a & 0x3ff]; }

// a nibble's four pixels as byte masks, the first pixel lowest
static const uint32_t s_mask4[16] = {
    0x00000000, 0xff000000, 0x00ff0000, 0xffff0000, 0x0000ff00, 0xff00ff00, 0x00ffff00, 0xffffff00,
    0x000000ff, 0xff0000ff, 0x00ff00ff, 0xffff00ff, 0x0000ffff, 0xff00ffff, 0x00ffffff, 0xffffffff,
};

static inline void put8(uint8_t *p, uint32_t lo, uint32_t hi) {
    memcpy(p, &lo, 4);
    memcpy(p + 4, &hi, 4);
}

// MAME's bitmap is one block of rows VIC_PITCH apart; a write past a row's
// end goes on into the next, as there.
static inline uint8_t *pix(int y, int x) { return &vic_bitmap[0][0] + y * VIC_PITCH + x; }

static void VIC_HOT draw_character(int ybegin, int yend, int ch, int yoff, int xoff, const uint8_t *color) {
    const uint32_t c0 = color[0] * 0x01010101u, x = (uint32_t)(color[0] ^ color[1]) * 0x01010101u;
    for (int y = ybegin; y <= yend; y++) {
        const int code = read_videoram((vic.chargenaddr + ch * vic.charheight + y) & 0x3fff);
        put8(pix(y + yoff, xoff), c0 ^ (s_mask4[code >> 4] & x), c0 ^ (s_mask4[code & 15] & x));
    }
}

static void VIC_HOT draw_character_multi(int ybegin, int yend, int ch, int yoff, int xoff, const uint8_t *color) {
    uint32_t pair[4];
    for (int i = 0; i < 4; i++) pair[i] = color[i] * 0x0101u;
    for (int y = ybegin; y <= yend; y++) {
        const int code = read_videoram((vic.chargenaddr + ch * vic.charheight + y) & 0x3fff);
        put8(pix(y + yoff, xoff), pair[code >> 6] | pair[(code >> 4) & 3] << 16, pair[(code >> 2) & 3] | pair[code & 3] << 16);
    }
}

static void VIC_HOT drawlines(int first, int last) {
    int line;
    vic.lastline = last;
    if (first >= last) return;
    for (line = first; (line < vic.ypos) && (line < last); line++) memset(pix(line, 0), vic.framepen, VIC_XSIZE);
    for (int vline = line - vic.ypos; (line < last) && (line < vic.ypos + vic.ysize);) {
        int offs, yoff, xoff, ybegin, yend;
        if (vic.matrix8x16) {
            offs = (vline >> 4) * vic.chars_x;
            yoff = (vline & ~0xf) + vic.ypos;
            ybegin = vline & 0xf;
            yend = (vline + 0xf < last - vic.ypos) ? 0xf : ((last - line) & 0xf) + ybegin;
        } else {
            offs = (vline >> 3) * vic.chars_x;
            yoff = (vline & ~7) + vic.ypos;
            ybegin = vline & 7;
            yend = (vline + 7 < last - vic.ypos) ? 7 : ((last - line) & 7) + ybegin;
        }
        if (vic.xpos > 0)
            for (int i = ybegin; i <= yend; i++) memset(pix(yoff + i, 0), vic.framepen, (size_t)vic.xpos);
        for (xoff = vic.xpos; (xoff < vic.xpos + vic.xsize) && (xoff < VIC_XSIZE); xoff += 8, offs++) {
            const int ch = read_videoram((vic.videoaddr + offs) & 0x3fff);
            const int attr = read_colorram((vic.videoaddr + offs) & 0x3fff) & 0xf;
            if (vic.inverted) {
                if (attr & 8) {
                    vic.multiinverted[0] = vic_pen[attr & 7];
                    draw_character_multi(ybegin, yend, ch, yoff, xoff, vic.multiinverted);
                } else {
                    vic.monoinverted[0] = vic_pen[attr];
                    draw_character(ybegin, yend, ch, yoff, xoff, vic.monoinverted);
                }
            } else {
                if (attr & 8) {
                    vic.multi[2] = vic_pen[attr & 7];
                    draw_character_multi(ybegin, yend, ch, yoff, xoff, vic.multi);
                } else {
                    vic.mono[1] = vic_pen[attr];
                    draw_character(ybegin, yend, ch, yoff, xoff, vic.mono);
                }
            }
        }
        if (xoff < VIC_XSIZE)
            for (int i = ybegin; i <= yend; i++) memset(pix(yoff + i, xoff), vic.framepen, (size_t)(VIC_XSIZE - xoff));
        if (vic.matrix8x16) {
            vline = (vline + 16) & ~0xf;
            line = vline + vic.ypos;
        } else {
            vline = (vline + 8) & ~7;
            line = vline + vic.ypos;
        }
    }
    for (; line < last; line++) memset(pix(line, 0), vic.framepen, VIC_XSIZE);
}

// m_rasterline: the line timer's calls since the frame began. MAME's line
// timer fires every scan period from power on; a CPU cycle starting at T
// runs after every timer due before T + one cycle.
//
// A game that waits for a line reads it thousands of times a frame, and a
// 64-bit division is slow on the M33, so the line is kept with the times
// it holds for (s_line_from to s_line_to, while the frame's end is
// s_line_wrap), and worked out again only outside them; then a 32-bit
// division's guess from the top bits, put right by multiplying (exact).
static sched_time_t s_line_from, s_line_to, s_line_wrap = -1;
static int s_line;
int VIC_HOT vic_rasterline(void) {
    const sched_time_t t = sched_now() + s_apc - 1;
    if (vic.wrap_time == s_line_wrap && t >= s_line_from && t < s_line_to) return s_line;
    const sched_time_t d = t - vic.wrap_time;
    if (d < 0) return 0;
    int64_t q;
    if ((uint64_t)d >> 24 < 0x80000000u) q = (uint32_t)((uint64_t)d >> 24) / (uint32_t)((uint64_t)s_scan >> 24);
    else q = d / s_scan;                // (36 ms or more: not in a frame)
    while (q > 0 && q * s_scan > d) q--;
    while ((q + 1) * s_scan <= d) q++;
    const int line = q > VIC_LINES - 1 ? VIC_LINES - 1 : (int)q;
    s_line = line;
    s_line_wrap = vic.wrap_time;
    s_line_from = vic.wrap_time + (sched_time_t)line * s_scan;
    s_line_to = line == VIC_LINES - 1 ? INT64_MAX : s_line_from + s_scan;
    return line;
}

// raster_interrupt_gen at the frame's last line
static void wrap_tick(int param) {
    (void)param;
    drawlines(vic.lastline, VIC_LINES);
    vic.lastline = 0;
    vic.wrap_time = sched_now();
    vic.frames++;
}

void VIC_HOT vic_write(int offset, uint8_t data) {
    offset &= 0xf;
    switch (offset) {                   // soundport_w: the sound's registers change first
    case 0xa: case 0xb: case 0xc: case 0xd: vic.reg[offset] = data; break;
    case 0xe: vic.reg[offset] = (uint8_t)((vic.reg[offset] & ~0x0f) | (data & 0x0f)); break;
    }
    if (vic.reg[offset] == data) return;
    switch (offset) {
    case 0: case 1: case 2: case 3: case 5: case 0xe: case 0xf: drawlines(vic.lastline, vic_rasterline()); break;
    }
    vic.reg[offset] = data;
    switch (offset) {
    case 0: vic.xpos = XPOS; break;
    case 1: vic.ypos = YPOS; break;
    case 2:
        vic.chars_x = CHARS_X;
        vic.videoaddr = VIDEOADDR;
        vic.xsize = CHARS_X * 8;
        break;
    case 3:
        vic.matrix8x16 = data & 0x01;
        vic.charheight = vic.matrix8x16 ? 16 : 8;
        vic.chars_y = CHARS_Y;
        vic.ysize = CHARS_Y * vic.charheight;
        break;
    case 5:
        vic.chargenaddr = CHARGENADDR;
        vic.videoaddr = VIDEOADDR;
        break;
    case 0xe:
        vic.helpercolor = HELPERCOLOR;
        vic.multi[3] = vic.multiinverted[3] = vic_pen[vic.helpercolor];
        break;
    case 0xf:
        vic.inverted = INVERTED;
        vic.framecolor = FRAMECOLOR;
        vic.multi[1] = vic.multiinverted[1] = vic.framepen = vic_pen[vic.framecolor];
        vic.backgroundcolor = BACKGROUNDCOLOR;
        vic.mono[0] = vic.monoinverted[1] = vic.multi[0] = vic.multiinverted[2] = vic_pen[vic.backgroundcolor];
        break;
    }
}

uint8_t VIC_HOT vic_read(int offset) {
    offset &= 0xf;
    switch (offset) {
    case 3: return (uint8_t)(((vic_rasterline() & 1) << 7) | (vic.reg[3] & 0x7f));
    case 4: {
        const int r = vic_rasterline();
        drawlines(vic.lastline, r);
        return (uint8_t)((r / 2) & 0xff);
    }
    case 8: case 9:                     // the pots: m_read_potx, m_read_poty
        vic_pot_reads++;
        return vic_pot[offset - 8];
    default: return vic.reg[offset];
    }
}

void vic_start(sched_time_t scan_period, uint32_t clock) {
    s_scan = scan_period;
    s_apc = SCHED_SEC / (sched_time_t)clock;
    s_line_wrap = -1;
    vic.wrap_time = 0;
    sched_keep(&vic.wrap_time);
    vic.wrap_timer = sched_timer_alloc(wrap_tick);
    sched_timer_adjust(vic.wrap_timer, scan_period * VIC_LINES, 0, scan_period * VIC_LINES);
    vic.frames = 0;
}

void vic_reset(void) {
    vic.lastline = 0;
    memset(vic.reg, 0, sizeof vic.reg);
    vic.charheight = 8;
    vic.matrix8x16 = vic.inverted = vic.chars_x = vic.chars_y = vic.xsize = vic.ysize = 0;
    vic.xpos = vic.ypos = vic.chargenaddr = vic.videoaddr = 0;
    vic.backgroundcolor = vic.framecolor = vic.helpercolor = 0;
    vic.framepen = vic_pen[0];
    memset(vic.mono, vic_pen[0], sizeof vic.mono);
    memset(vic.monoinverted, vic_pen[0], sizeof vic.monoinverted);
    memset(vic.multi, vic_pen[0], sizeof vic.multi);
    memset(vic.multiinverted, vic_pen[0], sizeof vic.multiinverted);
    vic.last_data = 0;
}
