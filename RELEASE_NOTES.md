The first release. VIC-20 plays VIC-20 cartridges and programs on the ColecoVision, with the VIC-20 as MAME 0.288 runs it.

- It needs the VIC-20's BIOS in `/BIOS`: MAME's `vic20.zip`, No-Intro's BIOS zip, or the three ROMs (BASIC, the NTSC KERNAL and the characters). No ROMs or games come with it.
- Put games in `/VIC-20`: No-Intro's zips, the `.a0`, `.b0`, `.20`, `.40`, `.60` and `.70` cartridge files, and `.prg` programs. Press A on one to play it.
- Started from the Plugins page with no game picked, it starts in BASIC.
- A USB keyboard is the VIC-20's keyboard, and USB pads are its joystick, through a powered USB hub.
- The keypad gives F1, F3, F5 and F7, the keys 1 to 4, Y and N, RETURN and SPACE.
- There's no tape, disk drive, printer, paddle or light pen. It's an NTSC VIC-20, so a PAL-only game may not run right.

It's made from MAME 0.288's VIC-20 (BSD 3-Clause), with the NES plugin's picture encoder (LGPL-2.1), TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the BSD 3-Clause license, except the picture encoder (LGPL-2.1). The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-vic20/tree/v0.1.0
