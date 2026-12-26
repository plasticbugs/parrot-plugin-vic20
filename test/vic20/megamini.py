#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 Parrot Cart contributors
"""A Mega-Cart ROM of our own for the tests, with none of the real one's data.

    megamini.py OUT.rom

Its menu bank counts its starts in the battery RAM ("PARROT" and the count at
$9800), prints MENU and the count, and starts bank 5 over bank 6 when fire is
pressed. That one checks the banks, the RAM and its write switch, and prints
BANKS OK, or BAD and the number of the check that failed.
"""
import sys

CHROUT, CHECK = 0xFFD2, 0x02A0          # KERNAL; the check's number


def w(a):
    return [a & 255, a >> 8]


def lda(v): return [0xA9, v]
def sta(a): return [0x8D] + w(a)
def out(s): return [x for c in s for x in (lda(ord(c)) + [0x20] + w(CHROUT))]


def put(a, v): return lda(v) + sta(a)


def bank(code):
    # $A000: the start and NMI addresses, A0CBM, then the VIC-20 set up as the KERNAL does it
    setup = [0x20, 0x8D, 0xFD, 0x20, 0x52, 0xFD, 0x20, 0xF9, 0xFD, 0x20, 0x18, 0xE5, 0x58]
    b = bytes([0x09, 0xA0, 0x09, 0xA0]) + b"A0\xc3\xc2\xcd" + bytes(setup + code)
    assert len(b) <= 0x2000
    return b.ljust(0x2000, b"\0")


menu = []
for i, c in enumerate(b"PARROT"):
    menu += put(0x9800 + i, c)
menu += [0xEE] + w(0x9806)              # one more start
menu += out("MENU ") + [0xAD] + w(0x9806) + [0x29, 15, 0x09, 0x30, 0x20] + w(CHROUT)
menu += [0xAD] + w(0x9111) + [0x29, 0x20, 0xD0, 0xF9]       # until fire
menu += put(0x9C80, 5) + put(0x9D00, 6) + sta(0x9E00) + [0x4C, 0x00, 0x00]


def check(n, a, v):                     # the byte at a is v, or show n
    return put(CHECK, n) + [0xAD] + w(a) + [0xC9, v, 0xF0, 3, 0x4C, 0xFE, 0xFE]


# from the cassette's buffer and on ($033C): it switches the bank it came from
ram = check(1, 0x3FFF, 6) + check(2, 0x5FFF, 6) + check(3, 0x7FFF, 6) + check(4, 0xBFFF, 5)
ram += put(0x9C80, 0xC0) + put(0x9D00, 0x80)
for n, a in enumerate((0x2000, 0x4000, 0x6000, 0xA000)):
    ram += put(a, 0x51 + n)
ram += put(0x9C80, 0x80)                # the RAM can't be written now
for n, a in enumerate((0x2000, 0x4000, 0x6000, 0xA000)):
    ram += put(a, 0xEE)
for n, a in enumerate((0x2000, 0x4000, 0x6000, 0xA000)):
    ram += check(5 + n, a, 0x51 + n)
ram += put(0x9D00, 6) + check(9, 0xBFFF, 6)                 # the low bank at $A000
ram += put(0x9C80, 5) + check(10, 0xBFFF, 5) + check(11, 0x3FFF, 6)
ram += out("BANKS OK")
stop = 0x1000 + len(ram)
ram += [0x4C] + w(stop)
bad = 0x1000 + len(ram)
ram += out("BAD ") + [0xAD] + w(CHECK) + [0x09, 0x40, 0x20] + w(CHROUT) + [0x4C] + w(stop)
ram = bytes(ram).replace(b"\x4c\xfe\xfe", b"\x4c" + bytes(w(bad)))
# copied to $1000 (the screen is at $1E00), two pages, and started
game = [0xA2, 0] + [0xBD] + w(0xA100) + [0x9D] + w(0x1000) + [0xBD] + w(0xA200) + [0x9D] + w(0x1100)
game += [0xE8, 0xD0, 0xF1, 0x4C] + w(0x1000)
assert len(ram) <= 0x200
game = bytearray(bank(game))
game[0x100:0x100 + len(ram)] = ram
rom = bytearray(0x200000)
for i in range(256):                    # each bank's last byte: its number
    rom[i * 0x2000 + 0x1FFF] = i & 127
game[0x1FFF] = 5
rom[(128 + 5) * 0x2000:(128 + 6) * 0x2000] = game
menu = bytearray(bank(menu))
menu[0x1FFF] = 127
rom[255 * 0x2000:] = menu
open(sys.argv[1], "wb").write(rom)
