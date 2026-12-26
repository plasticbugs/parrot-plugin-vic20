// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// VIC-20: Commodore VIC-20 cartridges and programs on the ColecoVision.
//
// The VIC-20 (vic20.c: its 6502, two 6522s and the 6560 VIC, from MAME
// 0.288's vic20 driver) runs one of its frames for each TV frame. Its
// picture goes to the console through lib/nescv (vicview.c picks the part
// the TV shows), its sound to the console's SN76489 (vicsound.c). The
// controller is its joystick, the keypad its most needed keys, a USB
// keyboard its keyboard. For a game that wants paddles (vicpad.h), the
// controllers, the USB pads' sticks and a USB mouse are its paddles.
//
// The BIOS (BASIC, the NTSC KERNAL and the characters) comes from the
// card's /BIOS folder, or the plugin's /VIC-20, found by size and CRC-32:
// loose ROMs, MAME's vic20.zip or No-Intro's BIOS zip.
//
// A Mega-Cart's ROM (megacart.h), a 2 MB .rom, goes to the PSRAM
// and is read from there. Its battery RAM is saved beside it (megasave.h).
//
// The note, left for the menu when RESET goes back: pictures a second, the
// lists the console ran again (late), the slowest frame's work lately, and
// the bus loop's refused addresses, as the arcade plugins have it; and P
// when the controls are the paddles.
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "arcade/arcroms.h"
#include "arcade/arcrun.h"      // arc_late
#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvsd.h"
#include "cvusb.h"
#include "font8.h"
#include "gbkernel.h"
#include "cvpsram.h"
#include "handoff.h"
#include "hardware/xip_cache.h"
#include "megacart.h"
#include "megasave.h"
#include "nescv/nescv.h"
#include "vic20.h"
#include "vicload.h"
#include "vicpad.h"
#include "vicpic.h"
#include "vicsound.h"

static nescv_t enc;
static uint8_t list[NESCV_LIST_MAX];
static uint8_t band[256 * 8];
static cvin_t in;
static vicpic_t pic;
static vicsound_t snd;
static vicload_t load;
static fs_t fs;
static fs_file_t file;
static arc_late_t late;

// A list's time for the picture's bands, from the frame's start: past it
// no new band starts (vicpic.h), so the list is in before the next frame
// with the encoder's start of the picture and the loop's own work.
#define PICTURE_US 12000
static uint32_t clock_us(void) { return time_us_32(); }

static void tick(void) { cvf_task(time_us_32()); }

// ---- a page of text, for when the VIC-20 can't start ----------------------------------
static char page[24][33];

static void text_band(int r, uint8_t fg, uint8_t bg) {
    for (int y = 0; y < 8; y++)
        for (int c = 0; c < 32; c++) {
            int ch = (unsigned char)page[r][c];
            if (ch >= 'a' && ch <= 'z') ch -= 32;
            const uint8_t bits = ch >= 32 && ch < 96 ? font8[ch - 32][y] : 0;
            for (int x = 0; x < 8; x++) band[y * 256 + c * 8 + x] = bits >> (7 - x) & 1 ? fg : bg;
        }
}

// The page on the TV: page_new() when its text has changed, page_task() often
static struct {
    bool drawn, pending;
    size_t len;
    uint32_t seen;
} shown;

static void page_new(void) {
    tick();
    shown.drawn = shown.pending = false;
    shown.seen = cvf_frames();
}

// true once a TV frame
static bool page_task(void) {
    static const uint8_t quiet[] = {0x9f, 0xbf, 0xdf, 0xff};
    cvf_task(time_us_32());
    if (shown.pending && cvf_publish(list, shown.len)) shown.pending = false;
    if (shown.pending || cvf_frames() == shown.seen) return false;
    shown.seen = cvf_frames();
    if (!shown.drawn && nescv_wants_picture(&enc)) {
        for (int r = 0; r < 24; r++) {
            text_band(r, 15, 4);
            nescv_band(&enc, r, band, 256, NULL);
        }
        nescv_band_done(&enc, 1, 4);
        shown.drawn = true;
    }
    shown.len = nescv_tv_frame(&enc, quiet, sizeof quiet, list);
    shown.pending = true;
    return true;
}

