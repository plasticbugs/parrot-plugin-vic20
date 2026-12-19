#!/bin/sh
# The plugin's VIC-20 against MAME 0.288's vic20, game by game:
#   test/vic20/compare.sh OUT FRAMES GAME.zip... 
# Each game's zip (No-Intro's) runs in MAME from its software list entry
# (SOFTZIPS/<name>.zip, the entry's ROMs, named by SOFTMAP, a JSON of
# No-Intro zip -> [entry]) and in the model (test/vic20/model.c, -mamefill),
# both with test/vic20/play.script, and tools/mame-compare/compare.py
# says how far they agree. BIOS: MAME's vic20.zip (by CRC). MAME runs
# headless (mame-dump.sh). PADDLES=1: MAME's paddles in the control port
# (-joy1 pad, vic20pad.desc) and test/vic20/paddle.script, the model with
# -paddles.
set -u
cd "$(dirname "$0")/../.."
out=$1; frames=$2; shift 2
: "${BIOS:?BIOS=vic20.zip}" "${SOFTZIPS:?SOFTZIPS=folder of entry zips}" "${SOFTMAP:?SOFTMAP=softmap.json}"
HASH=${HASH:-/opt/homebrew/share/mame/hash}
desc=test/vic20/vic20.desc script=test/vic20/play.script mame_pad= model_pad=
if [ -n "${PADDLES:-}" ]; then
    desc=test/vic20/vic20pad.desc script=test/vic20/paddle.script mame_pad="-media joy1 pad" model_pad=-paddles
fi
mkdir -p "$out"
for game in "$@"; do
    base=$(basename "$game" .zip)
    soft=$(python3 -c 'import json,sys; v=json.load(open(sys.argv[1])).get(sys.argv[2],[]); print(v[0] if len(v)==1 else "")' "$SOFTMAP" "$base.zip")
    if [ -z "$soft" ]; then echo "$base | no software list entry"; continue; fi
    d="$out/$soft"; mkdir -p "$d"
    if [ ! -f "$d/mame.done" ]; then
        tools/mame-compare/mame-dump.sh "$desc" "$d" -roms "$BIOS" -roms "$SOFTZIPS/$soft.zip" \
            -hash "$HASH" -media iec8 "" -media cart "$soft" -frames "$frames" -pixevery 60 \
            -script "$script" $mame_pad > "$d/dump.log" 2>&1 || { echo "$base | MAME failed"; continue; }
    fi
    build-mac/vic20model -bios "$BIOS" -cart "$game" -mamefill -frames "$frames" -dump "$d/model.dump" \
        -pix "$d/model.pix" -pixevery 60 -taps "$d/model.taps" -script "$script" $model_pad 2> "$d/model.log" \
        || { echo "$base | model failed: $(cat "$d/model.log")"; continue; }
    tools/mame-compare/compare.py "$desc" "$d/mame.dump" "$d/model.dump" "$d/mame.pix" "$d/model.pix" \
        --taps "$d/mame.taps" "$d/model.taps" > "$d/compare.txt" 2>&1
    echo "$base | $soft | $(grep -c 'identical$\|frames identical$' "$d/compare.txt") | $(grep -v '^frames' "$d/compare.txt" | grep -v '[0-9]*/\([0-9]*\) frames identical$' | tr -s ' ' | tr '\n' ';')"
done
