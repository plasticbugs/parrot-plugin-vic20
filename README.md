# VIC-20

Commodore VIC-20 cartridges and programs on the ColecoVision. Started from the Plugins page, with no game picked, it starts in the VIC-20's BASIC.

## Controls

- Stick: the VIC-20's joystick
- Either fire button: the joystick's fire button
- Keypad 1, 2, 3, 4: F1, F3, F5, F7
- Keypad 5, 6, 7, 8: the keys 1, 2, 3, 4
- Keypad 9 and 0: Y and N
- Keypad \*: RETURN
- Keypad #: SPACE
- Both fire buttons held and # pressed: the joystick or the paddles, by hand (B, A and Y on a USB pad)
- A USB game pad: the d-pad or left stick is the joystick, B and A fire, X is RETURN, Y is SPACE, Start F1, Select F3, L F5 and R F7
- A USB keyboard: the VIC-20's keyboard, with the symbols where a US keyboard prints them. Esc is RUN/STOP, Page Up RESTORE, Tab CTRL, Alt or Command the Commodore key, Home CLR/HOME, Insert INST, the arrows the cursor keys, F1 to F8 the function keys
- RESET, or both fire buttons and \* held for 2 seconds (Select and Start on a USB pad): back to the cart's menu

## Mega-Cart

- The Mega-Cart is a cartridge of about 250 games and programs with a menu, made by the Denial community. Put its ROM on the card in `/VIC-20` as a `.rom` file of 2,097,152 bytes, not in a zip, and open it. It takes about 2 seconds to load.
- Both fire buttons held and 0 pressed (B, A and Select on a USB pad, F12 on a USB keyboard): the Mega-Cart's reset button. It goes back to the Mega-Cart's menu from any game.
- In its menu, the stick moves and fire picks. Keypad 1 is help, 2 the filter, 3 and 4 the page before and after. 5 to 8 are F2 (the extras), F4 (the music), F6 and F8 (the first and last page). 9 marks a favorite and 0 goes back.
- Its battery RAM, with your favorites and the music setting, is saved by itself in a `.sav` file beside the ROM, with the same 8 KB as VICE's. It's written a second or two after a change. `Saves.jnl` in `/VIC-20` keeps a save whole if the power goes off during it.
- Some of its games ask for a key the keypad doesn't have, like P to start Jelly Monsters. Those need a USB keyboard.
- Its disk programs start, but there's no drive for them. Easyload+ says DEVICE NOT PRESENT. The Munakois demo in the extras is for a PAL VIC-20 and shows only a green screen.

## Paddles

- A game that reads the paddles all the time gets them by itself: Pinball Spectacular, Sea Wolf, Super Smash, Clowns (Paddle), The Dancing Bear and Skibbereen. Omega Race and Star Post can be played either way, and start with the joystick.
- Paddle 1: the stick's left and right turn it, and either fire button is its button. A USB pad's left stick puts it where the stick points, with B or A its button. A USB mouse turns it too, with its left button.
- Paddle 2: controller 2, a second USB pad, or the first pad's right stick with ZR its button.
- Both fire buttons and # switch between the joystick and the paddles. That stays until you leave the game.

## What it needs

- The VIC-20's BIOS in `/BIOS` on the card: MAME's `vic20.zip`, No-Intro's `[BIOS] Commodore VIC-20 (USA).zip`, or the three ROMs, BASIC (901486-01), the NTSC KERNAL (901486-06) and the characters (901460-03). It knows them by what's in them, so their names don't matter.
- Games go in `/VIC-20`. It opens No-Intro's zips and the `.a0`, `.b0`, `.20`, `.40` and `.60` cartridge files, named for where they go, `.rom` cartridges for $A000, and `.prg` programs. A `.70` file loads with the `.60` or `.a0` file it belongs to.
- A 16K cartridge can be one file or two. Two files, like `Moon Patrol-6000.prg` and `Moon Patrol-a000.prg`, or `NAME.60` and `NAME.a0`, go in the same folder with the same name except for the address. Open either one and both load. If the other half isn't there, the screen says which file it needs. A fire button starts the file by itself, for a program like `Vicmon-6000.prg`.
- A 16K file has to be named `.20`, `.40` or `.60` for where its first half goes, or be a `.prg` with its load address. A 16K `.a0`, `.bin` or `.rom` file doesn't say where it goes, so it won't load.
- A program that loads below $2000 is put in memory once the VIC-20 has started and RUN is typed for it, with 3K or 24K of RAM added if its address asks for it. For a cartridge with "(SYS nnnnn)" in its name, the SYS is typed, and for the five Scott Adams adventures whatever their names are.
- For game pads, a mouse and a keyboard, a powered USB hub between them and the cart.