// Shows the page's lines (NULL ends them) and the note, and waits for RESET,
// or, if go says what it does, a fire button
static void show(const char *note, const char *const *lines, const char *go) {
    cvf_note(note);
    memset(page, 0, sizeof page);
    for (int i = 0; lines[i] && i < 18; i++) snprintf(page[3 + i], sizeof page[0], "%s", lines[i]);
    if (go) snprintf(page[21], sizeof page[0], "FIRE:  %s", go);
    snprintf(page[22], sizeof page[0], "RESET: BACK TO THE MENU");
    page_new();
    bool up = false;                    // no fire button held from the menu
    for (;;) {
        if (!page_task()) continue;
        uint8_t joy, fire, key;
        cvf_input(&joy, &fire, &key);
        if (!(~fire & 3)) up = true;
        else if (go && shown.drawn && up) return;
    }
}

static void __attribute__((noreturn)) stop(const char *note, const char *const *lines) {
    show(note, lines, NULL);
    __builtin_unreachable();
}

// ---- the card: the game's file, then the BIOS ------------------------------------------
// The file fs_open() opened, size bytes of it, into buf
static void read_file(uint8_t *buf, uint32_t size) {
    static uint8_t sec[512];
    for (uint32_t at = 0; at < size; at += 512) {
        const uint32_t lba = fs_lba(&fs, at / 512);
        if (!lba || !cvsd_read(lba, sec)) {
            static const char *const l[] = {"THE CARD DIDN'T READ.", NULL};
            stop("VIC-20: the card didn't read", l);
        }
        const uint32_t n = size - at < 512 ? size - at : 512;
        memcpy(buf + at, sec, n);
        tick();
    }
}

// ---- the PSRAM: a program and a zip's entries as they unpack, and a Mega-Cart ----
// (a Mega-Cart's ROM at 0)
#define SCRATCH_AT 0x7f0000u            // vicload_prg, or a Mega-Cart's saves (megasave.h)
_Static_assert(VICLOAD_SCRATCH <= CVPSRAM_SIZE - SCRATCH_AT && MSV_ROOM <= CVPSRAM_SIZE - SCRATCH_AT, "the PSRAM's end");
static void psram_start(void) {
    if (!cvpsram_init()) {
        static const char *const l[] = {"THE CART'S PSRAM DIDN'T ANSWER.", "THIS FILE NEEDS IT.", NULL};
        stop("VIC-20: the PSRAM didn't answer", l);
    }
    vicload_prg = CVPSRAM_CACHED + SCRATCH_AT;
}

static void read_mega(uint64_t size, bool zip) {
    static uint32_t sec[128];
    // look before reading it all
    const uint32_t menu = size == MEGA_ROM_SIZE ? fs_lba(&fs, MEGA_MENU_AT / 512) : 0;
    if (!menu || !cvsd_read(menu, (uint8_t *)sec) || !mega_is((uint32_t)size, (const uint8_t *)sec)) {
        static const char *const l[] = {"THE FILE IS TOO BIG FOR A", "VIC-20 CARTRIDGE OR PROGRAM.", NULL};
        // (a Mega-Cart's takes over 3 seconds to unpack, with RESET dead meanwhile)
        static const char *const z[] = {"THE ZIP IS TOO BIG FOR A", "VIC-20 CARTRIDGE OR PROGRAM.", "",
                                        "IF IT'S A MEGA-CART, UNZIP IT", "AND PUT ITS .ROM ON THE CARD.", NULL};
        stop("VIC-20: the file is too big", zip ? z : l);
    }
    psram_start();
    memset(page, 0, sizeof page);
    snprintf(page[11], sizeof page[0], "     LOADING THE MEGA-CART");
    page_new();
    volatile uint32_t *d = CVPSRAM_UNCACHED;
    for (uint32_t at = 0; at < MEGA_ROM_SIZE; at += 512) {
        const uint32_t lba = fs_lba(&fs, at / 512);
        if (!lba || !cvsd_read(lba, (uint8_t *)sec)) {
            static const char *const l[] = {"THE CARD DIDN'T READ.", NULL};
            stop("VIC-20: the card didn't read", l);
        }
        for (int i = 0; i < 128; i++) *d++ = sec[i];
        (void)page_task();
    }
    xip_cache_invalidate_all();
    mega_rom = CVPSRAM_CACHED;
}

