// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicsound.h -- the VIC's sound (its registers $900A-$900E) as the
// console's SN76489 bytes, once a TV frame. Portable C.
//
// The VIC has three tones, an octave apart in range (bass, alto, soprano),
// a noise and one volume for all. The SN76489 has three tones and a noise,
// each with its own volume, so the tones go to tones 0, 1 and 2 and the
// noise to the noise, each at the VIC's volume (none while its bit 7 is
// off). The pitches are MAME's (mos6560.cpp): the console's sound chip
// runs at 3.5 times the VIC's clock, so a tone's period is the SN76489's
// 28 (bass), 14 (alto) or 7 (soprano) times 128 - ((r + 1) & 127). The
// bass's lowest two octaves are below the SN76489's (109 Hz): they go up
// an octave or two. The VIC's noise runs at any of 128 rates; the
// SN76489's white noise has three, and takes the nearest. The volume is
// linear on the VIC and 2 dB a step on the SN76489: full volume is the
// chip's full volume.
#pragma once
#include <stdint.h>

typedef struct {
    int noise_sent;                     // the noise's kind and rate as last written (-1: never)
} vicsound_t;

void vicsound_init(vicsound_t *s);
// The whole chip for this frame, from the VIC's registers (vic.reg): each
// tone and volume, and the noise's kind and rate when it changes (writing
// it restarts the noise). Returns how many bytes (at most 11).
int vicsound_psg(vicsound_t *s, const uint8_t reg[16], uint8_t *out);
// (for the tests) a tone's SN76489 period: voice 0-2, register value r
int vicsound_period(int voice, uint8_t r);
