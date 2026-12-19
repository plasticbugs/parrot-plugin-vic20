// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicview.h -- the part of the VIC's picture the console shows, in its
// colours, a band of 8 lines at a time for lib/nescv. Portable C.
//
// The VIC's picture (vic_bitmap) is 200 x 248 pixels as MAME shows it
// (columns 4-203, lines 10-257): a text area of up to 27 x 32 characters
// in a border. The console shows 256 x 192.
//
//   Across, all 200 columns fit, with the border's colour beside them. The
//   picture sits at x 24 or 28, whichever puts the text area's characters
//   on the console's 8-pixel cells: a character's row then has the same
//   two colours as on the VIC (a multicolour one's four still become two).
//   Down, the text area (most games: 23 rows, 184 lines) fits in a window
//   of 192 lines put around it, its rows on the console's cells where it
//   can be, and kept where it is while the area stays inside it (a game
//   that moves its area to scroll keeps moving). A text area of more than
//   192 lines (up to 248 can be seen) is squeezed into 192 by lib/scalen:
//   pairs of lines made one, evenly, a stroke one pixel high kept.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "scalen/scalen.h"

// VIC colour -> TMS9918 colour (1-15)
extern const uint8_t vicview_tms[16];

typedef struct {
    int dx;             // the console's x of the VIC's column 0
    int y0;             // the VIC's line at the window's top (not squeezed)
    bool squeeze;
    int top, h;         // squeezed: lines top to top + h - 1 into 192
    uint8_t border;     // the border's TMS9918 colour
    scalen_map_t rows;  // (squeezed: h lines to 192)
    int map_h;          // the h rows was made for (0: none)
} vicview_t;

void vicview_init(vicview_t *v);
// once a picture, before its bands: the window, from the VIC's registers now
void vicview_frame(vicview_t *v);
// band r (0-23): its 8 lines, 256 pixels each, in TMS9918 colours (1-15).
// lut: the VIC's pens to those (vicview_tms), or NULL for a bitmap drawn in
// them already (vic_pen = vicview_tms, as the cart draws it).
void vicview_band(const vicview_t *v, int r, uint8_t *band, const uint8_t *lut);
// a band's hash, to tell a band that changed from one that didn't
uint32_t vicview_hash(const uint8_t *band);
