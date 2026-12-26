#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 Parrot Cart contributors
"""megascript.py ITEM...: an input script (ITEM.script in the folder -o
names) that starts an item of the Mega-Cart's menus and plays it as
play.script does. ITEM is C (the cartridges), T (the tapes) or U (the
utilities) and its number in the list, from 0 (megarun -list says them): C142.
M is the menu alone, with its pages and the letters."""
import os
import sys

args = sys.argv[1:]
out = "."
if args[:1] == ["-o"]:
    out = args[1]
    args = args[2:]
here = os.path.dirname(os.path.abspath(__file__))
START = 1200


def script(item):
    ev = []

    def hold(at, value, name="JOY", frames=6):
        ev.append((at, name, value))
        ev.append((at + frames, name, 0))
    if item == "M":
        hold(200, 0x80, ":COL4")                    # F1: help
        hold(300, 0x20)
        hold(420, 0x20)                             # the cartridges
        for i in range(5):
            hold(520 + 60 * i, 0x80, ":COL7")       # F7: the next page
        hold(840, 0x02, ":COL5")                    # S
        for i in range(12):
            hold(900 + 16 * i, 0x02)
        hold(1200, 0x80, ":COL6")                   # F5: a page back
        return ev
    for i in range(" TU".index(item[0]) if item[0] != "C" else 0):
        hold(180 + 14 * i, 0x02, frames=5)
    n = int(item[1:])
    hold(212, 0x20)
    for i in range(n // 19):
        hold(300 + 50 * i, 0x80, ":COL7")
    for i in range(n % 19):
        hold(800 + 16 * i, 0x02, frames=5)
    hold(1110, 0x20)
    hold(1190, 0x20)
    with open(os.path.join(here, "play.script")) as f:
        for ln in f:
            w = ln.split("#")[0].split()
            if len(w) == 3:
                ev.append((int(w[0]) + START, w[1], int(w[2], 16)))
    return ev


for item in args:
    with open(os.path.join(out, item + ".script"), "w") as f:
        for at, name, value in sorted(script(item), key=lambda e: e[0]):
            f.write("%d %s %x\n" % (at, name, value))
