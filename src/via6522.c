// license:BSD-3-Clause
// copyright-holders:Peter Trauner, Mathis Rosenhauer
//
// via6522.c -- the MOS 6522 VIA, from MAME 0.288's
// src/devices/machine/6522via.cpp (via6522.h has the story), in C.
//
// Copyright (c) Peter Trauner, Mathis Rosenhauer and the MAME team; the
// changes for Parrot Cart, the Parrot Cart contributors. BSD-3-Clause
// (LICENSE).
#include "via6522.h"

#include <stddef.h>

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define VIA_HOT __attribute__((section(".time_critical.via")))
#else
#define VIA_HOT
#endif

// PCR
#define CA1_LOW_TO_HIGH(c) ((c) & 0x01)
#define CA1_HIGH_TO_LOW(c) (!((c) & 0x01))
#define CB1_LOW_TO_HIGH(c) ((c) & 0x10)
#define CB1_HIGH_TO_LOW(c) (!((c) & 0x10))
#define CA2_INPUT(c) (!((c) & 0x08))
#define CA2_LOW_TO_HIGH(c) (((c) & 0x0c) == 0x04)
#define CA2_HIGH_TO_LOW(c) (((c) & 0x0c) == 0x00)
#define CA2_IND_IRQ(c) (((c) & 0x0a) == 0x02)
#define CA2_AUTO_HS(c) (((c) & 0x0c) == 0x08)
#define CA2_PULSE_OUTPUT(c) (((c) & 0x0e) == 0x0a)
#define CA2_FIX_OUTPUT(c) (((c) & 0x0c) == 0x0c)
#define CA2_OUTPUT_LEVEL(c) (((c) & 0x02) >> 1)
#define CB2_INPUT(c) (!((c) & 0x80))
#define CB2_LOW_TO_HIGH(c) (((c) & 0xc0) == 0x40)
#define CB2_HIGH_TO_LOW(c) (((c) & 0xc0) == 0x00)
#define CB2_IND_IRQ(c) (((c) & 0xa0) == 0x20)
#define CB2_AUTO_HS(c) (((c) & 0xc0) == 0x80)
#define CB2_PULSE_OUTPUT(c) (((c) & 0xe0) == 0xa0)
#define CB2_FIX_OUTPUT(c) (((c) & 0xc0) == 0xc0)
#define CB2_OUTPUT_LEVEL(c) (((c) & 0x20) >> 5)
// ACR
#define PA_LATCH_ENABLE(c) ((c) & 0x01)
#define PB_LATCH_ENABLE(c) ((c) & 0x02)
#define SR_DISABLED(c) (!((c) & 0x1c))
#define SI_T2_CONTROL(c) (((c) & 0x1c) == 0x04)
#define SI_O2_CONTROL(c) (((c) & 0x1c) == 0x08)
#define SI_EXT_CONTROL(c) (((c) & 0x1c) == 0x0c)
#define SO_T2_RATE(c) (((c) & 0x1c) == 0x10)
#define SO_T2_CONTROL(c) (((c) & 0x1c) == 0x14)
#define SO_O2_CONTROL(c) (((c) & 0x1c) == 0x18)
#define SO_EXT_CONTROL(c) (((c) & 0x1c) == 0x1c)
#define T1_SET_PB7(c) ((c) & 0x80)
#define T1_CONTINUOUS(c) ((c) & 0x40)
#define T2_COUNT_PB6(c) ((c) & 0x20)

#define INT_CA2 0x01
#define INT_CA1 0x02
#define INT_SR 0x04
#define INT_CB2 0x08
#define INT_CB1 0x10
#define INT_T2 0x20
#define INT_T1 0x40
#define INT_ANY 0x80

#define IFR_DELAY 3
#define TIMER1_VALUE(v) ((v)->t1ll + ((v)->t1lh << 8))
#define TIMER2_VALUE(v) ((v)->t2ll + ((v)->t2lh << 8))

enum { VIA_PB, VIA_PA, VIA_DDRB, VIA_DDRA, VIA_T1CL, VIA_T1CH, VIA_T1LL, VIA_T1LH,
       VIA_T2CL, VIA_T2CH, VIA_SR, VIA_ACR, VIA_PCR, VIA_IFR, VIA_IER, VIA_PANH };

static uint32_t s_clock = 1000000;
static sched_time_t s_apc = SCHED_SEC / 1000000;   // HZ_TO_ATTOSECONDS(clock)
static via_t *s_via[2];

