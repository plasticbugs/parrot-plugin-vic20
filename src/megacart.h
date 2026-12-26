// license:BSD-3-Clause
// copyright-holders:Curt Coder
//
// megacart.h -- the VIC-20 Mega-Cart (the Denial community, 2008): 2 MB of
// ROM in 8 KB banks, 32 KB of RAM, 8 KB of battery RAM, and a menu to pick
// from. After MAME's src/devices/bus/vic20/megacart.cpp (Curt Coder), in C.
//
// The ROM's first MB is the low banks, for $2000-$7FFF (one bank, seen
// three times), the second the high banks, for $A000-$BFFF. Writes to
// $9C00-$9FFF, by address bits:
//   bits 8-7 = 01 ($9C80)   the high bank's register
//              10 ($9D00)   the low bank's
//              11 ($9D80)   both, and the battery RAM: on if bit 0 is 0
//   bit 9 ($9E00)           a soft reset too
// A register's bit 7 is RAM in place of ROM: with it set in both, the RAM is
// at $2000-$7FFF and $A000-$BFFF, and can be written if the high register's
// bit 6 is set. Set in the low one only, $2000-$7FFF is empty. Set in the
// high one only, $A000 has the low bank. Until a soft reset both banks are
// $7F, whatever the registers hold: each soft reset turns that on or off,
// and the reset button turns it on (the menu starts).
// The battery RAM: $0400-$0FFF, and $9800-$9FFF.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define MEGA_ROM_SIZE 0x200000u
#define MEGA_NV_LOW   0xc00             // the battery RAM at $0400-$0FFF: vic20_ram3k_mem
#define MEGA_NV_HIGH  0x800             // and at $9800-$9FFF

// the ROM, or NULL: no Mega-Cart
extern const uint8_t *mega_rom;
extern uint8_t mega_nv_high[MEGA_NV_HIGH];

// Is a file of this size, with these bytes at $1FE000 (16 are enough), a
// Mega-Cart's ROM? That's the bank its menu starts from, a cartridge for $A000.
#define MEGA_MENU_AT 0x1fe000u
bool mega_is(uint32_t size, const uint8_t *menu_bank);

// power on and the reset button (soft false), and the cartridge's own reset
void mega_reset(bool soft);
void mega_power_on(void);
// its own menu is up, not an item from it
bool mega_menu(void);
// The battery RAM as a file has it (8 KB, VICE's way: the chip's bytes in
// order): sector i's (0-15) 512 bytes, NULL for those the VIC-20 can't reach
uint8_t *mega_nv(int i);
// a write to $9C00-$9FFF; true: it asks for a soft reset
bool mega_write(uint16_t a, uint8_t v);
#ifdef MEGA_TEST
extern uint32_t mega_writes;            // to the registers, so far
void mega_state(char *s, int max);      // the registers, in words
#endif
// its part of the memory map, through vic20_map (vic20.h)
void mega_map(void);
