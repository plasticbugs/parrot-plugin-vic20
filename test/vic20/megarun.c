// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// megarun.c -- starts every item of a Mega-Cart's menus on the Mac, and says
// which of them run. You need the ROM, which isn't in the repository.
//
//   megarun -bios vic20.zip -rom MEGACART.rom [-frames 1800] [-pix DIR] [-only TEXT] [-list]
//
// To build it, from the repository's folder after test/vic20/mk.sh:
//
//   cc -O2 -std=c11 -DMEGA_TEST -DARC_ROMS_NO_CARD -Isrc -Ilib -Isdk/firmware/revc/sdk -Itools/mame-compare
//      test/vic20/megarun.c src/vic20.c src/via6522.c src/vic6560.c src/megacart.c lib/arcade/arcroms.c
//      sdk/firmware/revc/sdk/swzip.c -o build-mac/megarun
//
// It works the menu as a person does, with the joystick (each item from a
// fork of the machine at its line in the list), starts the item, plays
// play.script's way (fire, F1, the stick round), and prints a line for each:
//
//   menu | item | result | pictures (of the seconds seen, how many differ)
//        | the CPU's pages | the bank registers | the most frames with no change
//
// The result is a guess to look at with the pictures (-pix: one .pix file an
// item, a picture a second): "moves" (the picture kept changing), "still"
// (it showed something and stood still), "blank" (one colour), "basic" (it
// ended at READY), "stuck" (the CPU stopped on a bad opcode: a JAM).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "arcade/arcroms.h"
#include "mame_compare.h"
#include "megacart.h"
#include "vic20.h"

static uint8_t *slurp(const char *path, uint32_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    *n = (uint32_t)ftell(f);
    rewind(f);
    uint8_t *p = malloc(*n + 1);
    if (fread(p, 1, *n, f) != *n) exit(2);
    fclose(f);
    return p;
}

static void frames(int n) {
    while (n-- > 0) vic20_run_frame();
}
static void joy(uint8_t bits, int held, int after) {
    vic20_joy = (uint8_t)~bits;
    frames(held);
    vic20_joy = 0xff;
    frames(after);
}

// the text screen's line r, as ASCII; *rev: any of it reversed
static int width(void) { return vic.reg[2] & 0x7f; }
static void line(int r, char *s, int *rev) {
    const uint16_t at = (uint16_t)(vic.videoaddr + r * width());
    *rev = 0;
    int n = 0;
    for (int c = 0; c < width() && n < 63; c++) {
        uint8_t v = vic.page[(at + c) >> 10 & 15][(at + c) & 0x3ff];
        if (v & 0x80) *rev = 1;
        v &= 0x7f;
        s[n++] = v < 32 ? (char)(v + 64) : v < 64 ? (char)v : '~';
    }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '~')) n--;
    s[n] = 0;
}

static void screen(void) {
    char s[64];
    int rev;
    for (int r = 0; r < (vic.reg[3] >> 1 & 63); r++) {
        line(r, s, &rev);
        printf("%2d%c|%s\n", r, rev ? '*' : ' ', s);
    }
}

// the menu's chosen line ("" none)
static void chosen(char *s) {
    int rev;
    for (int r = 0; r < (vic.reg[3] >> 1 & 63); r++) {
        line(r, s, &rev);
        if (rev) {
            const char *p = s;
            while (*p == ' ') p++;
            memmove(s, p, strlen(p) + 1);
            return;
        }
    }
    s[0] = 0;
}

static const char *pix_dir, *only;
static int run_frames = 1800;
static uint32_t pic[VIC_VIS_W * VIC_VIS_H];

static uint32_t picture(int *colours) {
    uint32_t h = 2166136261u, seen = 0;
    for (int y = 0; y < VIC_VIS_H; y++)
        for (int x = 0; x < VIC_VIS_W; x++) {
            const uint8_t c = vic_bitmap[VIC_VIS_Y + y][VIC_VIS_X + x] & 15;
            seen |= 1u << c;
            h = (h ^ c) * 16777619u;
            pic[y * VIC_VIS_W + x] = vic_palette[c];
        }
    *colours = __builtin_popcount(seen);
    return h;
}

