Changes since 0.1.0:

- Paddles work now. A game that reads them all the time, such as Pinball Spectacular, Sea Wolf or Super Smash, gets them by itself. Games that don't read the paddles play as they did.
- The stick turns paddle 1, and controller 2's stick turns paddle 2. A USB pad's sticks set them, and a USB mouse turns paddle 1.
- Omega Race and Star Post can be played with either, and start with the joystick. Hold both fire buttons and press # to switch between the joystick and the paddles.
- The controls answer a frame sooner. 0.1.0 often kept one finished picture waiting, so the TV ran a frame behind.

It's made from MAME 0.288's VIC-20 (BSD 3-Clause), with the NES plugin's picture encoder (LGPL-2.1), TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the BSD 3-Clause license, except the picture encoder (LGPL-2.1). The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-vic20/tree/v0.1.1
