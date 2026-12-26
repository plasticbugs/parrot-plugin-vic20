// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// model.c -- the plugin's VIC-20 (src/vic20.c) on the Mac, writing what
// tools/mame-compare/dump.lua writes in MAME (vic20.desc), for compare.sh.
//
//   model -bios vic20.zip -cart "Game (USA).zip" -frames 1800 -dump out/model.dump \
//         -pix out/model.pix -pixevery 60 -script script.txt -taps out/model.taps [-mamefill]
//         [-paddles [-potrev]]  (MAME's -joy1 pad: script inputs POTX, POTY and PADB, vic20pad.desc's)
//
// -bios: a zip or a ROM, again for more (found by CRC-32, as on the cart).
// -cart: the game's file, as the menu would give it; one part of a cartridge
// takes the others from its folder, as src/main.c does.
// -blocks: say what went where in the expansion port, and stop. -mamefill: a block
// smaller than 8 KB is 0 after its end, as MAME's software list loads it.
// -type: type the file's SYS or RUN at frame 180, as the plugin does.
// -view FILE.pix: the console's picture too (vicview.c: the window and the
// TMS9918's colours, before lib/nescv picks two colours a run), at the
// same frames as -pix.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "arcade/arcroms.h"
#include "mame_compare.h"
#include "megacart.h"
#include "vic20.h"
#include "vicload.h"
#include "vicpad.h"
#include "vicview.h"
#include "tms9918_rgb.h"

static uint8_t *slurp(const char *path, uint32_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)len + 1);
    if (!p || fread(p, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(p);
        return NULL;
    }
    fclose(f);
    *n = (uint32_t)len;
    return p;
}

// src/main.c's read_parts(), on this computer: 1 loaded, 0 it's on its own,
// -1 more than one file could be another part
static int load_parts(const char *path, const uint8_t *file, uint32_t size, bool mame_fill, vicload_t *v) {
    const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
    if (!vicload_is_part(name, file, size)) return 0;
    char folder[1024], names[VICLOAD_PLACES][256];
    snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - path) : 1, slash ? path : ".");
    uint8_t exact[VICLOAD_PLACES] = {0}, near[VICLOAD_PLACES] = {0};
    DIR *d = opendir(folder);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        int at;
        const int like = vicload_other(name, e->d_name, &at);
        if (!like || (like == 1 && exact[at])) continue;
        if (like == 2) exact[at] = 1;
        else if (near[at] < 2) near[at]++;
        snprintf(names[at], sizeof names[at], "%s", e->d_name);
    }
    closedir(d);
    vicload_file_t f[VICLOAD_PLACES] = {{name, file, size}};
    int nf = 1;
    for (int i = 0; i < VICLOAD_PLACES; i++) {
        if (!exact[i] && !near[i]) continue;
        if (!exact[i] && near[i] > 1) return -1;
        char p[1300];
        snprintf(p, sizeof p, "%s/%s", folder, names[i]);
        f[nf].name = names[i];
        f[nf].data = slurp(p, &f[nf].size);
        if (f[nf].data && f[nf].size <= VICLOAD_PART_MAX) nf++;
    }
    if (nf > 1) return vicload_parts(f, nf, mame_fill, v);
    char want[256];
    const int half = vicload_missing(name, file, size, want, sizeof want);
    if (half) printf("needs %s%s, or: ", want, half == 2 ? " (or 2000)" : "");
    return 0;
}

static void say_blocks(const vicload_t *v) {
    static const char *const at[VIC20_BLKS] = {"2000", "4000", "6000", "a000"};
    for (int b = 0; b < VIC20_BLKS; b++)
        if (vic20_blk_kind[b] == VIC20_ROM) printf("%s=%08x ", at[b], (unsigned)arc_crc32(0, vic20_blk[b], 0x2000));
        else if (vic20_blk_kind[b] == VIC20_RAM) printf("%s=ram ", at[b]);
    if (vic20_ram3k) printf("0400=ram ");
    if (v->prg) printf("program=%04x+%04x:%08x ", v->prg_load, v->prg_len, (unsigned)arc_crc32(0, vicload_prg, v->prg_len));
    if (v->stick_first) printf("stick ");
    if (v->type[0]) printf("type=%.*s", (int)strcspn(v->type, "\r"), v->type);
    printf("\n");
}

