// license:BSD-3-Clause
// copyright-holders:Curt Coder
//
// vic20.c -- the Commodore VIC-20 (NTSC), from MAME 0.288's
// src/mame/commodore/vic20.cpp (vic20.h has the story), in C. The disk
// drive, the tape, the user port and the light pen aren't here: with
// nothing plugged in (MAME's -iec8 ""), the serial bus lines read back
// what the VIC-20 puts on them, and the tape's switch reads up.
//
// Copyright (c) Curt Coder and the MAME team; the changes for Parrot Cart,
// the Parrot Cart contributors. BSD-3-Clause (LICENSE).
#include "vic20.h"

#include <string.h>

#include "megacart.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define VIC20_HOT __attribute__((section(".time_critical.vic20")))
#else
#define VIC20_HOT
#endif

uint8_t vic20_basic[0x2000], vic20_kernal[0x2000], vic20_charom[0x1000];
uint8_t vic20_blk[VIC20_BLKS][0x2000];
uint8_t vic20_blk_kind[VIC20_BLKS];
bool vic20_ram3k;
uint8_t vic20_ram3k_mem[0xc00];
uint8_t vic20_ram[0x1400];
uint8_t vic20_color_ram[0x400];
uint8_t vic20_keys[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
uint8_t vic20_joy = 0xff;
m6502_t vic20_cpu;
via_t vic20_via1, vic20_via2;
uint32_t vic20_frame;
void (*vic20_frame_hook)(void);
void (*vic20_vic_tap)(uint16_t a, uint8_t v);

static uint8_t s_key_row = 0xff, s_key_col = 0xff;
static uint8_t s_iec_clk = 1, s_iec_data = 1;   // the serial bus's lines: only the VIC-20 on it
static const uint8_t *s_rd[256];               // a page's bytes, or NULL: the slow way
static uint8_t *s_wr[256];
static const uint8_t s_zero[0x400];             // the VIC's view of nothing there
static sched_screen_t s_screen;
static volatile bool s_frame_done;

enum { LINE_IRQ, LINE_NMI };

// ---- the bus ------------------------------------------------------------------------------
static uint8_t VIC20_HOT io_rd(uint16_t a) {
    if (a & 0x10) return via_read(&vic20_via1, a & 0x0f);
    if (a & 0x20) return via_read(&vic20_via2, a & 0x0f);
    if (a < 0x9010) return vic_read(a & 0x0f);
    return vic_bus_r();
}

// vic20_state::read where no page is mapped straight: the I/O, and nothing (the
// last byte the VIC read)
static uint8_t __attribute__((noinline)) VIC20_HOT slow_rd(uint16_t a) {
    if ((a & 0xfc00) == 0x9000) return io_rd(a);
    return vic_bus_r();
}

static void __attribute__((noinline)) VIC20_HOT slow_wr(uint16_t a, uint8_t v) {
    switch (a >> 10) {
    case 0x9000 >> 10:
        if (a & 0x10) via_write(&vic20_via1, a & 0x0f, v);
        else if (a & 0x20) via_write(&vic20_via2, a & 0x0f, v);
        else if (a < 0x9010) {
            if (vic20_vic_tap) vic20_vic_tap(a, v);
            vic_write(a & 0x0f, v);
        }
        break;
    case 0x9400 >> 10:
        vic20_color_ram[a & 0x3ff] = v & 0x0f;
        break;
    case 0x9c00 >> 10:
        if (mega_rom && mega_write(a, v)) vic20_reset(true);
        break;
    }
}

static inline uint8_t cpu_rd(uint16_t a) {
    const uint8_t *p = s_rd[a >> 8];
    return p ? p[a & 0xff] : slow_rd(a);
}
static inline void cpu_wr(uint16_t a, uint8_t v) {
    uint8_t *p = s_wr[a >> 8];
    if (p) p[a & 0xff] = v;
    else slow_wr(a, v);
}

uint8_t vic20_peek(uint16_t a) {
    const uint8_t *p = s_rd[a >> 8];
    return p ? p[a & 0xff] : 0xff;
}
void vic20_poke(uint16_t a, uint8_t v) {
    uint8_t *p = s_wr[a >> 8];
    if (p) p[a & 0xff] = v;
    else if ((a & 0xfc00) == 0x9400) vic20_color_ram[a & 0x3ff] = v & 0x0f;
}

#define M6502_RD(a) cpu_rd(a)
#define M6502_WR(a, v) cpu_wr(a, v)
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define M6502_HOT __attribute__((section(".time_critical.m6502")))
#endif
#ifdef VIC20_TRACE
void vic20_trace(const m6502_t *c);
#define M6502_TRACE(c) vic20_trace(c)
#endif
#include "m6502/m6502.c"

#define SCHED_CPUS 1
#define SCHED_RUN(d, n) ((void)(d), m6502_run(&vic20_cpu, (n)))
#define SCHED_ABORT(d) ((void)(d), m6502_abort(&vic20_cpu))
#define SCHED_DONE(d) ((void)(d), m6502_done(&vic20_cpu))
#include "sched/sched.c"

void vic20_map(int p, int n, const uint8_t *rd, uint8_t *wr) {
    for (int i = 0; i < n; i++) {
        s_rd[p + i] = rd ? rd + (i << 8) : NULL;
        s_wr[p + i] = wr ? wr + (i << 8) : NULL;
        // (the VIC sees $0400-$0FFF at its $2400)
        if (p + i < 0x10 && !((p + i) & 3)) vic.page[8 + ((p + i) >> 2)] = rd ? rd + (i << 8) : s_zero;
    }
}

static void map_pages(void) {
    for (int p = 0; p < 256; p++) {
        s_rd[p] = NULL;
        s_wr[p] = NULL;
    }
    for (int p = 0x00; p < 0x04; p++) s_rd[p] = s_wr[p] = &vic20_ram[p << 8];
    if (vic20_ram3k)
        for (int p = 0x04; p < 0x10; p++) s_rd[p] = s_wr[p] = &vic20_ram3k_mem[(p - 0x04) << 8];
    for (int p = 0x10; p < 0x20; p++) s_rd[p] = s_wr[p] = &vic20_ram[0x400 + ((p - 0x10) << 8)];
    static const int blk_page[VIC20_BLKS] = {0x20, 0x40, 0x60, 0xa0};
    for (int b = 0; b < VIC20_BLKS; b++)
        for (int i = 0; i < 0x20; i++) {
            const int p = blk_page[b] + i;
            if (vic20_blk_kind[b] != VIC20_NONE) s_rd[p] = &vic20_blk[b][i << 8];
            if (vic20_blk_kind[b] == VIC20_RAM) s_wr[p] = &vic20_blk[b][i << 8];
        }
    for (int p = 0x80; p < 0x90; p++) s_rd[p] = &vic20_charom[(p & 0x0f) << 8];
    for (int p = 0x94; p < 0x98; p++) s_rd[p] = &vic20_color_ram[(p & 0x03) << 8];
    for (int p = 0xc0; p < 0xe0; p++) s_rd[p] = &vic20_basic[(p & 0x1f) << 8];
    for (int p = 0xe0; p < 0x100; p++) s_rd[p] = &vic20_kernal[(p & 0x1f) << 8];
    // the VIC's 16K: the character ROM at $0000 and $1000, the RAM at $2000-$3FFF
    for (int p = 0; p < 8; p++) vic.page[p] = &vic20_charom[(p & 3) << 10];
    vic.page[8] = &vic20_ram[0];
    for (int p = 9; p < 12; p++) vic.page[p] = vic20_ram3k ? &vic20_ram3k_mem[(p - 9) << 10] : s_zero;
    for (int p = 12; p < 16; p++) vic.page[p] = &vic20_ram[0x400 + ((p - 12) << 10)];
    vic.color = vic20_color_ram;
    if (mega_rom) mega_map();
}

// ---- the VIAs' ports ----------------------------------------------------------------------
static uint8_t via1_pa_r(void) {
    uint8_t data = 0;
    data |= s_iec_clk;
    data |= (uint8_t)(s_iec_data << 1);
    const uint8_t joy = vic20_joy;
    data |= (uint8_t)((joy & 1) << 2);              // (the user port's pull-ups on m_user_joy0-2)
    data |= (uint8_t)(((joy >> 1) & 1) << 3);
    data |= (uint8_t)(((joy >> 2) & 1) << 4);
    data |= (uint8_t)(((joy >> 5) & 1) << 5);
    data |= 1 << 6;                                 // the tape's switch: no tape playing
    return data;
}
static uint8_t via2_pa_r(void) {
    uint8_t data = 0xff;
    for (int i = 0; i < 8; i++)
        if (!(s_key_col & (1 << i))) data &= vic20_keys[i];
    return data;
}
static uint8_t via2_pb_r(void) {
    uint8_t data = 0xff;
    data &= (uint8_t)((((vic20_joy >> 3) & 1) << 7) | 0x7f);
    for (int i = 0; i < 8; i++)
        if (!(s_key_row & (1 << i)))
            for (int c = 0; c < 8; c++)
                if (!(vic20_keys[c] & (1 << i))) data &= (uint8_t)~(1 << c);
    return data;
}
static void via2_pa_w(uint8_t data) { s_key_row = data; }
static void via2_pb_w(uint8_t data) { s_key_col = data; }
static void via2_ca2_w(int state) { s_iec_clk = !state; }
static void via2_cb2_w(int state) { s_iec_data = !state; }
static void via1_irq(int state) { sched_set_input(LINE_NMI, state); }
static void via2_irq(int state) { sched_set_input(LINE_IRQ, state); }
static void cpu_irq(int state) { m6502_set_irq(&vic20_cpu, state); }
static void cpu_nmi(int state) { m6502_set_nmi(&vic20_cpu, state); }

void vic20_restore(bool down) { via_write_ca1(&vic20_via1, down ? 0 : 1); }

// ---- the screen ---------------------------------------------------------------------------
static void screen_frame(void) {
    vic20_frame++;
    s_frame_done = true;
    if (vic20_frame_hook) vic20_frame_hook();
}

// set_refresh_hz(60), set_size(208, 261), set_visarea(4, 203, 10, 257),
// set_vblank_time(2500 us): screen_device::configure's times
static void screen_config(sched_screen_t *s) {
    memset(s, 0, sizeof *s);
    s->width = VIC_PITCH;
    s->height = VIC_LINES;
    s->vis_bottom = VIC_VIS_Y + VIC_VIS_H - 1;
    s->frame = SCHED_HZ(60);
    s->scan = s->frame / VIC_LINES;
    s->pixel = s->frame / ((sched_time_t)VIC_LINES * VIC_PITCH);
    s->vblank_period = SCHED_USEC(2500);
}

// ---- the resets ---------------------------------------------------------------------------
// MAME's: every device's, then machine_reset's
static void reset_all(void) {
    for (int pass = 0; pass < 2; pass++) {
        sched_reset_cpu(0);
        m6502_reset(&vic20_cpu);
        via_reset(&vic20_via1);
        via_reset(&vic20_via2);
        vic_reset();
    }
}

static void do_reset(int soft) {
    if (mega_rom) {
        mega_reset(soft);
        mega_map();
    }
    reset_all();
}

void vic20_reset(bool soft) { sched_synchronize(do_reset, soft); }

// ---- power on -----------------------------------------------------------------------------
void vic20_power_on(void) {
    sched_init();
    sched_cpu(0, VIC20_CLOCK, 1, 1);
    sched_line(LINE_IRQ, 0, SCHED_LINE_NORMAL, 0, cpu_irq);
    sched_line(LINE_NMI, 0, SCHED_LINE_NORMAL, 0, cpu_nmi);
    m6502_init(&vic20_cpu);
    // machine_start: the RAM's pattern
    uint8_t data = 0xff;
    for (unsigned o = 0; o < sizeof vic20_ram; o++) {
        vic20_ram[o] = data;
        if (!(o % 64)) data ^= 0xff;
    }
    memset(vic20_color_ram, 0, sizeof vic20_color_ram);
    if (vic20_ram3k) memset(vic20_ram3k_mem, 0, sizeof vic20_ram3k_mem);
    for (int b = 0; b < VIC20_BLKS; b++)
        if (vic20_blk_kind[b] == VIC20_RAM) memset(vic20_blk[b], 0, sizeof vic20_blk[b]);
    if (mega_rom) mega_power_on();
    s_key_row = s_key_col = 0xff;
    s_iec_clk = s_iec_data = 1;
    map_pages();
    // the devices' starts, in MAME's order
    via_clock(VIC20_CLOCK);
    memset(&vic20_via1, 0, sizeof vic20_via1);
    memset(&vic20_via2, 0, sizeof vic20_via2);
    vic20_via1.in_a_h = via1_pa_r;
    vic20_via1.irq_h = via1_irq;
    vic20_via2.in_a_h = via2_pa_r;
    vic20_via2.in_b_h = via2_pb_r;
    vic20_via2.out_a_h = via2_pa_w;
    vic20_via2.out_b_h = via2_pb_w;
    vic20_via2.ca2_h = via2_ca2_w;
    vic20_via2.cb2_h = via2_cb2_w;
    vic20_via2.irq_h = via2_irq;
    via_start(&vic20_via1, 0);
    via_start(&vic20_via2, 1);
    screen_config(&s_screen);
    sched_screen_start(&s_screen, screen_frame, NULL);
    vic_start(s_screen.scan, VIC20_CLOCK);
    // the user port's pull-ups (its device_start): VIA 1's CB1, then CB2
    via_write_cb1(&vic20_via1, 1);
    via_write_cb2(&vic20_via1, 1);
    // the resets, then machine_reset's
    reset_all();
    via_write_ca1(&vic20_via1, 1);                  // RESTORE up
    vic20_frame = 0;
    memset(vic_bitmap, vic_pen[0], sizeof vic_bitmap);
}

void vic20_run_frame(void) {
    s_frame_done = false;
    while (!s_frame_done) sched_timeslice();
}
