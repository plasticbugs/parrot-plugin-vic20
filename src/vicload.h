// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicload.h -- a VIC-20 file into the machine's expansion port: a
// cartridge's blocks (.20 .40 .60 .70 .a0 .b0, as MAME and VICE name them
// by where they go), a program (.prg), or a zip of them (No-Intro's sets).
// Portable C, for the cart and the Mac model.
//
// Where each goes:
//   .20 .40 .60   $2000, $4000, $6000: 8 KB, or 4 KB seen twice. 16 KB:
//                 the second half at $A000 if it starts a cartridge
//                 ("A0CBM" at $A004), else in the next block
//   .70           $7000 (4 KB)
//   .a0           $A000 (8 KB, or 4 or 2 KB seen again over the block)
//   .b0           $B000 (4 or 2 KB; seen at $A000 too)
//   .bin .rom     $A000 if it starts a cartridge
//   .prg          its first two bytes say where. $8000 and up: a
//                 cartridge's ROM, as above. Below: a program, put in RAM
//                 once the VIC-20 has started (vicload_inject), with the
//                 RAM expansion its address asks for: $0401 the 3 KB at
//                 $0400, $1201 (or anything from $1200 to $7FFF) 24 KB at
//                 $2000-$7FFF, $1001 none. A BASIC one (below $2000) gets
//                 RUN typed; machine code above it waits for its SYS.
//
// A name with "(SYS nnnnn)" in it (No-Intro's way for a cartridge that
// doesn't start by itself) types SYS nnnnn once the VIC-20 has started.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define VICLOAD_PRG_MAX 0x7000          // a program's bytes: up to $1201 + 24 KB
#define VICLOAD_SCRATCH (VICLOAD_PRG_MAX + 0x100)   // vicload_prg's size: room for a zip's entry too

typedef struct {
    const char *error;                  // NULL: loaded
    char type[16];                      // what to type once started ("" none): "RUN\r", "SYS32592\r"
    bool prg;                           // a program waits in vicload_prg
    uint16_t prg_load, prg_len;
    int blocks;                         // cartridge blocks put in
    bool stick_first;                   // reads the paddles, but plays with a stick (vicpad.h)
} vicload_t;

// (also the scratch a zip's entry can unpack into: vicload(..., vicload_prg, VICLOAD_SCRATCH, ...))
extern uint8_t vicload_prg[VICLOAD_SCRATCH];

// Clears the expansion port (no cartridge, no RAM), then puts the file in.
// name: the file's name (a zip's entries' names say where theirs go).
// scratch: room for a zip's entry (16 KB is plenty). mame_fill: a block
// smaller than 8 KB leaves the rest 0, as MAME's software list loads it,
// instead of seeing it again as the hardware does.
void vicload(const char *name, const uint8_t *file, uint32_t size, uint8_t *scratch, uint32_t scratch_max,
             bool mame_fill, vicload_t *out);
// The frame to type at (and put a program in RAM): the VIC-20 is at READY by then
#define VICLOAD_TYPE_FRAME 180
// Puts the program in RAM and sets BASIC's pointers to its end (MAME's
// quickload), then types out->type into the keyboard buffer. Call between
// frames, at VICLOAD_TYPE_FRAME.
void vicload_inject(const vicload_t *v);