static FILE *dump_out, *pix_out, *taps_out, *view_out;
static vicview_t view;
static uint32_t view_pic[256 * 192];
static uint8_t view_band[256 * 8];
static uint32_t pixevery = 60;
static int pixlag = 1;
static uint32_t pics[2][VIC_VIS_W * VIC_VIS_H];   // the screen's bitmaps: [frame & 1]

static void tap(uint16_t a, uint8_t v) {
    if (!taps_out) return;
    mc_tap_at(taps_out, "VIC", vic20_frame, a, v, (int64_t)sched_epoch(), sched_now());
}

static void take_view(void) {
    vicview_frame(&view);
    for (int r = 0; r < 24; r++) {
        vicview_band(&view, r, view_band, vicview_tms);
        for (int i = 0; i < 256 * 8; i++) {
            const uint8_t *c = tms9918_rgb[view_band[i] & 15];
            view_pic[r * 256 * 8 + i] = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
        }
    }
}

static void take_picture(uint32_t *dst) {
    for (int y = 0; y < VIC_VIS_H; y++)
        for (int x = 0; x < VIC_VIS_W; x++)
            dst[y * VIC_VIS_W + x] = vic_palette[vic_bitmap[VIC_VIS_Y + y][VIC_VIS_X + x] & 15];
}

