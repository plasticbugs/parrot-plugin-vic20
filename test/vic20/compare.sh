#!/bin/sh
# The plugin's VIC-20 against MAME 0.288's vic20, game by game:
#   test/vic20/compare.sh OUT FRAMES GAME.zip... 
# Each game's zip (No-Intro's) runs in MAME from its software list entry
# (SOFTZIPS/<name>.zip, the entry's ROMs, named by SOFTMAP, a JSON of
# No-Intro zip -> [entry]) and in the model (test/vic20/model.c, -mamefill),
# both with test/vic20/play.script, and tools/mame-compare/compare.py
# says how far they agree. BIOS: MAME's vic20.zip (by CRC). MAME runs
# headless (mame-dump.sh).
set -u
cd "$(dirname "$0")/../.."
out=$1; frames=$2; shift 2
: "${BIOS:?BIOS=vic20.zip}" "${SOFTZIPS:?SOFTZIPS=folder of entry zips}" "${SOFTMAP:?SOFTMAP=softmap.json}"
HASH=${HASH:-/opt/homebrew/share/mame/hash}
mkdir -p "$out"
for game in "$@"; do
    base=$(basename "$game" .zip)
    soft=$(python3 -c 'import json,sys; v=json.load(open(sys.argv[1])).get(sys.argv[2],[]); print(v[0] if len(v)==1 else "")' "$SOFTMAP" "$base.zip")
    if [ -z "$soft" ]; then echo "$base | no software list entry"; continue; fi
    d="$out/$soft"; mkdir -p "$d"
    if [ ! -f "$d/mame.done" ]; then
        tools/mame-compare/mame-dump.sh test/vic20/vic20.desc "$d" -roms "$BIOS" -roms "$SOFTZIPS/$soft.zip" \
            -hash "$HASH" -media iec8 "" -media cart "$soft" -frames "$frames" -pixevery 60 \
            -script test/vic20/play.script > "$d/dump.log" 2>&1 || { echo "$base | MAME failed"; continue; }
    fi
    build-mac/vic20model -bios "$BIOS" -cart "$game" -mamefill -frames "$frames" -dump "$d/model.dump" \
        -pix "$d/model.pix" -pixevery 60 -taps "$d/model.taps" -script test/vic20/play.script 2> "$d/model.log" \
        || { echo "$base | model failed: $(cat "$d/model.log")"; continue; }
    tools/mame-compare/compare.py test/vic20/vic20.desc "$d/mame.dump" "$d/model.dump" "$d/mame.pix" "$d/model.pix" \
        --taps "$d/mame.taps" "$d/model.taps" > "$d/compare.txt" 2>&1
    echo "$base | $soft | $(grep -c 'identical$\|frames identical$' "$d/compare.txt") | $(grep -v '^frames' "$d/compare.txt" | grep -v '[0-9]*/\([0-9]*\) frames identical$' | tr -s ' ' | tr '\n' ';')"
done