void via_clock(uint32_t hz) {
    s_clock = hz;
    s_apc = SCHED_SEC / (sched_time_t)hz;
}

// device_t's clocks_to_attotime and attotime_to_clocks (times under a second here)
static inline sched_time_t clocks_to_time(uint32_t n) {
    if (n < s_clock) return (sched_time_t)n * s_apc;
    return (sched_time_t)(n / s_clock) * SCHED_SEC + (sched_time_t)(n % s_clock) * s_apc;
}
static inline uint64_t time_to_clocks(sched_time_t t) {
    if (t < SCHED_SEC) return (uint64_t)(t / s_apc);
    return (uint64_t)(t / SCHED_SEC) * s_clock + (uint64_t)((t % SCHED_SEC) / s_apc);
}

// machine().time() whole, and a difference of two (MAME's attotime arithmetic)
static via_abstime_t abs_now(void) {
    sched_time_t t = sched_now();
    via_abstime_t a;
    int64_t s = (int64_t)sched_epoch();
    while (t >= SCHED_SEC) { t -= SCHED_SEC; s++; }
    while (t < 0) { t += SCHED_SEC; s--; }
    a.sec = (uint32_t)s;
    a.as = t;
    return a;
}
static uint64_t clocks_since(via_abstime_t then) {
    const via_abstime_t now = abs_now();
    int64_t s = (int64_t)now.sec - (int64_t)then.sec;
    sched_time_t as = now.as - then.as;
    if (as < 0) { as += SCHED_SEC; s--; }
    if (s < 0) return 0;
    return (uint64_t)s * s_clock + (uint64_t)(as / s_apc);
}

static void output_irq(via_t *v) {
    if (v->ier & v->ifr & 0x7f) {
        if ((v->ifr & INT_ANY) == 0) {
            v->ifr |= INT_ANY;
            if (v->irq_h) v->irq_h(SCHED_ASSERT_LINE);
        }
    } else if (v->ifr & INT_ANY) {
        v->ifr &= (uint8_t)~INT_ANY;
        if (v->irq_h) v->irq_h(SCHED_CLEAR_LINE);
    }
}
static void set_int(via_t *v, int data) {
    if (!(v->ifr & data)) {
        v->ifr |= (uint8_t)data;
        output_irq(v);
    }
}
static void clear_int(via_t *v, int data) {
    if (v->ifr & data) {
        v->ifr &= (uint8_t)~data;
        output_irq(v);
    }
}
#define CLR_PA_INT(v) clear_int(v, INT_CA1 | ((!CA2_IND_IRQ((v)->pcr)) ? INT_CA2 : 0))
#define CLR_PB_INT(v) clear_int(v, INT_CB1 | ((!CB2_IND_IRQ((v)->pcr)) ? INT_CB2 : 0))

static uint16_t get_counter1_value(via_t *v) {
    if (v->t1_active) return (uint16_t)(time_to_clocks(sched_timer_remaining(v->t1)) - IFR_DELAY);
    return (uint16_t)(0xffff - clocks_since(v->time1));
}

// (counter2_decrement: PB6's pulses count T2 down in MAME's write_pb; nothing
// drives the VIC-20's PB6, so it's left out)

static uint8_t input_pa(via_t *v) {
    if (v->in_a_h) return (uint8_t)((v->in_a & ~v->ddr_a & v->in_a_h()) | (v->out_a & v->ddr_a));
    return (uint8_t)((v->out_a | ~v->ddr_a) & v->in_a);
}
static void output_pa(via_t *v) {
    const uint8_t pa = (uint8_t)((v->out_a & v->ddr_a) | ~v->ddr_a);
    if (v->out_a_h) v->out_a_h(pa);
}
static uint8_t input_pb(via_t *v) {
    uint8_t pb = (uint8_t)(v->in_b & ~v->ddr_b);
    if (v->ddr_b != 0xff && v->in_b_h) pb &= v->in_b_h();
    pb |= v->out_b & v->ddr_b;
    if (T1_SET_PB7(v->acr)) pb = (uint8_t)((pb & 0x7f) | (v->t1_pb7 << 7));
    return pb;
}
static void output_pb(via_t *v) {
    uint8_t pb = (uint8_t)((v->out_b & v->ddr_b) | ~v->ddr_b);
    if (T1_SET_PB7(v->acr)) pb = (uint8_t)((pb & 0x7f) | (v->t1_pb7 << 7));
    if (v->out_b_h) v->out_b_h(pb);
}
#define CA2_OUT(v) do { if ((v)->ca2_h) (v)->ca2_h((v)->out_ca2); } while (0)
#define CB1_OUT(v) do { if ((v)->cb1_h) (v)->cb1_h((v)->out_cb1); } while (0)
#define CB2_OUT(v) do { if ((v)->cb2_h) (v)->cb2_h((v)->out_cb2); } while (0)

