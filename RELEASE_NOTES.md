Changes since 0.1.3:

- The Mega-Cart works. Put its 2 MB `.rom` file in `/VIC-20`, unzipped, and open it. Its menu, games and programs run at full speed.
- Hold both fire buttons and press 0 to go back to the Mega-Cart's menu from a game. That's B, A and Select on a USB pad, and F12 on a USB keyboard.
- The Mega-Cart's favorites and settings are saved in a `.sav` file beside the ROM.
- `.rom` cartridges for $A000 open too. A `.70` file doesn't open by itself any more. Open the `.60` or `.a0` file it belongs to.

It's made from MAME's VIC-20 and Mega-Cart (BSD 3-Clause), with the NES plugin's picture encoder (LGPL-2.1), TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the BSD 3-Clause license, except the picture encoder (LGPL-2.1). The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-vic20/tree/v0.1.4