## How it differs from a VIC-20

- The TV shows 192 lines. A screen of up to 192 lines (most games use 184) is shown whole. A taller one is squeezed to fit, with pairs of lines made one, spread evenly.
- The cart runs each VIC-20 frame and then shows it, so the picture is a frame behind a real VIC-20's, as it is in MAME.
- When most of the screen changes at once, as when a game scrolls all of it, the cart may not have time for all of it in one frame. Then the part it didn't get to shows a frame later.
- A multicolour character has four colours in each row of 8 pixels, and the console two, so where four meet, two of them show.
- The console has 15 colours to the VIC-20's 16, so purple and light purple are both magenta, cyan and light cyan both cyan, and yellow and light yellow both light yellow.
- The sound is the three voices and the noise on the console's sound chip, set once a frame. The lowest bass notes play an octave or two higher, and the noise has 3 pitches where the VIC-20 has 128.
- There's no tape, disk drive, printer or light pen. It's an NTSC VIC-20, so a PAL-only game may not run right.

## Credits

- The VIC-20 follows MAME 0.288's vic20 driver: `vic20.cpp` by Curt Coder, the 6560 VIC by Peter Trauner, the 6522 VIA by Peter Trauner and Mathis Rosenhauer, the 6502 by Olivier Galibert and the scheduler by Aaron Giles, BSD 3-Clause: <https://github.com/mamedev/mame>
- The Mega-Cart follows MAME's `megacart.cpp` by Curt Coder, BSD 3-Clause.
- The picture encoder, lib/nescv, from the Parrot Cart NES plugin, by the Parrot Cart contributors, LGPL 2.1: <https://github.com/plasticbugs/parrot-plugin-nes>
- The colours are from VICE's palette, as MAME has it.
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

VIC-20 is a trademark of its owner. This plugin isn't made or approved by them.

Source: <https://github.com/plasticbugs/parrot-plugin-vic20>

## License

BSD-3-Clause, except lib/nescv, which is LGPL 2.1. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## Building

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

That makes `build/VIC20.CVP`, for the card's `/PLUGINS/SYSTEMS` folder.

## Testing

The VIC-20 itself (`src/vic20.c`, `via6522.c`, `vic6560.c`) is checked against MAME 0.288, frame by frame, with the Mac model in `test/vic20`:

- `test/vic20/mk.sh` builds the model.
- `test/vic20/compare.sh OUT FRAMES GAME.zip...` runs each game in MAME (from its software list entry, headless) and in the model, with the same inputs (`test/vic20/play.script`), and compares the RAM, the colour RAM, the 6502's registers, the VIC's and the VIAs' registers each frame, a picture each second, and every write to the VIC with its time.
- `PADDLES=1 test/vic20/compare.sh ...` does the same with MAME's paddles in the control port (`-joy1 pad`) and `test/vic20/paddle.script`, which turns both knobs and presses their buttons. The model's `-auto` says when the plugin would take the paddles by itself (`src/vicpad.h`), and `-potranges` which frames read them.
- `test/vic20/bench.c` counts a list's work on the cart's M33 with `tools/armcount` (the command is in the file).
- `sim/vic20.sh --card CARD --open /VIC-20/GAME.zip` plays it in the simulator.

`test/vic20/layouts.py build-mac/vic20model [GAME.zip...]` checks where each kind of cartridge file goes, with files it makes up. It cuts up your own 16K games the same ways if you give it any.

The Mega-Cart's ROM isn't in the repository either. With your own:

- `test/vic20/megarun.c` starts every item of its menus in the model and says which run (the commands are in the file).
- `test/vic20/megacmp.sh OUT FRAMES SCRIPT...` compares items with MAME 0.288, with the banks done by `test/vic20/megacart.lua`, as 0.288 has no ROM in its Mega-Cart. `test/vic20/megascript.py` makes the input scripts.
- `test/run.sh vic20-mega` needs only the BIOS. It runs a small Mega-Cart ROM of our own, `test/vic20/megamini.py`.

The plugin itself runs on the kit's models of the console and the card with `test/run.sh --plugin`. The BIOS isn't in the repository, so give it and a game of yours: `VIC20_BIOS=vic20.zip VIC20_GAME=game.zip test/run.sh --plugin`, and `VIC20_PADDLES=pinball.zip` (Pinball Spectacular) for the paddles. Without them only the run with no BIOS on the card and `layouts.py` are made. `sim/test.sh` takes the same two.