// The file the menu opened the plugin with, into buf: its size, or 0 for
// none (started from the Plugins page: the VIC-20 starts with BASIC)
static uint32_t read_game(uint8_t *buf, uint32_t max, const char **name) {
    const cvl_t *b = cvf_launch();
    *name = "";
    if (!b || !b->path[0]) {
        if (!cvsd_resume() && !cvsd_init()) {
            static const char *const l[] = {"THE CARD DIDN'T START.", NULL};
            stop("VIC-20: the card didn't start", l);
        }
        fs_mount(&fs, cvsd_read);
        return 0;
    }
    const char *slash = strrchr(b->path, '/');
    *name = slash ? slash + 1 : b->path;
    const int r = cvsd_open_launched(&fs, b, false, &file);
    if (r != FS_OK) {
        static const char *const l[] = {"THE FILE WON'T OPEN.", NULL};
        stop(r == FS_EIO ? "VIC-20: the card didn't start" : "VIC-20: the file won't open", l);
    }
    if (file.size > max) {
        const char *const dot = strrchr(*name, '.');
        read_mega(file.size, dot && (dot[1] | 32) == 'z');
        return 0;
    }
    read_file(buf, file.size);
    return file.size;
}

// The file opened (size bytes in buf) is one part of a cartridge: the others
// from its folder, by their names (vicload.h), each into buf after it, and
// all of them into the expansion port. false: it's on its own.
#define PART_ROOM 0x2200                // a part's room in buf
#define NAMES_AT (VICLOAD_PLACES * PART_ROOM)   // then the parts' names, and the folder's
_Static_assert(sizeof vic_bitmap >= NAMES_AT + (VICLOAD_PLACES + 1) * FS_LNAME, "the picture's buffer holds every part");
static bool read_parts(uint8_t *buf, const char *name, uint32_t size) {
    static fs_file_t part[VICLOAD_PLACES];
    char (*const names)[FS_LNAME] = (char (*)[FS_LNAME])(buf + NAMES_AT);
    char *const folder = names[VICLOAD_PLACES];
    uint8_t exact[VICLOAD_PLACES] = {0}, near[VICLOAD_PLACES] = {0};
    const char *const path = cvf_launch()->path;
    memcpy(folder, path, (size_t)(name - path));    // (up to its last /)
    folder[name - path] = 0;
    if (fs_dir_open_path(&fs, &fs.dir, folder) != FS_OK) return false;
    fs_file_t e;
    while (fs_dir_next(&fs, &fs.dir, &e) > 0) {
        tick();
        int at;
        const int like = e.is_dir || e.size > VICLOAD_PART_MAX ? 0 : vicload_other(name, fs.dir.lname, &at);
        if (!like || (like == 1 && exact[at])) continue;
        if (like == 2) exact[at] = 1;
        else if (near[at] < 2) near[at]++;
        part[at] = e;
        strcpy(names[at], fs.dir.lname);
    }
    vicload_file_t f[VICLOAD_PLACES] = {{name, buf, size}};
    int nf = 1;
    for (int i = 0; i < VICLOAD_PLACES; i++) {
        if (!exact[i] && !near[i]) continue;
        if (!exact[i] && near[i] > 1) {
            static const char *const l[] = {"THIS IS ONE HALF OF A CARTRIDGE.", "MORE THAN ONE FILE IN THE FOLDER",
                                            "COULD BE ITS OTHER HALF. OPEN", "THAT ONE, OR KEEP ONLY ONE.", NULL};
            stop("VIC-20: which other half?", l);
        }
        uint8_t *const at = buf + nf * PART_ROOM;
        if (fs_open(&fs, &part[i]) != FS_OK) {
            static const char *const l[] = {"THE CARTRIDGE'S OTHER HALF", "WON'T OPEN.", NULL};
            stop("VIC-20: the other half won't open", l);
        }
        read_file(at, (uint32_t)part[i].size);
        f[nf++] = (vicload_file_t){names[i], at, (uint32_t)part[i].size};
    }
    if (nf > 1) return vicload_parts(f, nf, false, &load);
    // nothing with its name: say which file is needed. (A program can have an
    // address in its name too, Vicmon-6000.prg: a fire button starts it.)
    char *const want = names[0], line[3][33];
    const int half = vicload_missing(name, buf, size, want, FS_LNAME);
    if (!half) return false;
    size_t at = 0;
    for (int i = 0; i < 3; i++) {
        snprintf(line[i], sizeof line[i], "%s", want + at);
        at += strlen(line[i]);
    }
    const char *const l[] = {"THIS LOOKS LIKE HALF OF A GAME.", "THE OTHER HALF HAS TO BE IN THE", "SAME FOLDER, WITH THIS NAME:", "",
                             line[0], line[1], line[2], half == 2 ? "(OR 2000 IN PLACE OF 6000)" : NULL, NULL};
    show("VIC-20: its other half is gone", l, "START IT ANYWAY");
    cvf_note("VIC-20");
    return false;
}

