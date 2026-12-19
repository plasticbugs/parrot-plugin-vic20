// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicpic.h -- the VIC-20's picture into lib/nescv, once it wants one: the
// window (vicview.c), then each band of 8 lines that changed since the
// last picture it took (by a hash of the band), so a picture that moves
// in a few places costs the encoder those bands only.
//
// A band costs the encoder about 0.4 ms on the cart, so a picture that
// changes everywhere (a game scrolling the whole screen) could cost 10 ms
// on top of the VIC-20's frame, and make the list late. With a clock, the
// bands stop once the list's time is spent: the ones left keep their old
// look one picture more, and the next picture starts with them.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "nescv/nescv.h"
#include "vicview.h"

typedef struct {
    vicview_t view;
    uint32_t hash[NESCV_ROWS];
    uint32_t hashed;                    // a bit a band: hash[r] holds what the encoder has of it
    uint32_t bands;                     // bands sent, all told
    uint64_t index;                     // pictures sent
    uint8_t first;                      // the band the next picture starts at (where the last stopped)
    uint32_t cut;                       // pictures stopped short, all told
} vicpic_t;

void vicpic_init(vicpic_t *p);
// If the encoder wants a picture: the VIC's bitmap as it is now (drawn in
// the console's colours: vic_pen = vicview_tms). True if it took one.
// now_us: a clock in microseconds, and deadline its time after which no
// band but the first that changed starts (NULL: every band that changed).
bool vicpic_send(vicpic_t *p, nescv_t *e, uint32_t (*now_us)(void), uint32_t deadline);
