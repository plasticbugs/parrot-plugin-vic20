// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicpic.c -- see vicpic.h.
#include "vicpic.h"

#include <string.h>

static uint8_t s_band[256 * 8];

void vicpic_init(vicpic_t *p) {
    memset(p, 0, sizeof *p);
    vicview_init(&p->view);
}

bool vicpic_send(vicpic_t *p, nescv_t *e, uint32_t (*now_us)(void), uint32_t deadline) {
    if (!nescv_wants_picture(e)) return false;
    vicview_frame(&p->view);
    nescv_band_start(e);
    bool sent = false;
    int r = p->first;
    p->first = 0;
    for (int n = 0; n < NESCV_ROWS; n++, r = r + 1 == NESCV_ROWS ? 0 : r + 1) {
        vicview_band(&p->view, r, s_band, NULL);
        const uint32_t h = vicview_hash(s_band);
        if ((p->hashed >> r & 1) && h == p->hash[r]) continue;
        if (sent && now_us && (int32_t)(now_us() - deadline) > 0) {
            p->first = (uint8_t)r;      // (its hash stays the old one: it's sent next time)
            p->cut++;
            break;
        }
        p->hash[r] = h;
        p->hashed |= 1u << r;
        nescv_band_cols(e, r, s_band, 256, NULL, 0, NESCV_COLS);
        p->bands++;
        sent = true;
    }
    nescv_band_done(e, ++p->index, p->view.border);
    return true;
}