static void read_bios(uint8_t *buf, uint32_t max) {
    arc_rom_t roms[3] = {{"901486-01", 0x2000, 0xdb4c43c1, vic20_basic},
                         {"901486-06", 0x2000, 0xe5e7c174, vic20_kernal},
                         {"901460-03", 0x1000, 0x83e032a6, vic20_charom}};
    uint32_t found = arc_roms_load(&fs, "/BIOS", NULL, roms, 3, buf, max, tick);
    if (found != ARC_ROMS_ALL(3)) found |= arc_roms_load(&fs, "/VIC-20", NULL, roms, 3, buf, max, tick);
    if (found == ARC_ROMS_ALL(3)) return;
    static char miss[33];
    const char *first;
    const int n = arc_roms_missing(roms, 3, found, &first);
    snprintf(miss, sizeof miss, "MISSING: %s%s", first, n > 1 ? " AND MORE" : "");
    const char *const l[] = {"THE VIC-20'S BIOS ISN'T ON", "THE CARD. PUT IT IN /BIOS:", "",
                             "MAME'S VIC20.ZIP, NO-INTRO'S", "BIOS ZIP, OR THE THREE ROMS:", "",
                             " BASIC      901486-01", " KERNAL     901486-06 (NTSC)", " CHARACTERS 901460-03",
                             "", miss, NULL};
    stop("VIC-20: no BIOS in /BIOS", l);
}

// ---- the controls -------------------------------------------------------------------------
// The VIC-20's keys by where MAME's ports have them: column * 8 + row
enum {
    K_1 = 0x00, K_3, K_5, K_7, K_9, K_PLUS, K_POUND, K_DEL,
    K_LARROW = 0x08, K_W, K_R, K_Y, K_I, K_P, K_STAR, K_RETURN,
    K_CTRL = 0x10, K_A, K_D, K_G, K_J, K_L, K_SEMI, K_CRSR_RIGHT,
    K_STOP = 0x18, K_LSHIFT, K_X, K_V, K_N, K_COMMA, K_SLASH, K_CRSR_DOWN,
    K_SPACE = 0x20, K_Z, K_C, K_B, K_M, K_DOT, K_RSHIFT, K_F1,
    K_CBM = 0x28, K_S, K_F, K_H, K_K, K_COLON, K_EQUAL, K_F3,
    K_Q = 0x30, K_E, K_T, K_U, K_O, K_AT, K_UPARROW, K_F5,
    K_2 = 0x38, K_4, K_6, K_8, K_0, K_MINUS, K_HOME, K_F7,
    K_NONE = 0xff,
};
// shift as the key needs it: as held, down, or up
enum { AS_HELD, SHIFT, NO_SHIFT };
typedef struct {
    uint8_t key, shift;
} vkey_t;

// The keypad (a pad's top and left buttons are its * and #): 1-4 the
// function keys F1, F3, F5, F7; 5-8 the digits 1-4 (players, levels);
// 9 Y, 0 N; * RETURN, # SPACE
static const vkey_t keypad[12] = {
    {K_N, AS_HELD}, {K_F1, NO_SHIFT}, {K_F3, NO_SHIFT}, {K_F5, NO_SHIFT}, {K_F7, NO_SHIFT}, {K_1, NO_SHIFT},
    {K_2, NO_SHIFT}, {K_3, NO_SHIFT}, {K_4, NO_SHIFT}, {K_Y, AS_HELD}, {K_RETURN, AS_HELD}, {K_SPACE, AS_HELD},
};

