// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vic20.h -- the Commodore VIC-20 (NTSC), from MAME 0.288's
// src/mame/commodore/vic20.cpp (Curt Coder): the 6502 (lib/m6502), its
// memory map, the two 6522s (via6522.c), the 6560 (vic6560.c), the
// keyboard and the joystick, on lib/sched. Portable C: the cart and the
// Mac model both run it.
//
//   load the ROMs into vic20_basic, vic20_kernal, vic20_charom
//   put the cartridge's blocks in vic20_blk and set vic20_blk_kind
//   vic20_power_on();
//   each frame: set vic20_keys, vic20_joy; vic20_run_frame();
//   vic_bitmap (vic6560.h) holds the picture, vic.reg the sound's registers
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "m6502/m6502.h"
#include "via6522.h"
#include "vic6560.h"

#define VIC20_CLOCK (14318181 / 14)     // MOS6560_CLOCK: the 6502, the VIAs and the VIC

enum { VIC20_BLK1, VIC20_BLK2, VIC20_BLK3, VIC20_BLK5, VIC20_BLKS };
enum { VIC20_NONE, VIC20_ROM, VIC20_RAM };

extern uint8_t vic20_basic[0x2000], vic20_kernal[0x2000], vic20_charom[0x1000];
// the expansion port: 8 KB at $2000, $4000, $6000 and $A000, each ROM, RAM or
// nothing, and the 3 KB of RAM at $0400-$0FFF
extern uint8_t vic20_blk[VIC20_BLKS][0x2000];
extern uint8_t vic20_blk_kind[VIC20_BLKS];
extern bool vic20_ram3k;
extern uint8_t vic20_ram3k_mem[0xc00];

// the machine's own RAM: $0000-$03FF, then $1000-$1FFF (MAME's m_ram, 5K)
extern uint8_t vic20_ram[0x1400];
extern uint8_t vic20_color_ram[0x400];

// The keyboard: COL0-COL7 as MAME's ports have them, a bit a row, 0 down
extern uint8_t vic20_keys[8];
// The joystick as MAME's VCS port reads it, 0 down: bit 0 up, 1 down,
// 2 left, 3 right, 5 fire
extern uint8_t vic20_joy;

extern m6502_t vic20_cpu;
extern via_t vic20_via1, vic20_via2;
extern uint32_t vic20_frame;            // frames run (VBLANKs)

void vic20_power_on(void);
// The reset button (and the Mega-Cart's own reset, soft): the CPU and the
// chips start again at the next instruction, and the RAM stays as it is.
void vic20_reset(bool soft);
// n pages of 256 bytes from page p: read from rd and written to wr (NULL:
// nothing there). For a cartridge that changes the map (megacart.c).
void vic20_map(int p, int n, const uint8_t *rd, uint8_t *wr);
// to the next VBLANK's start (MAME's frame_done)
void vic20_run_frame(void);
// RESTORE: VIA 1's CA1 (0 down)
void vic20_restore(bool down);
// called at each VBLANK's start, before vic20_run_frame returns (NULL: none)
extern void (*vic20_frame_hook)(void);
// each write to the VIC's registers, before it (the Mac model's write log; NULL: none)
extern void (*vic20_vic_tap)(uint16_t a, uint8_t v);
// a write to memory as the CPU would (for a program put in RAM)
void vic20_poke(uint16_t a, uint8_t v);
uint8_t vic20_peek(uint16_t a);