static void shift_out(via_t *v) {
    if (v->shift_counter & 1) {
        v->out_cb2 = (v->sr >> 7) & 1;
        v->sr = (uint8_t)((v->sr << 1) | v->out_cb2);
        CB2_OUT(v);
        if (v->shift_counter == 1 && SO_EXT_CONTROL(v->acr)) set_int(v, INT_SR);
    } else if (!SO_T2_RATE(v->acr)) {
        if (v->shift_counter == 0 && (SO_O2_CONTROL(v->acr) || SO_T2_CONTROL(v->acr))) set_int(v, INT_SR);
    }
    v->shift_counter = (v->shift_counter - 1) & 0x0f;
}
static void shift_in(via_t *v) {
    if (!(v->shift_counter & 1)) {
        v->sr = (uint8_t)((v->sr << 1) | (v->in_cb2 & 1));
        if (v->shift_counter == 0 && !SR_DISABLED(v->acr))
            sched_timer_adjust(v->shift_irq_timer, sched_time_div(clocks_to_time(2), 2), v == s_via[1], SCHED_NEVER);
    }
    v->shift_counter = (v->shift_counter - 1) & 0x0f;
}

static void shift_irq_tick(int param) {
    via_t *v = s_via[param];
    set_int(v, INT_SR);
    sched_timer_adjust(v->shift_irq_timer, SCHED_NEVER, param, SCHED_NEVER);
}
static void shift_tick(int param) {
    via_t *v = s_via[param];
    v->out_cb1 ^= 1;
    CB1_OUT(v);
    if (SO_T2_RATE(v->acr) || SO_T2_CONTROL(v->acr) || SO_O2_CONTROL(v->acr)) shift_out(v);
    else if (SI_T2_CONTROL(v->acr) || SI_O2_CONTROL(v->acr)) shift_in(v);
    if (SO_T2_RATE(v->acr) || (v->shift_counter < 0x0f)) {
        if (SI_O2_CONTROL(v->acr) || SO_O2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, clocks_to_time(1), param, SCHED_NEVER);
        else if (SO_T2_RATE(v->acr) || SO_T2_CONTROL(v->acr) || SI_T2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, sched_time_div(clocks_to_time(v->t2ll + 2u), 2), param, SCHED_NEVER);
        else
            sched_timer_adjust(v->shift_timer, SCHED_NEVER, param, SCHED_NEVER);
    }
}
static void VIA_HOT t1_tick(int param) {
    via_t *v = s_via[param];
    if (T1_CONTINUOUS(v->acr)) {
        if (TIMER1_VALUE(v) > 0) v->t1_pb7 = !v->t1_pb7;
        sched_timer_adjust(v->t1, clocks_to_time((uint32_t)TIMER1_VALUE(v) + IFR_DELAY), param, SCHED_NEVER);
    } else {
        v->t1_pb7 = 1;
        v->t1_active = 0;
        v->time1 = abs_now();
    }
    if (T1_SET_PB7(v->acr)) output_pb(v);
    set_int(v, INT_T1);
}
static void t2_tick(int param) {
    via_t *v = s_via[param];
    v->t2_active = 0;
    v->time2 = abs_now();
    set_int(v, INT_T2);
}
static void ca2_tick(int param) {
    via_t *v = s_via[param];
    v->out_ca2 = 1;
    CA2_OUT(v);
}