// A USB keyboard (US layout): letters, digits and symbols as they're
// printed on it (Shift-2 is @, as typed; the VIC-20 gets its own key for
// @), F1-F8 (F2 is the VIC-20's Shift-F1), the arrows its two cursor keys,
// Esc RUN/STOP, Tab CTRL, Alt or Command the Commodore key, Home
// CLR/HOME, Insert INST, Backspace and Delete DEL, ` and \ its left arrow
// and pound, Page Up RESTORE.
#define USAGE_RESTORE 0x4b
#define USAGE_F12 0x45
static vkey_t usb_key(uint8_t u, bool shifted) {
    static const uint8_t letters[26] = {K_A, K_B, K_C, K_D, K_E, K_F, K_G, K_H, K_I, K_J, K_K, K_L, K_M,
                                        K_N, K_O, K_P, K_Q, K_R, K_S, K_T, K_U, K_V, K_W, K_X, K_Y, K_Z};
    static const uint8_t digits[10] = {K_1, K_2, K_3, K_4, K_5, K_6, K_7, K_8, K_9, K_0};
    // Shift and 1-0 on a US keyboard: ! @ # $ % ^ & * ( )
    static const vkey_t shifted_digits[10] = {
        {K_1, SHIFT}, {K_AT, NO_SHIFT}, {K_3, SHIFT}, {K_4, SHIFT}, {K_5, SHIFT},
        {K_UPARROW, NO_SHIFT}, {K_6, SHIFT}, {K_STAR, NO_SHIFT}, {K_8, SHIFT}, {K_9, SHIFT},
    };
    if (u >= 0x04 && u <= 0x1d) return (vkey_t){letters[u - 0x04], AS_HELD};
    if (u >= 0x1e && u <= 0x27) return shifted ? shifted_digits[u - 0x1e] : (vkey_t){digits[u - 0x1e], AS_HELD};
    switch (u) {
    case 0x28: return (vkey_t){K_RETURN, AS_HELD};
    case 0x29: return (vkey_t){K_STOP, AS_HELD};
    case 0x2a: return (vkey_t){K_DEL, AS_HELD};
    case 0x2b: return (vkey_t){K_CTRL, AS_HELD};
    case 0x2c: return (vkey_t){K_SPACE, AS_HELD};
    case 0x2d: return shifted ? (vkey_t){K_LARROW, NO_SHIFT} : (vkey_t){K_MINUS, AS_HELD};
    case 0x2e: return shifted ? (vkey_t){K_PLUS, NO_SHIFT} : (vkey_t){K_EQUAL, AS_HELD};
    case 0x2f: return (vkey_t){K_COLON, SHIFT};          // [
    case 0x30: return (vkey_t){K_SEMI, SHIFT};           // ]
    case 0x31: return (vkey_t){K_POUND, AS_HELD};        // backslash
    case 0x33: return shifted ? (vkey_t){K_COLON, NO_SHIFT} : (vkey_t){K_SEMI, AS_HELD};
    case 0x34: return shifted ? (vkey_t){K_2, SHIFT} : (vkey_t){K_7, SHIFT};   // " '
    case 0x35: return (vkey_t){K_LARROW, AS_HELD};       // `
    case 0x36: return (vkey_t){K_COMMA, AS_HELD};
    case 0x37: return (vkey_t){K_DOT, AS_HELD};
    case 0x38: return (vkey_t){K_SLASH, AS_HELD};
    case 0x3a: return (vkey_t){K_F1, NO_SHIFT};
    case 0x3b: return (vkey_t){K_F1, SHIFT};
    case 0x3c: return (vkey_t){K_F3, NO_SHIFT};
    case 0x3d: return (vkey_t){K_F3, SHIFT};
    case 0x3e: return (vkey_t){K_F5, NO_SHIFT};
    case 0x3f: return (vkey_t){K_F5, SHIFT};
    case 0x40: return (vkey_t){K_F7, NO_SHIFT};
    case 0x41: return (vkey_t){K_F7, SHIFT};
    case 0x49: return (vkey_t){K_DEL, SHIFT};            // Insert
    case 0x4a: return (vkey_t){K_HOME, AS_HELD};
    case 0x4c: return (vkey_t){K_DEL, AS_HELD};          // Delete
    case 0x4f: return (vkey_t){K_CRSR_RIGHT, NO_SHIFT};
    case 0x50: return (vkey_t){K_CRSR_RIGHT, SHIFT};
    case 0x51: return (vkey_t){K_CRSR_DOWN, NO_SHIFT};
    case 0x52: return (vkey_t){K_CRSR_DOWN, SHIFT};
    case 0xe0: case 0xe4: return (vkey_t){K_CTRL, AS_HELD};
    case 0xe2: case 0xe3: case 0xe6: case 0xe7: return (vkey_t){K_CBM, AS_HELD};
    }
    return (vkey_t){K_NONE, AS_HELD};
}

static uint8_t held[256 / 8];           // USB keys down, by usage

static void key_event(const cvkey_t *k) {
    if (k->down) held[k->usage >> 3] |= (uint8_t)(1u << (k->usage & 7));
    else held[k->usage >> 3] &= (uint8_t)~(1u << (k->usage & 7));
}
static bool is_held(int u) { return held[u >> 3] >> (u & 7) & 1; }

