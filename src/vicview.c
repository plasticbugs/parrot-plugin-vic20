// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicview.c -- see vicview.h.
#include "vicview.h"

#include <string.h>

#include "vic6560.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define VIEW_HOT __attribute__((section(".time_critical.vicview")))
#else
#define VIEW_HOT
#endif

// The VIC's colours (VICE's palette, as MAME has it) to the nearest of the
// TMS9918's by eye and by OKLab distance. Purple goes to magenta, not the
// nearer dark blue, to stay purple; yellow to light yellow, so it stays
// apart from orange; light orange to medium red. Colours 8-15 are only the
// background's and the auxiliary's (a character's own is 0-7), so the
// pairs that share a TMS9918 colour (cyan and light cyan, purple and light
// purple, yellow and light yellow) seldom meet.
//                                  blk wht red cyn pur grn blu yel org lor pnk lcy lpu lgr lbl lye
const uint8_t vicview_tms[16] = {1, 15, 6, 7, 13, 12, 4, 11, 10, 8, 9, 7, 13, 3, 5, 11};

#define TV_LINES 192
#define VIS_END (VIC_VIS_Y + VIC_VIS_H)

void vicview_init(vicview_t *v) {
    memset(v, 0, sizeof *v);
    v->dx = 28;
    v->y0 = VIC_VIS_Y + (VIC_VIS_H - TV_LINES) / 2;
    v->border = vicview_tms[0];
}

static int mod8(int x) { return ((x % 8) + 8) % 8; }

void vicview_frame(vicview_t *v) {
    v->border = vicview_tms[vic.framecolor & 15];
    v->dx = (vic.xpos & 4) ? 28 : 24;           // the characters on the console's cells
    int t = vic.ypos, b = vic.ypos + vic.ysize;
    if (t < VIC_VIS_Y) t = VIC_VIS_Y;
    if (b > VIS_END) b = VIS_END;
    if (b <= t) return;                         // no text area to see: the window stays
    const int h = b - t;
    if (h > TV_LINES) {
        v->squeeze = true;
        v->top = t;
        v->h = h;
        if (v->map_h != h) {
            scalen_map(&v->rows, h, TV_LINES);
            v->map_h = h;
        }
        return;
    }
    if (!v->squeeze && t >= v->y0 && b <= v->y0 + TV_LINES) return;   // still inside: it stays
    v->squeeze = false;
    int y0 = t - (TV_LINES - h) / 2;
    const int off = mod8(vic.ypos - y0);        // the rows on the console's cells, if they still fit
    const int y1 = off >= 4 ? y0 - (8 - off) : y0 + off;
    if (t >= y1 && b <= y1 + TV_LINES) y0 = y1;
    v->y0 = y0;
}

void VIEW_HOT vicview_band(const vicview_t *v, int r, uint8_t *band, const uint8_t *lut) {
    uint8_t line[VIC_PITCH];
    const int left = v->dx + VIC_VIS_X, right = left + VIC_VIS_W;
    for (int i = 0; i < 8; i++) {
        const int y = r * 8 + i;
        uint8_t *out = band + i * 256;
        const uint8_t *src;
        if (v->squeeze) {
            scalen_row(&vic_bitmap[v->top][0], VIC_PITCH, VIC_PITCH, v->h, &v->rows, y, line);
            src = line;
        } else {
            const int sy = v->y0 + y;
            if (sy < VIC_VIS_Y || sy >= VIS_END) {
                memset(out, v->border, 256);
                continue;
            }
            src = vic_bitmap[sy];
        }
        memset(out, v->border, (size_t)left);
        const uint8_t *s = src + VIC_VIS_X;
        uint8_t *o = out + left;
        if (lut)
            for (int x = 0; x < VIC_VIS_W; x++) o[x] = lut[s[x] & 15];
        else
            memcpy(o, s, VIC_VIS_W);
        memset(out + right, v->border, (size_t)(256 - right));
    }
}

// Each step (xor a word, multiply by an odd number, rotate) can be undone,
// so a band with one word changed always hashes differently, and the
// rotation carries the multiply's high bits down, so two changes cancel
// only by chance (about 1 in 2^32). Four words a pass: about 5 cycles a
// word on the M33, a third of the two-lane hash this was.
static inline uint32_t mix(uint32_t h, uint32_t w) {
    h = (h ^ w) * 0x9e3779b1u;
    return h << 15 | h >> 17;
}
uint32_t VIEW_HOT vicview_hash(const uint8_t *band) {
    uint32_t h = 0x811c9dc5u;
    for (int i = 0; i < 256 * 8; i += 16) {
        uint32_t w[4];
        memcpy(w, band + i, sizeof w);
        h = mix(h, w[0]);
        h = mix(h, w[1]);
        h = mix(h, w[2]);
        h = mix(h, w[3]);
    }
    return h ^ h >> 16;
}