void via_start(via_t *v, int n) {
    s_via[n] = v;
    // the constructor's
    v->in_cb1 = 0;
    v->in_cb2 = 0;
    v->acr = 0;
    v->in_a = 0xff;
    v->in_ca1 = 0;
    v->in_ca2 = 0;
    v->in_b = 0xff;
    v->pcr = 0;
    // device_start's
    v->t1ll = 0xf3;
    v->t1lh = 0xb5;
    v->t2ll = 0xff;
    v->t2lh = 0xff;
    v->time1 = abs_now();
    v->time2 = abs_now();
    v->t1 = sched_timer_alloc(t1_tick);
    v->t2 = sched_timer_alloc(t2_tick);
    v->ca2_timer = sched_timer_alloc(ca2_tick);
    v->shift_timer = sched_timer_alloc(shift_tick);
    v->shift_irq_timer = sched_timer_alloc(shift_irq_tick);
    v->out_a = 0;
    v->out_ca2 = 0;
    v->ddr_a = 0;
    v->latch_a = 0;
    v->out_b = 0;
    v->out_cb1 = 0;
    v->out_cb2 = 0;
    v->ddr_b = 0;
    v->latch_b = 0;
    v->t1cl = 0xff;
    v->t1ch = 0xff;
    v->t2cl = 0xff;
    v->t2ch = 0xff;
    v->sr = 0;
    v->pcr = 0;
    v->acr = 0;
    v->ier = 0;
    v->ifr = 0;
    v->t1_active = 0;
    v->t1_pb7 = 0;
    v->t2_active = 0;
    v->shift_counter = 0;
}

static int via_n(const via_t *v) { return v == s_via[1]; }

void via_reset(via_t *v) {
    const int n = via_n(v);
    v->out_a = 0;
    v->out_ca2 = 1;
    v->ddr_a = 0;
    v->latch_a = 0;
    v->out_b = 0;
    v->out_cb1 = 1;
    v->out_cb2 = 1;
    v->ddr_b = 0;
    v->latch_b = 0;
    v->pcr = 0;
    v->acr = 0;
    v->ier = 0;
    v->ifr = 0;
    v->t1_active = 0;
    v->t1_pb7 = 1;
    v->t2_active = 0;
    output_pa(v);
    output_pb(v);
    CA2_OUT(v);
    CB1_OUT(v);
    CB2_OUT(v);
    sched_timer_adjust(v->t1, SCHED_NEVER, n, SCHED_NEVER);
    sched_timer_adjust(v->t2, SCHED_NEVER, n, SCHED_NEVER);
    sched_timer_adjust(v->ca2_timer, SCHED_NEVER, n, SCHED_NEVER);
    sched_timer_adjust(v->shift_timer, SCHED_NEVER, n, SCHED_NEVER);
    sched_timer_adjust(v->shift_irq_timer, SCHED_NEVER, n, SCHED_NEVER);
}

uint8_t VIA_HOT via_read(via_t *v, int offset) {
    int val = 0;
    const int n = via_n(v);
    switch (offset & 0xf) {
    case VIA_PB:
        if (PB_LATCH_ENABLE(v->acr) && (v->ifr & INT_CB1)) val = v->latch_b;
        else val = input_pb(v);
        CLR_PB_INT(v);
        break;
    case VIA_PA:
        if (PA_LATCH_ENABLE(v->acr) && (v->ifr & INT_CA1)) val = v->latch_a;
        else val = input_pa(v);
        CLR_PA_INT(v);
        if (v->out_ca2 && (CA2_PULSE_OUTPUT(v->pcr) || CA2_AUTO_HS(v->pcr))) {
            v->out_ca2 = 0;
            CA2_OUT(v);
        }
        if (CA2_PULSE_OUTPUT(v->pcr)) sched_timer_adjust(v->ca2_timer, clocks_to_time(1), n, SCHED_NEVER);
        break;
    case VIA_PANH:
        if (PA_LATCH_ENABLE(v->acr) && (v->ifr & INT_CA1)) val = v->latch_a;
        else val = input_pa(v);
        break;
    case VIA_DDRB: val = v->ddr_b; break;
    case VIA_DDRA: val = v->ddr_a; break;
    case VIA_T1CL:
        clear_int(v, INT_T1);
        val = get_counter1_value(v) & 0xff;
        break;
    case VIA_T1CH: val = get_counter1_value(v) >> 8; break;
    case VIA_T1LL: val = v->t1ll; break;
    case VIA_T1LH: val = v->t1lh; break;
    case VIA_T2CL:
        clear_int(v, INT_T2);
        if (v->t2_active && sched_timer_enabled(v->t2)) val = (int)(time_to_clocks(sched_timer_remaining(v->t2)) & 0xff);
        else if (T2_COUNT_PB6(v->acr)) val = v->t2cl;
        else val = (int)((0x10000 - (clocks_since(v->time2) & 0xffff) - 1) & 0xff);
        break;
    case VIA_T2CH:
        if (v->t2_active && sched_timer_enabled(v->t2)) val = (int)((time_to_clocks(sched_timer_remaining(v->t2)) >> 8) & 0xff);
        else if (T2_COUNT_PB6(v->acr)) val = v->t2ch;
        else val = (int)(((0x10000 - (clocks_since(v->time2) & 0xffff) - 1) >> 8) & 0xff);
        break;
    case VIA_SR:
        val = v->sr;
        if (!(SI_EXT_CONTROL(v->acr) || SO_EXT_CONTROL(v->acr))) {
            v->out_cb1 = 1;
            CB1_OUT(v);
            v->shift_counter = 0x0f;
        } else
            v->shift_counter = v->in_cb1 ? 0x0f : 0x10;
        clear_int(v, INT_SR);
        if (SI_O2_CONTROL(v->acr) || SO_O2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, sched_time_div(clocks_to_time(7), 2), n, SCHED_NEVER);
        else if (SI_T2_CONTROL(v->acr) || SO_T2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, sched_time_div(clocks_to_time(v->t2ll + 2u), 2), n, SCHED_NEVER);
        else if (!SO_T2_RATE(v->acr))
            sched_timer_adjust(v->shift_timer, SCHED_NEVER, n, SCHED_NEVER);
        break;
    case VIA_PCR: val = v->pcr; break;
    case VIA_ACR: val = v->acr; break;
    case VIA_IER: val = v->ier | 0x80; break;
    case VIA_IFR: val = v->ifr; break;
    }
    return (uint8_t)val;
}