int main(int argc, char **argv) {
    const char *bios[8], *cart = NULL, *dump_path = NULL, *pix_path = NULL, *script_path = NULL, *taps_path = NULL,
               *view_path = NULL;
    int nbios = 0, mame_fill = 0, do_type = 0, paddles = 0, potrev = 0, potset = -1, potranges = 0, do_auto = 0, blocks = 0;
    uint32_t frames = 600;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-bios") && i + 1 < argc && nbios < 8) bios[nbios++] = argv[++i];
        else if (!strcmp(argv[i], "-cart") && i + 1 < argc) cart = argv[++i];
        else if (!strcmp(argv[i], "-frames") && i + 1 < argc) frames = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-dump") && i + 1 < argc) dump_path = argv[++i];
        else if (!strcmp(argv[i], "-pix") && i + 1 < argc) pix_path = argv[++i];
        else if (!strcmp(argv[i], "-pixevery") && i + 1 < argc) pixevery = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-pixlag") && i + 1 < argc) pixlag = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-script") && i + 1 < argc) script_path = argv[++i];
        else if (!strcmp(argv[i], "-taps") && i + 1 < argc) taps_path = argv[++i];
        else if (!strcmp(argv[i], "-view") && i + 1 < argc) view_path = argv[++i];
        else if (!strcmp(argv[i], "-mamefill")) mame_fill = 1;
        else if (!strcmp(argv[i], "-type")) do_type = 1;
        else if (!strcmp(argv[i], "-blocks")) blocks = 1;
        else if (!strcmp(argv[i], "-paddles")) paddles = 1;      // MAME's -joy1 pad: POTX, POTY, PADB
        else if (!strcmp(argv[i], "-potrev")) potrev = 1;        // (a POTX/POTY value as 255 - it)
        else if (!strcmp(argv[i], "-pot") && i + 1 < argc) potset = atoi(argv[++i]);   // both pots held at this
        else if (!strcmp(argv[i], "-potranges")) potranges = 1;  // the frames that read the pots, as ranges
        else if (!strcmp(argv[i], "-auto")) do_auto = 1;   // say when the plugin's automatic mode would take paddles
        else {
            fprintf(stderr, "model: what is %s?\n", argv[i]);
            return 2;
        }
    }
    vicload_t v;
    memset(&v, 0, sizeof v);
    static uint8_t buf[0x10000], prg[VICLOAD_SCRATCH];
    vicload_prg = prg;
    if (cart) {
        uint32_t n;
        uint8_t *p = slurp(cart, &n);
        if (!p) {
            perror(cart);
            return 2;
        }
        if (mega_is(n, n == MEGA_ROM_SIZE ? p + 0x1fe000 : NULL)) mega_rom = p;
        const int parts = mega_rom ? 1 : load_parts(cart, p, n, mame_fill != 0, &v);
        if (parts < 0) v.error = "WHICH OTHER HALF?";
        else if (!parts) {
            const char *slash = strrchr(cart, '/');
            vicload(slash ? slash + 1 : cart, p, n, vicload_prg, VICLOAD_SCRATCH, mame_fill != 0, &v);
        }
        if (!mega_rom) free(p);
        if (v.error) {
            fprintf(blocks ? stdout : stderr, "model: %s: %s%s%s%s%s%s%s\n", cart, v.error, v.why[0] ? " / " : "", v.why[0] ? v.why[0] : "",
                    v.why[1] ? " " : "", v.why[1] ? v.why[1] : "", v.why[2] ? " " : "", v.why[2] ? v.why[2] : "");
            return blocks ? 0 : 2;
        }
    }
    if (blocks) {
        say_blocks(&v);
        return 0;
    }
    // the ROMs, by CRC-32, from any of the files
    static const struct { uint32_t size, crc; } want[] = {{0x2000, 0xdb4c43c1}, {0x2000, 0xe5e7c174}, {0x1000, 0x83e032a6}};
    arc_rom_t roms[3] = {{"901486-01.ue11", want[0].size, want[0].crc, vic20_basic},
                         {"901486-06.ue12", want[1].size, want[1].crc, vic20_kernal},
                         {"901460-03.ud7", want[2].size, want[2].crc, vic20_charom}};
    uint32_t found = 0;
    for (int i = 0; i < nbios; i++) {
        uint32_t n;
        uint8_t *p = slurp(bios[i], &n);
        if (!p) {
            perror(bios[i]);
            return 2;
        }
        found = arc_roms_take_mem(p, n, roms, 3, found, buf, sizeof buf);
        free(p);
    }
    if (found != 7) {
        const char *first;
        arc_roms_missing(roms, 3, found, &first);
        fprintf(stderr, "model: no %s in the -bios files\n", first);
        return 2;
    }
    mc_script_t script;
    if (mc_script_load(script_path, &script) != 0) {
        perror(script_path);
        return 2;
    }
    if (dump_path && !(dump_out = fopen(dump_path, "wb"))) { perror(dump_path); return 2; }
    if (pix_path && !(pix_out = fopen(pix_path, "wb"))) { perror(pix_path); return 2; }
    if (taps_path && !(taps_out = fopen(taps_path, "w"))) { perror(taps_path); return 2; }
    if (view_path && !(view_out = fopen(view_path, "wb"))) { perror(view_path); return 2; }
    vicview_init(&view);
    if (pix_path) mc_pix_rot(pix_path, 0, 0, 0);
    vic20_vic_tap = tap;
    // MAME's paddles: both knobs at their default, 0x80, as read through PORT_REVERSE
    if (paddles) vic_pot[0] = vic_pot[1] = (uint8_t)(potrev ? 0x7f : 0x80);
    if (potset >= 0) vic_pot[0] = vic_pot[1] = (uint8_t)potset;
    vic20_power_on();
    uint32_t pot_first = 0, pot_frames = 0, pot_seen = 0, pot_run = 0, pot_best = 0, pot_last = 0;
    clock_t t0 = clock();
    for (uint32_t n = 1; n <= frames; n++) {
        vic20_run_frame();
        // the screen's picture: screen_update copies the VIC's bitmap at the VBLANK
        take_picture(pics[n & 1]);
        if (pix_out && pixevery && n % pixevery == 0) mc_pix(pix_out, n, VIC_VIS_W, VIC_VIS_H, pics[(n - (uint32_t)pixlag) & 1]);
        if (view_out && pixevery && n % pixevery == 0) {
            take_view();
            mc_pix(view_out, n, 256, 192, view_pic);
        }
        for (int i = 0; i < script.n; i++) {
            const mc_event_t *e = &script.ev[i];
            if (e->frame != n) continue;
            if (!strcmp(e->name, "JOY")) vic20_joy = (uint8_t)~mc_apply((uint8_t)~vic20_joy, 0x2f, e->value);
            else if (!strcmp(e->name, "POTX") || !strcmp(e->name, "POTY"))
                vic_pot[e->name[3] == 'Y'] = (uint8_t)(potrev ? 255 - (e->value & 0xff) : e->value & 0xff);
            else if (!strcmp(e->name, "PADB")) vic20_joy = (uint8_t)~mc_apply((uint8_t)~vic20_joy, 0x0c, e->value);
            else if (!strncmp(e->name, ":COL", 4) && e->name[4] >= '0' && e->name[4] <= '7')
                vic20_keys[e->name[4] - '0'] = (uint8_t)~e->value;
            else if (!strcmp(e->name, "RESET")) vic20_reset(false);     // (the Mega-Cart's reset button)
            else if (!strcmp(e->name, ":RESTORE")) vic20_restore(e->value & 1);
        }
        if (do_auto && !v.stick_first) {
            static vicpad_auto_t a;
            const bool was = a.on;
            if (vicpad_auto(&a, vic_pot_reads) != was) fprintf(stderr, "auto: %s at frame %u\n", a.on ? "paddles" : "the stick", (unsigned)n);
        }
        if (vic_pot_reads != pot_seen) {
            if (!pot_first) pot_first = n;
            pot_frames++;
            pot_seen = vic_pot_reads;
            if (potranges && pot_last && pot_last != n - 1) fprintf(stderr, "pots %u-%u\n", (unsigned)(pot_last - pot_run + 1), (unsigned)pot_last);
            pot_run = pot_last == n - 1 ? pot_run + 1 : 1;
            if (pot_run > pot_best) pot_best = pot_run;
            pot_last = n;
        }
        if (do_type && n == VICLOAD_TYPE_FRAME && (v.prg || v.type[0])) vicload_inject(&v);
        if (dump_out) {
            mc_begin(dump_out, "VCFR", n);
            mc_bytes(dump_out, vic20_ram, 0x400);
            mc_bytes(dump_out, vic20_ram + 0x400, 0x1000);
            mc_bytes(dump_out, vic20_color_ram, 0x400);
            const m6502_t *c = &vic20_cpu;
            mc_u16(dump_out, c->npc);  // MAME's PC state: m_NPC
            mc_u8(dump_out, c->a);
            mc_u8(dump_out, c->x);
            mc_u8(dump_out, c->y);
            mc_u8(dump_out, c->p);
            mc_u16(dump_out, c->sp);
            mc_bytes(dump_out, vic.reg, 16);
            mc_u32(dump_out, (uint32_t)vic.lastline);
            mc_u8(dump_out, vic.last_data);
            mc_u8(dump_out, vic20_via1.ifr);
            mc_u8(dump_out, vic20_via1.ier);
            mc_u8(dump_out, vic20_via2.ifr);
            mc_u8(dump_out, vic20_via2.ier);
        }
    }
    const double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    fprintf(stderr, "model: %u frames in %.2f s (%.1fx real time)\n", frames, secs, secs > 0 ? frames / 60.0 / secs : 0);
    if (pot_frames)
        fprintf(stderr, "model: the pots read %u times, in %u frames, first in frame %u, last %u, %u frames running at most\n",
                (unsigned)vic_pot_reads, (unsigned)pot_frames, (unsigned)pot_first, (unsigned)pot_last, (unsigned)pot_best);
    if (dump_out) fclose(dump_out);
    if (pix_out) fclose(pix_out);
    if (taps_out) fclose(taps_out);
    if (view_out) fclose(view_out);
    return 0;
}
