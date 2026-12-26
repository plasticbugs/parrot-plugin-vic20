// license:BSD-3-Clause
// copyright-holders:Curt Coder
//
// megacart.c -- the VIC-20 Mega-Cart (megacart.h), after MAME's
// src/devices/bus/vic20/megacart.cpp, in C.
//
// Copyright (c) Curt Coder and the MAME team; the changes for Parrot Cart,
// the Parrot Cart contributors. BSD-3-Clause (LICENSE).
#include "megacart.h"

#include <string.h>

#include "vic20.h"

const uint8_t *mega_rom;
uint8_t mega_nv_high[MEGA_NV_HIGH];
static uint8_t s_lo, s_hi;              // the registers
static bool s_nv, s_oe;                 // the battery RAM is on; the registers count

bool mega_is(uint32_t size, const uint8_t *b) {
    return size == MEGA_ROM_SIZE && b[4] == 'A' && b[5] == '0' && b[6] == 0xC3 && b[7] == 0xC2 && b[8] == 0xCD;
}

void mega_power_on(void) {
    s_lo = s_hi = 0;
    s_nv = true;
    s_oe = false;
    memset(vic20_blk, 0, sizeof vic20_blk);
}

bool mega_menu(void) { return mega_rom && !s_oe; }

uint8_t *mega_nv(int i) {
    if (i >= 2 && i < 8) return vic20_ram3k_mem + (i - 2) * 512;
    return i >= 12 ? mega_nv_high + (i - 12) * 512 : NULL;
}

void mega_reset(bool soft) { s_oe = soft && !s_oe; }

#ifdef MEGA_TEST
#include <stdio.h>
uint32_t mega_writes;
void mega_state(char *s, int max) {
    snprintf(s, (size_t)max, "low %02x high %02x%s%s", s_lo, s_hi, s_oe ? "" : " (off)", s_nv ? " battery" : "");
}
#endif

bool mega_write(uint16_t a, uint8_t v) {
#ifdef MEGA_TEST
    mega_writes++;
#endif
    if (s_nv) mega_nv_high[a & 0x7ff] = v;
    switch (a & 0x180) {
    case 0x080:
        s_hi = v;
        break;
    case 0x100:
        s_lo = v;
        break;
    case 0x180:
        s_nv = !(v & 1);
        s_hi = s_lo = v;
        break;
    }
    mega_map();
    return (a & 0x200) != 0;
}

static const uint8_t *rom(int high, int bank) { return mega_rom + ((uint32_t)(high << 7 | bank) << 13); }

void mega_map(void) {
    const uint8_t lo = s_oe ? s_lo : 0x7f, hi = s_oe ? s_hi : 0x7f;
    const bool ram_lo = lo & 0x80, ram_hi = hi & 0x80, ram = ram_lo && ram_hi, we = ram && (hi & 0x40);
    const uint8_t *const low = ram_lo ? NULL : rom(0, lo);
    static const uint8_t page[VIC20_BLKS] = {0x20, 0x40, 0x60, 0xa0};
    for (int b = VIC20_BLK1; b <= VIC20_BLK3; b++)
        vic20_map(page[b], 0x20, ram ? vic20_blk[b] : low, we ? vic20_blk[b] : NULL);
    vic20_map(0xa0, 0x20, ram ? vic20_blk[VIC20_BLK5] : ram_hi ? low : rom(1, hi), we ? vic20_blk[VIC20_BLK5] : NULL);
    uint8_t *const nl = s_nv ? vic20_ram3k_mem : NULL, *const nh = s_nv ? mega_nv_high : NULL;
    vic20_map(0x04, 0x0c, nl, nl);
    vic20_map(0x98, 0x04, nh, nh);
    vic20_map(0x9c, 0x04, nh ? nh + 0x400 : NULL, NULL);    // (writes: mega_write)
}
