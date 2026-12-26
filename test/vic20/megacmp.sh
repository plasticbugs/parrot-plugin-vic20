#!/bin/sh
# The Mega-Cart against MAME 0.288's vic20, with its banks done by
# test/vic20/megacart.lua (0.288's own megacart device has no ROM):
#   BIOS=vic20.zip MEGA_ROM=MEGACART.rom test/vic20/megacmp.sh OUT FRAMES SCRIPT...
# Each SCRIPT is an input script (tools/mame-compare/README.md), as
# test/vic20/megascript.py makes them for an item of the menus.
set -u
cd "$(dirname "$0")/../.."
out=$1; frames=$2; shift 2
: "${BIOS:?BIOS=vic20.zip}" "${MEGA_ROM:?MEGA_ROM=the Mega-Cart ROM}"
export MEGA_ROM
desc=test/vic20/vic20.desc
for script in "$@"; do
    d="$out/$(basename "$script" .script)"; mkdir -p "$d"
    [ -f "$d/mame.done" ] || tools/mame-compare/mame-dump.sh "$desc" "$d" -roms "$BIOS" -media iec8 "" \
        -frames "$frames" -pixevery 60 -script "$script" -lua test/vic20/megacart.lua > "$d/dump.log" 2>&1 \
        || { echo "$(basename "$script") | MAME failed"; continue; }
    build-mac/vic20model -bios "$BIOS" -cart "$MEGA_ROM" -frames "$frames" -dump "$d/model.dump" -pix "$d/model.pix" \
        -pixevery 60 -taps "$d/model.taps" -script "$script" 2> "$d/model.log" \
        || { echo "$(basename "$script") | model failed"; continue; }
    tools/mame-compare/compare.py "$desc" "$d/mame.dump" "$d/model.dump" "$d/mame.pix" "$d/model.pix" \
        --taps "$d/mame.taps" "$d/model.taps" > "$d/compare.txt" 2>&1
    echo "$(basename "$script" .script) | $(grep -c 'identical$\|frames identical$' "$d/compare.txt") | $(grep -v '^frames' "$d/compare.txt" | grep -v '[0-9]*/\([0-9]*\) frames identical$' | tr -s ' ' | tr '\n' ';')"
done