// play.script's inputs, by frame
static void play(int n) {
    uint8_t j = 0xff;
    memset(vic20_keys, 0xff, sizeof vic20_keys);
    if (n >= 300 && n < 310) j &= (uint8_t)~0x20;
    if (n >= 400 && n < 410) vic20_keys[4] &= (uint8_t)~0x80;       // F1
    if (n >= 480 && n < 490) vic20_keys[4] &= (uint8_t)~0x01;       // space
    if (n >= 540 && n < 550) vic20_keys[1] &= (uint8_t)~0x80;       // return
    if (n >= 600) {
        static const uint8_t dirs[8] = {0x04, 0x08, 0x01, 0x02, 0x05, 0x0a, 0x06, 0x09};
        const int i = (n - 600) / 37, at = (n - 600) % 37;
        if (at < 25) {
            j &= (uint8_t)~dirs[i % 8];
            if (i % 3 == 0) j &= (uint8_t)~0x20;
        }
        if (i % 10 == 9 && at >= 27 && at < 33) vic20_keys[4] &= (uint8_t)~0x80;
    }
    vic20_joy = j;
}

// starts the chosen item, in a process of its own
static void run_item(const char *menu, const char *item, int count) {
    fflush(stdout);
    const pid_t pid = fork();
    if (pid) {
        int st;
        waitpid(pid, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st)) printf("%s | %s | THE MODEL STOPPED (%d)\n", menu, item, st);
        return;
    }
    char path[1024], file[64];
    FILE *f = NULL;
    if (pix_dir) {
        int k = snprintf(file, sizeof file, "%s-%03d-%s", menu, count, item);
        for (int i = 0; i < k; i++)
            if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-", file[i])) file[i] = '_';
        snprintf(path, sizeof path, "%s/%s.pix", pix_dir, file);
        f = fopen(path, "wb");
    }
    joy(0x20, 6, 60);                   // its page
    char s[64];
    chosen(s);
    if (!strcmp(s, "START")) joy(0x20, 6, 0);
    int quiet = 0, still = 0, colours = 0, diff = 0, most = 0, basic = -1;
    uint32_t last = 0;
    const uint32_t w0 = mega_writes;
    uint32_t w1 = 0;
    for (int n = 1; n <= run_frames; n++) {
        play(n);
        vic20_run_frame();
        int c;
        const uint32_t h = picture(&c);
        if (n == 120) w1 = mega_writes;
        if (h == last) quiet++;
        else quiet = 0, diff++;
        if (quiet > most && n > 60) most = quiet;
        if (n > run_frames - 600 && quiet) still++;
        last = h;
        colours = c > colours || n < run_frames / 2 ? c : colours;
        if (n % 60 == 0) {
            if (f) mc_pix(f, (uint32_t)n, VIC_VIS_W, VIC_VIS_H, pic);
            int rev;
            for (int r = 0; r < (vic.reg[3] >> 1 & 63) && r < 40; r++) {
                line(r, s, &rev);
                if (!strncmp(s, "READY.", 6) && vic.chargenaddr < 0x2000) basic = n;
            }
        }
    }
    if (f) fclose(f);
    char banks[40];
    mega_state(banks, sizeof banks);
    const char *what = colours < 2 ? "blank" : basic > run_frames - 120 ? "basic" : still >= 600 ? "still" : "moves";
    printf("%s | %s | %s | %d of %d pictures new | still at most %d | pc %04x | %s | %u writes to the registers, %u after 2 s\n", menu, item, what,
           diff, run_frames, most, vic20_cpu.npc, banks, (unsigned)(mega_writes - w0), (unsigned)(mega_writes - w1));
    fflush(stdout);
    _exit(0);
}

