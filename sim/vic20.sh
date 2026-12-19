#!/bin/sh
# The VIC-20 plugin in the simulator, with the kit's libraries it builds
# with (CMakeLists.txt):  sim/vic20.sh --card CARD --open /VIC-20/game.zip [simulator options]
cd "$(dirname "$0")/.." || exit 2
exec sim/run.sh src --src '../lib/nescv/nescv.c' --src '../lib/arcade/arcroms.c' --src '../lib/scalen/scalen.c' \
    --define NESCV_FAST_KEYS --define NESCV_MEMO_BITS=10 "$@"