static void press(uint8_t *m, uint8_t key) {
    if (key != K_NONE) m[key >> 3] &= (uint8_t)~(1u << (key & 7));
}

// ---- the paddles ----------------------------------------------------------------------------
// Commodore's paddles, as the games read them: paddle 1 is POT X with its
// fire on the joystick's left line, paddle 2 POT Y with its fire on the
// right line. (MAME's paddles, the Atari VCS's, have them the other way
// round: its paddle 1's knob with paddle 2's button.) A knob all the way
// to the left (anticlockwise) reads $FF, to the right $00, as MAME's
// PORT_REVERSE has it: the games move their bat right as the value falls.
//
// Paddle 1: controller 1 and USB pad 1 (its left stick), or the mouse.
// Paddle 2: controller 2 and USB pad 2 (its left stick), or pad 1's right
// stick with ZR its fire.
#define TURN 4                          // a stick or d-pad held: knob steps a frame (a turn in about a second)
#define STICK_FULL 1800                 // an analog stick this far out is the knob at its end
#define STICK_MOVED 48                  // an analog stick that moved this far since it last set the knob sets it
#define MOUSE_STEP 3                    // mouse counts a knob step
static uint8_t knob[2] = {128, 128};    // 0 left .. 255 right
static int16_t stick_at[2][2];          // [paddle][pad 1's stick or the other] where each last set the knob
static int mouse_rest;
static vicpad_auto_t pad_auto;
static int by_hand = -1;                // -1: automatic; 0 the stick, 1 the paddles (both fires and #)
static bool paddles;
static uint8_t c2_held;                 // controller 2: CVIN_* bits

static void turn(int i, int by) {
    const int k = knob[i] + by;
    knob[i] = (uint8_t)(k < 0 ? 0 : k > 255 ? 255 : k);
}

// an analog stick's x, -2048..2047, as the knob, when it has moved
static void stick(int i, int src, int x) {
    if (x - stick_at[i][src] < STICK_MOVED && stick_at[i][src] - x < STICK_MOVED) return;
    stick_at[i][src] = (int16_t)x;
    const int k = 128 + x * 128 / STICK_FULL;
    knob[i] = (uint8_t)(k < 0 ? 0 : k > 255 ? 255 : k);
}

// the paddles from the controls: the knobs, and the fire buttons (bit 0 paddle 1's).
// Off, they stay where they are (the mouse's movement is taken and dropped).
static uint8_t paddle_controls(bool on) {
    cvmouse_t m;
    if (!on) {
        (void)cvusb_mouse(&m);
        return 0;
    }
    uint8_t fire = 0;
    const uint8_t c[2] = {in.console_held, c2_held};
    for (int i = 0; i < 2; i++) {
        if (c[i] & CVIN_LEFT) turn(i, -TURN);
        if (c[i] & CVIN_RIGHT) turn(i, TURN);
        if (c[i] & (CVIN_FIRE_L | CVIN_FIRE_R)) fire |= (uint8_t)(1 << i);
        gamepad_t p;
        if (!cvusb_pad(i, &p)) continue;
        if (p.buttons & GP_LEFT) turn(i, -TURN);
        if (p.buttons & GP_RIGHT) turn(i, TURN);
        if (p.buttons & (GP_SOUTH | GP_EAST)) fire |= (uint8_t)(1 << i);
        stick(i, 0, p.lx);
        if (i == 0) {                   // pad 1's right stick: paddle 2
            stick(1, 1, p.rx);
            if (p.buttons & GP_ZR) fire |= 2;
        }
    }
    if (cvusb_mouse(&m)) {
        mouse_rest += (int)m.dx;
        const int steps = mouse_rest / MOUSE_STEP;
        mouse_rest -= steps * MOUSE_STEP;
        turn(0, steps);
        if (m.buttons & 1) fire |= 1;
    }
    return fire;
}

