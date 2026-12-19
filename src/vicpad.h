// vicpad.h -- the VIC-20's paddles: when the plugin's controls are them
// (its automatic mode), from how often the game reads the pots.
//
// The paddles' fire buttons are the joystick's left and right lines, so a
// stick and a pair of paddles can't both be in the port. A game that reads
// the pots ($9008, $9009) in every frame for a few frames wants paddles: the
// controls become them. One that hasn't read them for a long time gets the
// stick back. Many joystick games read the pots now and then (a frame at
// the start, a routine that reads every VIC register): those never come
// near (two frames running at the most, in all 213 games of the folder),
// so they play as they always have. A game that reads the pots
// steadily but is played with a stick unless paddles are plugged in (Omega
// Race, Star Post) is the plugin's to leave alone (vicload's stick_first).
//
// Plain C, header-only: the plugin and the model share it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define VICPAD_ON 8             // the pots read in each of the last this many frames: paddles
#define VICPAD_OFF (20 * 60)    // not read for this many frames (20 s): the stick again

typedef struct {
    uint32_t seen;              // vic_pot_reads at the last frame
    uint32_t window;            // a bit a frame, the newest lowest: the pots read in it
    uint32_t quiet;             // frames since they were last read
    bool on;                    // paddles
} vicpad_auto_t;

// After each VIC-20 frame, with vic_pot_reads: paddles (true) or the stick
static inline bool vicpad_auto(vicpad_auto_t *a, uint32_t reads) {
    const bool read = reads != a->seen;
    a->seen = reads;
    a->window = a->window << 1 | (read ? 1u : 0u);
    a->quiet = read ? 0 : a->quiet + 1;
    if (!a->on && (a->window & ((1u << VICPAD_ON) - 1)) == (1u << VICPAD_ON) - 1) a->on = true;
    else if (a->on && a->quiet >= VICPAD_OFF) a->on = false;
    return a->on;
}
