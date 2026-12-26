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
//                 (Each with or without its load address in front.)
//   .bin .rom     $A000 if it starts a cartridge
//   .prg          its first two bytes say where. $8000 and up: a
//                 cartridge's ROM, as above. 16 KB at $2000, $4000 or $6000
//                 whose second half starts a cartridge: that cartridge, as
//                 .20, .40 and .60. Else below $8000: a program, put in RAM
//                 once the VIC-20 has started (vicload_inject), with the
//                 RAM expansion its address asks for: $0401 the 3 KB at
//                 $0400, $1201 (or anything from $1200 to $7FFF) 24 KB at
//                 $2000-$7FFF, $1001 none. A BASIC one (below $2000) gets
//                 RUN typed; machine code above it waits for its SYS.
//
// A cartridge in more than one file (most .prg dumps of the 16K ones):
// "Moon Patrol-6000.prg" and "Moon Patrol-a000.prg", "NAME.60" and
// "NAME.a0". Opening either loads both: the names are the same but for the
// place. In .prg files the place is the address in the name (-6000, _A000,
// [6000]). Each goes where its load address says, whatever its name does,
// and one of them must start a cartridge at $A000, or it's a program as
// above. In a zip the
// .prg files' load addresses are enough, whatever their names.
//
// A name with "(SYS nnnnn)" in it (No-Intro's way for a cartridge that
// doesn't start by itself) types SYS nnnnn once the VIC-20 has started.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VICLOAD_PRG_MAX 0x7000          // a program's bytes: up to $1201 + 24 KB
#define VICLOAD_SCRATCH (VICLOAD_PRG_MAX + 0x100)   // vicload_prg's size: room for a zip's entry too

typedef struct {
    const char *error;                  // NULL: loaded
    const char *why[3];                 // more of what's wrong with the file, if it's known (NULL ends them)
    char type[16];                      // what to type once started ("" none): "RUN\r", "SYS32592\r"
    bool prg;                           // a program waits in vicload_prg
    uint16_t prg_load, prg_len;
    int blocks;                         // cartridge blocks put in
    bool stick_first;                   // reads the paddles, but plays with a stick (vicpad.h)
} vicload_t;

// (also the scratch a zip's entry can unpack into: vicload(..., vicload_prg, VICLOAD_SCRATCH, ...))
// VICLOAD_SCRATCH bytes, aligned for words, set before a .prg or a .zip is
// loaded: on the cart, in the PSRAM (no other file needs it)
extern uint8_t *vicload_prg;

// Clears the expansion port (no cartridge, no RAM), then puts the file in.
// name: the file's name (a zip's entries' names say where theirs go).
// scratch: room for a zip's entry (16 KB is plenty). mame_fill: a block
// smaller than 8 KB leaves the rest 0, as MAME's software list loads it,
// instead of seeing it again as the hardware does.
void vicload(const char *name, const uint8_t *file, uint32_t size, uint8_t *scratch, uint32_t scratch_max,
             bool mame_fill, vicload_t *out);
// Does a file of this name need vicload_prg? (.prg, .zip)
bool vicload_unpacks(const char *name);
// ---- a cartridge in more than one file: main.c looks through the folder ----
typedef struct {
    const char *name;
    const uint8_t *data;
    uint32_t size;
} vicload_file_t;
#define VICLOAD_PLACES 6                // the places a part can go
#define VICLOAD_PART_MAX 0x2002         // a part's most bytes: 8 KB and a load address
// Is this file one part of a cartridge, by its name and its bytes?
bool vicload_is_part(const char *name, const uint8_t *file, uint32_t size);
// Is cand the name of another part of name's cartridge? 2: the same name but
// for the place (*at: 0-5, which one). 1: one of the two says more after its
// place ("K-Star Patrol-6000-NTSC.prg", "K-Star Patrol-a000.prg"): right
// only if it's the only one. (A plain name doesn't take an "-orig" file: that
// is another dump. An -orig one takes the plain file if it has no -orig.) 0: no.
int vicload_other(const char *name, const char *cand, int *at);
// The file opened is a .prg named as a part, and no other part is there: the
// name of the one it wants, into want. 1: this is a first half. 2: a second
// half, whose first may be at 2000 instead of the 6000 in want. 0: it isn't
// one, or it can't be said.
int vicload_missing(const char *name, const uint8_t *file, uint32_t size, char *want, size_t max);
// The parts put in, f[0] the one opened (clears the port first, as vicload
// does; out->error if two go to the same place). false, and nothing done, if they don't make a cartridge: load
// f[0] by itself.
bool vicload_parts(const vicload_file_t *f, int nf, bool mame_fill, vicload_t *out);

// The frame to type at (and put a program in RAM): the VIC-20 is at READY by then
#define VICLOAD_TYPE_FRAME 180
// Puts the program in RAM and sets BASIC's pointers to its end (MAME's
// quickload), then types out->type into the keyboard buffer. Call between
// frames, at VICLOAD_TYPE_FRAME.
void vicload_inject(const vicload_t *v);
