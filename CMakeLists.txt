# VIC-20: Commodore VIC-20 cartridges and programs on the ColecoVision.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/VIC20.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(vic_20 C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-19).
set(BUILD_EPOCH 1797638400)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(vic_20 src/main.c src/vic20.c src/via6522.c src/vic6560.c src/vicload.c src/vicsound.c
               src/vicview.c src/vicpic.c src/megacart.c src/megasave.c)
# a whole picture every TV frame: the frame kernel, reading controller 2 too (paddle 2)
parrotcart_frames(vic_20 CONTROLLER2)

# the kit's libraries: the picture encoder (LGPL-2.1), the ROMs by CRC-32,
# the squeeze for a tall picture, and zips
target_sources(vic_20 PRIVATE ${PARROTCART_DIR}/lib/nescv/nescv.c ${PARROTCART_DIR}/lib/arcade/arcroms.c
               ${PARROTCART_DIR}/lib/scalen/scalen.c ${PARROTCART_SDK}/sdk/swzip.c)
set_source_files_properties(${PARROTCART_DIR}/lib/nescv/nescv.c PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
# the 6502, the VIAs and the VIC run every cycle: fast code, in RAM on the cart
set_source_files_properties(src/vic20.c PROPERTIES COMPILE_OPTIONS "-Os")   # the 6502 core: 48 KB of code (85 at -O2)
set_source_files_properties(src/vicload.c src/megasave.c PROPERTIES COMPILE_OPTIONS "-Os")   # small, not fast
set_source_files_properties(src/via6522.c src/vic6560.c src/vicview.c PROPERTIES COMPILE_OPTIONS "-O3")
# NESCV_MEMO_BITS=10: 8K rows remembered instead of 32K (24 KB of RAM back)
target_compile_definitions(vic_20 PRIVATE NESCV_FAST_KEYS NESCV_MEMO_BITS=10)
target_include_directories(vic_20 PRIVATE src)

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   MIDI_TIMED                    with MIDI_IN or MIDI_OUT: MIDI sent on time
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(vic_20 PADS KEYBOARD MOUSE PSRAM CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(vic_20 ID parrotcart.vic20 NAME "VIC-20" VERSION 0.1.4 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE VIC20.CVP
              HOME /VIC-20 OPENS .zip .a0 .b0 .20 .40 .60 .rom .prg FILE_ICON src/file_icon.txt)
# a change to an icon alone makes the .CVP again
set_property(TARGET vic_20 APPEND PROPERTY LINK_DEPENDS
             ${CMAKE_CURRENT_SOURCE_DIR}/src/icon.txt ${CMAKE_CURRENT_SOURCE_DIR}/src/file_icon.txt)