void VIA_HOT via_write(via_t *v, int offset, uint8_t data) {
    const int n = via_n(v);
    switch (offset & 0x0f) {
    case VIA_PB:
        v->out_b = data;
        if (v->ddr_b != 0) output_pb(v);
        CLR_PB_INT(v);
        if (v->out_cb2 && (CB2_PULSE_OUTPUT(v->pcr) || CB2_AUTO_HS(v->pcr))) {
            v->out_cb2 = 0;
            CB2_OUT(v);
        }
        // (CB2_PULSE_OUTPUT: MAME's cb2 timer has no callback)
        break;
    case VIA_PA:
        v->out_a = data;
        if (v->ddr_a != 0) output_pa(v);
        CLR_PA_INT(v);
        if (v->out_ca2 && (CA2_PULSE_OUTPUT(v->pcr) || CA2_AUTO_HS(v->pcr))) {
            v->out_ca2 = 0;
            CA2_OUT(v);
        }
        if (CA2_PULSE_OUTPUT(v->pcr)) sched_timer_adjust(v->ca2_timer, clocks_to_time(1), n, SCHED_NEVER);
        break;
    case VIA_PANH:
        v->out_a = data;
        if (v->ddr_a != 0) output_pa(v);
        break;
    case VIA_DDRB:
        if (data != v->ddr_b) {
            v->ddr_b = data;
            output_pb(v);
        }
        break;
    case VIA_DDRA:
        if (v->ddr_a != data) {
            v->ddr_a = data;
            output_pa(v);
        }
        break;
    case VIA_T1CL:
    case VIA_T1LL: v->t1ll = data; break;
    case VIA_T1LH:
        v->t1lh = data;
        clear_int(v, INT_T1);
        break;
    case VIA_T1CH:
        v->t1ch = v->t1lh = data;
        v->t1cl = v->t1ll;
        clear_int(v, INT_T1);
        v->t1_pb7 = 0;
        if (T1_SET_PB7(v->acr)) output_pb(v);
        sched_timer_adjust(v->t1, clocks_to_time((uint32_t)TIMER1_VALUE(v) + IFR_DELAY), n, SCHED_NEVER);
        v->t1_active = 1;
        break;
    case VIA_T2CL: v->t2ll = data; break;
    case VIA_T2CH:
        v->t2ch = v->t2lh = data;
        v->t2cl = v->t2ll;
        clear_int(v, INT_T2);
        if (!T2_COUNT_PB6(v->acr)) {
            sched_timer_adjust(v->t2, clocks_to_time((uint32_t)TIMER2_VALUE(v) + IFR_DELAY), n, SCHED_NEVER);
            v->t2_active = 1;
        } else {
            v->t2_active = 1;
            v->time2 = abs_now();
        }
        break;
    case VIA_SR:
        v->sr = data;
        if (!(SI_EXT_CONTROL(v->acr) || SO_EXT_CONTROL(v->acr))) {
            v->out_cb1 = 1;
            CB1_OUT(v);
            v->shift_counter = 0x0f;
        } else
            v->shift_counter = v->in_cb1 ? 0x0f : 0x10;
        clear_int(v, INT_SR);
        if (SO_O2_CONTROL(v->acr) || SI_O2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, sched_time_div(clocks_to_time(6), 2), n, SCHED_NEVER);
        else if (SO_T2_RATE(v->acr) || SO_T2_CONTROL(v->acr) || SI_T2_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, sched_time_div(clocks_to_time(v->t2ll + 2u), 2), n, SCHED_NEVER);
        else
            sched_timer_adjust(v->shift_timer, SCHED_NEVER, n, SCHED_NEVER);
        break;
    case VIA_PCR:
        v->pcr = data;
        if (CA2_FIX_OUTPUT(data) && v->out_ca2 != CA2_OUTPUT_LEVEL(data)) {
            v->out_ca2 = CA2_OUTPUT_LEVEL(data);
            CA2_OUT(v);
        }
        if (CB2_FIX_OUTPUT(data) && v->out_cb2 != CB2_OUTPUT_LEVEL(data)) {
            v->out_cb2 = CB2_OUTPUT_LEVEL(data);
            CB2_OUT(v);
        }
        break;
    case VIA_ACR: {
        const uint16_t counter1 = get_counter1_value(v);
        v->acr = data;
        output_pb(v);
        if (SR_DISABLED(v->acr) || SI_EXT_CONTROL(v->acr) || SO_EXT_CONTROL(v->acr))
            sched_timer_adjust(v->shift_timer, SCHED_NEVER, n, SCHED_NEVER);
        if (T1_CONTINUOUS(v->acr)) {
            sched_timer_adjust(v->t1, clocks_to_time((uint32_t)counter1 + IFR_DELAY), n, SCHED_NEVER);
            v->t1_active = 1;
        }
        if (SI_T2_CONTROL(v->acr) || SI_O2_CONTROL(v->acr) || SI_EXT_CONTROL(v->acr)) {
            v->out_cb2 = 1;
            CB2_OUT(v);
        }
        break;
    }
    case VIA_IER:
        if (data & 0x80) v->ier |= data & 0x7f;
        else v->ier &= (uint8_t)~(data & 0x7f);
        output_irq(v);
        break;
    case VIA_IFR:
        clear_int(v, data & 0x7f);
        break;
    }
}

