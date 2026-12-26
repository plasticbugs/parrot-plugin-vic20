Changes since 0.1.2:

- 16K cartridges in two files now load. Put both in the same folder, like `Moon Patrol-6000.prg` and `Moon Patrol-a000.prg`, and open either one. Before, one half went to READY and the other to a black screen.
- 16K cartridges in one `.prg` file load too, and so do two `.prg` files in a zip.
- `.20`, `.40`, `.60`, `.70`, `.a0` and `.b0` files that still have their load address in front now load.
- The Scott Adams adventures start by themselves, whatever their files are called.
- A `.prg` program in a zip with other files, like a text file, could be damaged as it loaded. That's fixed.
- When half of a cartridge is missing, the screen says which file it needs. It says more about why other files can't be used, too.

It's made from MAME 0.288's VIC-20 (BSD 3-Clause), with the NES plugin's picture encoder (LGPL-2.1), TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the BSD 3-Clause license, except the picture encoder (LGPL-2.1). The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-vic20/tree/v0.1.3
