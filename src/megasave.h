// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// megasave -- the Mega-Cart's battery RAM on the card: "<ROM name>.sav"
// beside the ROM, its 8 KB as VICE keeps it, so it can go either way. After
// the NES plugin's saves (nessave.c), with less to do.
//
//   at the start    the .sav found and loaded, or made, after any write a
//                   power cut broke off is put right
//   each TV frame   a sector or two looked at. A second and a half after the
//                   last change (a minute at most), the changed ones are
//                   written, one a frame, when the frame has the time
//   going back      whatever isn't written yet
//
// A write goes to a journal first, /VIC-20/Saves.jnl: the sectors, then a
// header that names the .sav and sums them, then the .sav itself, then the
// header is marked done. Power cut before the header: the .sav is as it was.
// After it: the next start writes the sectors again, if each one in the .sav
// is still the old one, the new one, or the one the cut met. Without the
// journal (a full card) nothing is saved.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvlaunch.h"
#include "cvsd.h"

#define MSV_ROOM 0x2600                 // the bytes it keeps in room

// Before the VIC-20 starts, with the card mounted and the launch block's file
// open. room: MSV_ROOM bytes of its own (aligned for words) for as long as it runs. pump: serves
// the console between the card's steps.
void msv_start(fs_t *fs, const cvl_t *b, uint8_t *room, void (*pump)(void));
// each TV frame, once its list is out: t_frame, when the frame started
void msv_frame(uint32_t t_frame);
// on the way back to the menu (cvf_on_exit)
void msv_exit(void);
// why it isn't saving ("" when it is), for the menu's note
const char *msv_why(void);