void via_write_ca1(via_t *v, int state) {
    if (v->in_ca1 != state) {
        v->in_ca1 = (uint8_t)state;
        if ((v->in_ca1 && CA1_LOW_TO_HIGH(v->pcr)) || (!v->in_ca1 && CA1_HIGH_TO_LOW(v->pcr))) {
            if (PA_LATCH_ENABLE(v->acr)) v->latch_a = input_pa(v);
            set_int(v, INT_CA1);
            if (!v->out_ca2 && CA2_AUTO_HS(v->pcr)) {
                v->out_ca2 = 1;
                CA2_OUT(v);
            }
        }
    }
}
void via_write_ca2(via_t *v, int state) {
    if (v->in_ca2 != state) {
        v->in_ca2 = (uint8_t)state;
        if (CA2_INPUT(v->pcr))
            if ((v->in_ca2 && CA2_LOW_TO_HIGH(v->pcr)) || (!v->in_ca2 && CA2_HIGH_TO_LOW(v->pcr))) set_int(v, INT_CA2);
    }
}
void via_write_cb1(via_t *v, int state) {
    if (v->in_cb1 != state) {
        v->in_cb1 = (uint8_t)state;
        if ((v->in_cb1 && CB1_LOW_TO_HIGH(v->pcr)) || (!v->in_cb1 && CB1_HIGH_TO_LOW(v->pcr))) {
            if (PB_LATCH_ENABLE(v->acr)) v->latch_b = input_pb(v);
            set_int(v, INT_CB1);
            if (!v->out_cb2 && CB2_AUTO_HS(v->pcr)) {
                v->out_cb2 = 1;
                if (v->cb2_h) v->cb2_h(1);
            }
        }
        if (SO_EXT_CONTROL(v->acr)) shift_out(v);
        else if (SI_EXT_CONTROL(v->acr) || SR_DISABLED(v->acr)) shift_in(v);
    }
}
void via_write_cb2(via_t *v, int state) {
    if (v->in_cb2 != state) {
        v->in_cb2 = (uint8_t)state;
        if (CB2_INPUT(v->pcr))
            if ((v->in_cb2 && CB2_LOW_TO_HIGH(v->pcr)) || (!v->in_cb2 && CB2_HIGH_TO_LOW(v->pcr))) set_int(v, INT_CB2);
    }
}