// every line of the list on the screen, a page at a time (down at a page's
// end goes back to its first line, F7 is the next page)
static void list(const char *menu, bool run) {
    char s[64], t[64], first[64], all[64] = "";
    int count = 0;
    for (int page = 0; page < 40; page++) {
        chosen(first);
        if (!first[0] || !strcmp(first, all)) return;
        if (!page) strcpy(all, first);
        for (int i = 0; i < 24; i++, count++) {
            chosen(s);
            if (i && (!s[0] || !strcmp(s, first))) break;
            if (!only || strstr(s, only)) {
                if (run) run_item(menu, s, count);
                else printf("%s | %d | %s\n", menu, count, s);
            }
            joy(0x02, 5, 25);
            chosen(t);
            if (!strcmp(t, s)) return;
        }
        vic20_keys[7] &= (uint8_t)~0x80;            // F7
        frames(6);
        memset(vic20_keys, 0xff, sizeof vic20_keys);
        frames(60);
        chosen(t);
        if (!strcmp(t, first)) return;              // the only page
    }
}

int main(int argc, char **argv) {
    const char *bios = NULL, *rom = NULL, *menus = "CTUNSXDE";
    bool run = true;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-list")) run = false;
        else if (i + 1 == argc) break;
        else if (!strcmp(argv[i], "-bios")) bios = argv[++i];
        else if (!strcmp(argv[i], "-rom")) rom = argv[++i];
        else if (!strcmp(argv[i], "-frames")) run_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-pix")) pix_dir = argv[++i];
        else if (!strcmp(argv[i], "-only")) only = argv[++i];
        else if (!strcmp(argv[i], "-menus")) menus = argv[++i];
    }
    if (!bios || !rom) {
        fprintf(stderr, "megarun -bios vic20.zip -rom MEGACART.rom [-menus CTUNSXDE] [-frames N] [-pix DIR] [-only TEXT] [-list]\n");
        return 2;
    }
    uint32_t n;
    static uint8_t buf[0x10000];
    arc_rom_t roms[3] = {{"901486-01.ue11", 0x2000, 0xdb4c43c1, vic20_basic},
                         {"901486-06.ue12", 0x2000, 0xe5e7c174, vic20_kernal},
                         {"901460-03.ud7", 0x1000, 0x83e032a6, vic20_charom}};
    uint8_t *p = slurp(bios, &n);
    if (arc_roms_take_mem(p, n, roms, 3, 0, buf, sizeof buf) != 7) {
        fprintf(stderr, "megarun: the BIOS isn't in %s\n", bios);
        return 2;
    }
    p = slurp(rom, &n);
    if (n != MEGA_ROM_SIZE || !mega_is(n, p + 0x1fe000)) {
        fprintf(stderr, "megarun: %s isn't a Mega-Cart's ROM\n", rom);
        return 2;
    }
    mega_rom = p;
    vic20_power_on();
    frames(180);
    static const struct { char key; const char *name, *line; } top[] = {
        {'C', "CART", "CARTRIDGE GAMES"}, {'T', "TAPE", "TAPE/DISK GAMES"}, {'U', "UTIL", "UTILITIES"},
        {'N', "RESET", "NORMAL RESET"}, {'S', "SOFT", "SOFT RESET"}, {'X', "EXTRA", ""},
        {'D', "DISK", "DISK UTILITY"}, {'E', "EASY", "EASYLOAD"}};
    for (size_t i = 0; i < sizeof top / sizeof top[0]; i++) {
        if (!strchr(menus, top[i].key)) continue;
        fflush(stdout);
        const pid_t pid = fork();
        if (pid) {
            waitpid(pid, NULL, 0);
            continue;
        }
        if (top[i].key == 'X') {        // F2: Shift and F1
            vic20_keys[4] &= (uint8_t)~0x80;
            vic20_keys[3] &= (uint8_t)~0x02;
            frames(6);
            memset(vic20_keys, 0xff, sizeof vic20_keys);
            frames(90);
            if (!run) screen();
            list(top[i].name, run);
        } else {
            char s[64];
            for (int k = 0; k < 20; k++) {
                chosen(s);
                if (!strncmp(s, top[i].line, strlen(top[i].line))) break;
                joy(0x02, 5, 25);
            }
            if (top[i].key == 'D' || top[i].key == 'E') {
                run_item(top[i].name, s, 0);
            } else {
                joy(0x20, 6, 90);
                list(top[i].name, run);
            }
        }
        fflush(stdout);
        _exit(0);
    }
    return 0;
}
