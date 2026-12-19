// license:BSD-3-Clause
// copyright-holders:Peter Trauner, Mathis Rosenhauer
//
// via6522.h -- the MOS 6522 VIA, from MAME 0.288's
// src/devices/machine/6522via.cpp, in C on lib/sched. The timers are
// lib/sched timers, so a board on lib/sched sees them at MAME's moments.
// The handlers are the board's (NULL: not connected, as MAME's unset
// ones). The CB2 pulse's timer, which MAME allocates with no callback, is
// left out: it never does anything.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sched/sched.h"

typedef struct {
    uint32_t sec;                       // the whole seconds (sched_epoch's count)
    sched_time_t as;                    // and the attoseconds, 0 to 1e18 - 1
} via_abstime_t;

typedef struct via {
    uint8_t in_a, in_ca1, in_ca2;
    uint8_t out_a, out_ca2, ddr_a, latch_a;
    uint8_t in_b, in_cb1, in_cb2;
    uint8_t out_b, out_cb1, out_cb2, ddr_b, latch_b;
    uint8_t t1cl, t1ch, t1ll, t1lh, t2cl, t2ch, t2ll, t2lh;
    uint8_t sr, pcr, acr, ier, ifr;
    via_abstime_t time1, time2;
    uint8_t t1_active, t1_pb7, t2_active, shift_counter;
    int t1, t2, ca2_timer, shift_timer, shift_irq_timer;   // lib/sched timers
    // the board's handlers (NULL: unset)
    uint8_t (*in_a_h)(void);
    uint8_t (*in_b_h)(void);
    void (*out_a_h)(uint8_t data);
    void (*out_b_h)(uint8_t data);
    void (*ca2_h)(int state);
    void (*cb1_h)(int state);
    void (*cb2_h)(int state);
    void (*irq_h)(int state);
} via_t;

// The clock, for the timers (both VIAs of a board run at one)
void via_clock(uint32_t hz);
// device_start: n is the VIA's number (0 or 1), for its timers. Set the
// handlers first.
void via_start(via_t *v, int n);
void via_reset(via_t *v);
uint8_t via_read(via_t *v, int offset);
void via_write(via_t *v, int offset, uint8_t data);
void via_write_ca1(via_t *v, int state);
void via_write_ca2(via_t *v, int state);
void via_write_cb1(via_t *v, int state);
void via_write_cb2(via_t *v, int state);
