// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// bench.c -- a list's work on the cart's M33, for tools/armcount: a
// VIC-20 frame, the picture's bands into lib/nescv when it wants one, the
// sound's bytes and the list, as src/main.c's loop does them. The BIOS
// zip and the game's zip come from armcount's --load; the joystick plays
// test/vic20/play.script's way (F1, then the stick round and fire).
//
//   tools/armcount/build.sh /tmp/vic20bench.elf test/vic20/bench.c src/vic20.c src/vicload.c \
//       src/vicsound.c src/vicpic.c lib/arcade/arcroms.c lib/scalen/scalen.c sdk/firmware/revc/sdk/swzip.c \
//       --hot lib/nescv/nescv.c src/via6522.c src/vic6560.c src/vicview.c \
//       -- -Os -Isrc -DNESCV_FAST_KEYS -DNESCV_MEMO_BITS=10 -DCVF_CTRL2
//   ~/armcount-venv/bin/python3 tools/armcount/armcount.py /tmp/vic20bench.elf \
//       --load bench_bios=vic20.zip --load bench_game="Gorf (Japan, USA).zip" \
//       --lists 3600 --from 2 --print pictures --print bands --print cut
//
// src/main.c starts a VIC-20 frame only once the console has taken the
// last list, so any list over its 16.77 ms is run again: count those with
// --each. armcount's "late" lets the SDK hold one more list, as 0.1.0 did.
//
// On the Mac (tools/armcount/host.sh, the same files), BENCH_DATA=vic20.zip
// and BENCH_GAME=game.zip: it prints the lists' time on this computer and
// the most bands one picture changed, to find the busiest games to count.
#include <stdint.h>
#include <string.h>
#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
#endif

#include "arcade/arcroms.h"
#include "benchclock.h"
#include "nescv/nescv.h"
#include "vic20.h"
#include "vicload.h"
#include "vicpic.h"
#include "vicsound.h"

uint8_t bench_bios[16384];
uint8_t bench_game[49152];
uint32_t pictures, lists, bands, most_bands, big_pictures, cut;

static nescv_t enc;
static uint8_t list[NESCV_LIST_MAX];
static vicpic_t pic;
static vicsound_t snd;
static vicload_t load;

// play.script's inputs, by list
static void inputs(uint32_t n) {
    uint8_t j = 0xff;
    memset(vic20_keys, 0xff, sizeof vic20_keys);
    if (n >= 300 && n < 310) j &= ~0x20;
    if (n >= 400 && n < 410) vic20_keys[4] &= ~0x80;            // F1
    if (n >= 480 && n < 490) vic20_keys[4] &= ~0x01;            // space
    if (n >= 540 && n < 550) vic20_keys[1] &= ~0x80;            // return
    if (n >= 600) {
        static const uint8_t dirs[8] = {0x04, 0x08, 0x01, 0x02, 0x05, 0x0a, 0x06, 0x09};
        const uint32_t i = (n - 600) / 37, at = (n - 600) % 37;
        if (at < 25) {
            j &= (uint8_t)~dirs[i % 8];
            if (i % 3 == 0) j &= ~0x20;
        }
        if (i % 10 == 9 && at >= 27 && at < 33) vic20_keys[4] &= ~0x80;
    }
    vic20_joy = j;
}

static uint32_t clock_us(void) { return bench_us(); }

static void bench_list(void) {
    const uint32_t t = bench_us();
    lists++;
    inputs(lists);
    vic20_run_frame();
    if (vic20_frame == VICLOAD_TYPE_FRAME && (load.prg || load.type[0])) vicload_inject(&load);
    if (vicpic_send(&pic, &enc, clock_us, t + 12000)) {   // (src/main.c's PICTURE_US)
        pictures++;
        const uint32_t n = pic.bands - bands;   // (the first picture is all 24)
        if (lists > 1 && n > most_bands) most_bands = n;
        if (lists > 1 && n >= 16) big_pictures++;
    }
    bands = pic.bands;
    cut = pic.cut;
    uint8_t psg[11];
    const int npsg = vicsound_psg(&snd, vic.reg, psg);
    (void)nescv_tv_frame(&enc, psg, npsg, list);
}

#ifdef BENCH_HOST
void bench_mark(void) {
    static uint32_t limit, t0, last, slowest;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = last = bench_us();
    }
    const uint32_t now = bench_us();
    if (lists > 2 && now - last > slowest) slowest = now - last;
    last = now;
    if (lists >= limit) {
        printf("%u lists, %u pictures, %u bands (at most %u in one, %u pictures with 16 or more) in %u ms, slowest list %u us, on this computer\n",
               (unsigned)lists, (unsigned)pictures, (unsigned)bands, (unsigned)most_bands, (unsigned)big_pictures,
               (unsigned)((now - t0) / 1000), (unsigned)slowest);
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

int main(void) {
    bench_load(bench_bios, sizeof bench_bios);
#ifdef BENCH_HOST
    {
        const char *g = getenv("BENCH_GAME");
        FILE *f = g && *g ? fopen(g, "rb") : NULL;
        if (f) {
            (void)fread(bench_game, 1, sizeof bench_game, f);
            fclose(f);
        }
    }
#endif
    arc_rom_t roms[3] = {{"901486-01", 0x2000, 0xdb4c43c1, vic20_basic},
                         {"901486-06", 0x2000, 0xe5e7c174, vic20_kernal},
                         {"901460-03", 0x1000, 0x83e032a6, vic20_charom}};
    static uint8_t buf[0x6000];
    arc_roms_take_mem(bench_bios, arc_zip_size(bench_bios, sizeof bench_bios), roms, 3, 0, buf, sizeof buf);
    const uint32_t size = arc_zip_size(bench_game, sizeof bench_game);
    if (size) vicload("game.zip", bench_game, size, vicload_prg, VICLOAD_SCRATCH, false, &load);
    nescv_init(&enc);
    vicpic_init(&pic);
    memcpy(vic_pen, vicview_tms, sizeof vic_pen);
    vicsound_init(&snd);
    vic20_power_on();
    for (;;) {
        bench_list();
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) {
    (void)n;
    return (void *)-1;
}
#endif