// The controls into the VIC-20's joystick and keyboard, once a frame
static void controls(void) {
    cvin_update(&in);
    const uint8_t h = in.held;
    // the Mega-Cart's reset button, back to its menu: both fire buttons held
    // and 0 pressed, both and Select on a USB pad, F12 on a USB keyboard
    gamepad_t p;
    const bool pad = cvusb_pad(in.pad, &p);
    if (mega_rom) {
        const bool fires = (h & (CVIN_FIRE_L | CVIN_FIRE_R)) == (CVIN_FIRE_L | CVIN_FIRE_R);
        const bool r = is_held(USAGE_F12) || (fires && (in.key == 0 || (pad && (p.buttons & GP_MINUS))));
        static bool was, wait;          // (wait: all of it let go before the menu gets a button)
        if (r && !was) {
            vic20_reset(false);
            wait = true;
        }
        was = r;
        if (wait) {
            if (r || h || in.key >= 0) {
                vic20_joy = 0xff;
                memset(vic20_keys, 0xff, sizeof vic20_keys);
                return;
            }
            wait = false;
        }
    }
    // both fire buttons held and # pressed: the stick or the paddles, by hand
    static bool combo;
    const bool both = (h & (CVIN_FIRE_L | CVIN_FIRE_R)) == (CVIN_FIRE_L | CVIN_FIRE_R);
    if (both && in.key == CVIN_HASH) {
        if (!combo) by_hand = paddles ? 0 : 1;
        combo = true;
    } else combo = false;
    paddles = by_hand >= 0 ? by_hand == 1 : pad_auto.on;
    uint8_t j = 0xff;
    const uint8_t fire = paddle_controls(paddles);
    if (paddles) {
        if (fire & 1) j &= ~0x04;       // paddle 1's fire: the left line
        if (fire & 2) j &= ~0x08;       // paddle 2's: the right line
        vic_pot[0] = (uint8_t)(255 - knob[0]);
        vic_pot[1] = (uint8_t)(255 - knob[1]);
    } else {
        if (h & CVIN_UP) j &= ~0x01;
        if (h & CVIN_DOWN) j &= ~0x02;
        if (h & CVIN_LEFT) j &= ~0x04;
        if (h & CVIN_RIGHT) j &= ~0x08;
        if (h & (CVIN_FIRE_L | CVIN_FIRE_R)) j &= ~0x20;
        vic_pot[0] = vic_pot[1] = 0xff;     // a joystick has no pots
    }
    vic20_joy = j;

    uint8_t m[8];
    memset(m, 0xff, sizeof m);
    const bool lshift = is_held(0xe1), rshift = is_held(0xe5);
    int force = AS_HELD;
    for (int u = 4; u < 0xe8; u++) {
        if (!is_held(u) || u == 0xe1 || u == 0xe5) continue;
        const vkey_t v = usb_key((uint8_t)u, lshift || rshift);
        press(m, v.key);
        if (v.shift != AS_HELD) force = v.shift;
    }
    if (in.key >= 0 && !combo) {
        vkey_t v = keypad[in.key];
        // in the Mega-Cart's menu 5-8 are F2, F4, F6 and F8, 9 the Commodore key (a favourite) and 0 the left
        // arrow (back): it has no use for the digits, Y and N
        if (mega_menu()) {
            if (in.key >= 5 && in.key <= 8) v = (vkey_t){keypad[in.key - 4].key, SHIFT};
            else if (in.key == 9) v = (vkey_t){K_CBM, AS_HELD};
            else if (in.key == 0) v = (vkey_t){K_LARROW, AS_HELD};
        }
        press(m, v.key);
        if (v.shift != AS_HELD) force = v.shift;
    }
    // a pad's Start, Select and shoulders: F1, F3, F5, F7
    if (pad) {
        if (p.buttons & GP_PLUS) press(m, K_F1);
        if (p.buttons & GP_MINUS) press(m, K_F3);
        if (p.buttons & GP_L) press(m, K_F5);
        if (p.buttons & GP_R) press(m, K_F7);
        if (p.buttons & (GP_PLUS | GP_MINUS | GP_L | GP_R)) force = NO_SHIFT;
    }
    if (force == SHIFT) press(m, K_LSHIFT);
    else if (force == AS_HELD) {
        if (lshift) press(m, K_LSHIFT);
        if (rshift) press(m, K_RSHIFT);
    }
    memcpy(vic20_keys, m, sizeof m);
    static bool restore;
    if (is_held(USAGE_RESTORE) != restore) {
        restore = !restore;
        vic20_restore(restore);
    }
}

