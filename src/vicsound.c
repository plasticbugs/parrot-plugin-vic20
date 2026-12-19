// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicsound.c -- see vicsound.h.
#include "vicsound.h"

// VIC volume 0-15 (linear) to SN76489 attenuation (2 dB a step):
// round(10 log10(15 / v)), 15 (off) for 0, and 6 dB down (3 steps), so a
// game is about as loud as a cartridge (tools/loudness.sh: Gorf at full
// volume measured -16.8 dBFS rms without them, cartridges -20.5 to -23.9)
static const uint8_t s_att[16] = {15, 15, 12, 10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 4, 3, 3};

void vicsound_init(vicsound_t *s) { s->noise_sent = -1; }

int vicsound_period(int voice, uint8_t r) {
    int n = (28 >> voice) * (128 - ((r + 1) & 0x7f));
    while (n > 1023) n >>= 1;           // under the SN76489's lowest: up an octave
    return n;
}

int vicsound_psg(vicsound_t *s, const uint8_t reg[16], uint8_t *out) {
    const uint8_t att = s_att[reg[0x0e] & 15];
    int k = 0;
    for (int v = 0; v < 3; v++) {
        const uint8_t r = reg[0x0a + v];
        const int n = vicsound_period(v, r);
        out[k++] = (uint8_t)(0x80 | v << 5 | (n & 15));
        out[k++] = (uint8_t)((n >> 4) & 0x3f);
        out[k++] = (uint8_t)(0x90 | v << 5 | (r & 0x80 ? att : 15));
    }
    // the noise: MAME's runs at clock / (32 (128 - ((r + 1) & 127))), 250 Hz
    // to 32 kHz; the SN76489's white noise shifts at 6991, 3496 or 1748 Hz
    // (its clock / 512, 1024, 2048). The nearest, by ratio: the middles are
    // 4.94 kHz (128 - n = 6.5) and 2.47 kHz (12.9).
    const uint8_t r = reg[0x0d];
    const int d = 128 - ((r + 1) & 0x7f);
    const int rate = d <= 6 ? 0 : d <= 12 ? 1 : 2;
    const int ctrl = 0xe4 | rate;       // white noise
    if ((r & 0x80) && ctrl != s->noise_sent) {
        out[k++] = (uint8_t)ctrl;
        s->noise_sent = ctrl;
    }
    out[k++] = (uint8_t)(0xf0 | (r & 0x80 ? att : 15));
    return k;
}