// ---- the loop -------------------------------------------------------------------------------
int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvin_init(&in);
    nescv_init(&enc);
    vicpic_init(&pic);
    memcpy(vic_pen, vicview_tms, sizeof vic_pen);   // the VIC draws in the console's colours
    vicsound_init(&snd);
    cvf_note("VIC-20");

    // The file, read into the picture's buffer (free until the VIC-20
    // starts) and put in the expansion port; then the BIOS, found through
    // the same buffer
    uint8_t *const scratch = &vic_bitmap[0][0];
    const char *name;
    const uint32_t size = read_game(scratch, sizeof vic_bitmap, &name);
    memset(&load, 0, sizeof load);
    if (size && !(vicload_is_part(name, scratch, size) && read_parts(scratch, name, size))) {
        if (vicload_unpacks(name)) psram_start();
        vicload(name, scratch, size, vicload_prg, VICLOAD_SCRATCH, false, &load);
        if (load.error) {
            const char *const l[] = {load.error, load.why[0] ? "" : NULL, load.why[0], load.why[1], load.why[2], NULL};
            static char note[80];               // (cvf_note keeps 32: cut there, so GCC sees no truncation)
            snprintf(note, sizeof note, "VIC-20: %s", load.error);
            stop(note, l);
        }
    }
    if (mega_rom) {
        msv_start(&fs, cvf_launch(), vicload_prg, tick);
        cvf_on_exit(msv_exit);
    }
    read_bios(scratch, sizeof vic_bitmap);
    cvusb_start();

    vic20_power_on();
    bool pending = false, counting = false;  // (late lists counted from the first list in)
    size_t len = 0;
    // (seen one behind: the first list is made now, for the next frame)
    uint32_t seen = cvf_frames() - 1, second = time_us_32(), pics = 0, slowest = 0;
    uint32_t t_frame = 0;               // when the last one started
    for (;;) {
        const uint32_t t = time_us_32();
        cvf_task(t);
        cvusb_task();
        cvkey_t k;
        while (cvusb_key(&k)) key_event(&k);
        if (pending && cvf_publish(list, len)) {
            pending = false;
            if (counting) arc_late_published(&late);
            else {                              // the first: waiting now, and counted from here
                arc_late_start(&late, cvf_frames(), cvf_waiting());
                counting = true;
            }
            if (mega_rom) msv_frame(t_frame);
        }
        if (t - second >= 1000000) {
            second += 1000000;
            uint32_t unsel, early, unhdr;
            cvf_bus_counts(&unsel, &early, &unhdr);
            static char note[80];               // (cvf_note keeps 32: cut there, so GCC sees no truncation)
            snprintf(note, sizeof note, "VIC20 %lu/s %luL %lu.%lums s%lu h%lu%s%s%s", (unsigned long)pics,
                     (unsigned long)(counting ? arc_late(&late, cvf_frames(), cvf_waiting()) : 0), (unsigned long)(slowest / 1000),
                     (unsigned long)(slowest / 100 % 10), (unsigned long)unsel, (unsigned long)unhdr, paddles ? " P" : "", mega_rom && msv_why()[0] ? " !" : "",
                     mega_rom ? msv_why() : "");
            note[32] = 0;
            cvf_note(note);
            pics = 0;
            slowest = 0;
        }
        // A VIC-20 frame only once the console has taken the last list. A
        // list that missed its frame (the first one often does) would
        // otherwise leave one list waiting in the SDK and the next one here
        // for good, and every picture would reach the TV a frame later
        // (0.1.0's did). Now a list that misses its frame is run again, once.
        if (pending || cvf_waiting() || cvf_frames() == seen) continue;
        seen = cvf_frames();
        t_frame = t;
        // a TV frame has begun: a VIC-20 frame, and the list for the next
        uint8_t joy, fire, key;
        cvf_input(&joy, &fire, &key);
        cvin_frame(&in, joy, fire, key);
        cvf_input2(&joy, &fire, &key);  // controller 2: paddle 2
        c2_held = (uint8_t)((~joy & 0x0F) | (fire & 1 ? 0 : CVIN_FIRE_L) | (fire & 2 ? 0 : CVIN_FIRE_R));
        controls();
        vic20_run_frame();
        if (!load.stick_first) vicpad_auto(&pad_auto, vic_pot_reads);
        if (vic20_frame == VICLOAD_TYPE_FRAME && (load.prg || load.type[0])) vicload_inject(&load);
        if (vicpic_send(&pic, &enc, clock_us, t + PICTURE_US)) pics++;
        uint8_t psg[11];
        const int npsg = vicsound_psg(&snd, vic.reg, psg);
        len = nescv_tv_frame(&enc, psg, npsg, list);
        pending = true;
        const uint32_t used = time_us_32() - t;
        if (used > slowest) slowest = used;
    }
}
