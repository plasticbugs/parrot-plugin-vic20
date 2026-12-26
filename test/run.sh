#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [test ...]         default: the template's plugin and every example
#   test/run.sh --plugin [test ...]  the plugin's own tests (and those named)
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# The tests: each name given to wanted as a command, outside comments (`if
# wanted NAME; then`, `if wanted a || wanted b; then`, `wanted NAME &&`).
# --plugin: the ones in the plugin's part, between "# ---- the plugin in
# src/" and "# ---- the examples ----". A name that isn't a test here would
# run nothing and pass: say so instead.
test_names() {
    grep -v '^[[:space:]]*#' | grep -oE '(^|[;&|{!]|then|do|if)[[:space:]]*wanted[[:space:]]+["'"'"']?[A-Za-z0-9_-]+' |
        sed 's/.*wanted[[:space:]][[:space:]]*["'"'"']*//' | sort -u
}
names=$(test_names < "$0")
plugin_names=$(sed -n '/^# ---- the plugin in src\//,/^# ---- the examples ----/p' "$0" | test_names)
asked=
for want in "$@"; do
    if [ "$want" = --plugin ]; then
        [ -n "$plugin_names" ] || { echo "test/run.sh: --plugin, but the plugin's part has no tests" >&2; exit 2; }
        asked="$asked $plugin_names"; continue
    fi
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
    asked="$asked $want"
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E), and must not match a
# pattern that starts with ! ('!psg.* F0': no such line). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
# MAME plays the lists for as long as the run took in the model, so its
# limit is the run's PC_END and a minute more (120 s at the least).
# PC_MAME_SECONDS=N sets it for a run that needs more.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_LIGHT_OFF PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3 PC_MAME_SECONDS
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # MAME's time for the replay: the run's (PC_END, 3 s by default) and a minute more, 120 s at
    # the least, or PC_MAME_SECONDS
    mame_s=$(( ${PC_END:-3000} / 1000 + 60 )); [ $mame_s -lt 120 ] && mame_s=120
    mame_s=${PC_MAME_SECONDS:-$mame_s}
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    log_check "$o/log.txt" "$@" || status=1
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" "$mame_s" >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

# log_check LOG PATTERN... -- LOG must match each pattern (grep -E), and
# not one that starts with !; 1 if it doesn't, saying why
log_check() (
    log=$1; shift
    ok=0
    for want in "$@"; do
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$log" ||
                { echo "  FAIL: $log has: ${want#!}"; grep -E -- "${want#!}" "$log" | head -3 | sed 's/^/    /'; ok=1; } ;;
        *) grep -Eq -- "$want" "$log" || { echo "  FAIL: nothing in $log matches: $want"; ok=1; } ;;
        esac
    done
    exit $ok
)

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY=$(echo $asked)

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders and files if asked:
#   card SPEC [/FOLDER ...] [FILE=/PATH ...]
# a FILE=/PATH copies FILE (on this computer) to /PATH on the card, making
# its folders: card "MS-DOS FAT32:MBRSPUD:game" "$out/game.rom=/GAMES/Game one.rom".
# FILESYSTEM and LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a
# plugin's own cards too: it gives the volume a name, which hdiutil needs
# when the folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do
        case $d in
        *=/*) src=${d%%=/*}; dst=/${d#*=/}     # (first: FILE is often a full path)
            [ -f "$src" ] || { echo "  FAIL: card: no file $src"; exit 1; }
            mkdir -p "$tree$(dirname "$dst")"; cp "$src" "$tree$dst" ;;
        /*) mkdir -p "$tree$d" ;;
        *) echo "  FAIL: card: $d is neither /FOLDER nor FILE=/PATH"; exit 1 ;;
        esac
    done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# a file from a card image, to check its bytes: card_get NAME /PATH FILE
# copies /PATH on card-NAME.cdr to FILE (a save, a <set>.dip, a <set>.nv),
# and fails if the card hasn't one:
#   card_get game /ARCADE/digdug.dip "$out/digdug.dip" &&
#       python3 -I -c 'import sys; d = open(sys.argv[1], "rb").read(); sys.exit(d[:4] != b"DIPS")' "$out/digdug.dip" ||
#       { echo "  FAIL: no digdug.dip"; status=1; }
card_get() (
    img=$out/card-$1.cdr
    rm -f "$3"
    if [ $have_hdiutil = 1 ]; then
        mnt=$out/mnt-$1
        mkdir -p "$mnt"
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        got=0
        [ -f "$mnt$2" ] && cp "$mnt$2" "$3" && got=1
        detach "$mnt"
        [ $got = 1 ]
    else
        # (Linux: mtools copies it out, the partition at its byte offset)
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$2" "$3" 2>/dev/null
    fi
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    file=$out/save-$cname.bin
    card_get "$cname" "$save" "$file" || true
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    # (and tools/cardcat.sh, the cart's file system code, must read the same bytes)
    if ! "$kit/tools/cardcat.sh" "$out/card-$cname.cdr" "$save" "$out/cardcat-$cname.bin" || ! cmp -s "$file" "$out/cardcat-$cname.bin"; then
        echo "  FAIL: tools/cardcat.sh doesn't read $save as $([ $have_hdiutil = 1 ] && echo macOS || echo mtools) does"; ok=0
    fi
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C'). A
# pattern that starts with ! must not show ('!psg.* F0').
# card() puts files of yours on a card image too, FILE=/PATH:
#   card "MS-DOS FAT32:MBRSPUD:fat32" "$out/game.rom=/GAMES/GAME.ROM"
# The VIC-20 needs its BIOS, which the kit can't include: VIC20_BIOS=FILE
# (MAME's vic20.zip, No-Intro's BIOS zip) for the runs that start it, and
# VIC20_GAME=FILE (a game's zip of yours) for the one that plays a game,
# VIC20_PADDLES=FILE (a paddle game's: Pinball Spectacular) for the paddles.
# Without them, those runs are left out and say so. The program run makes
# its own BASIC program, the parts run its own cartridge, and the no-BIOS
# and layouts runs need nothing.
vic20_build="--src ../lib/nescv/nescv.c --src ../lib/arcade/arcroms.c --src ../lib/scalen/scalen.c --define NESCV_FAST_KEYS --define NESCV_MEMO_BITS=10"
if wanted vic20-nobios; then
    card "MS-DOS FAT32:MBRSPUD:fat32" /BIOS /VIC-20
    # shellcheck disable=SC2086
    PC_CARD=$out/card-fat32.cdr PC_END=2500 \
        run vic20-nobios "$kit/src" $vic20_build 'note "VIC-20: no BIOS in /BIOS"' 'back to the menu'
fi
if wanted vic20-basic; then
    if [ -f "${VIC20_BIOS:-}" ]; then
        card "MS-DOS FAT32:MBRSPUD:fat32" "$VIC20_BIOS=/BIOS/VIC20.ZIP"
        # typed on a USB keyboard: PRINT 6*7, Return
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fat32.cdr PC_END=6000 PC_SCRIPT="4000:keydown=13 4040:keyup=13 4080:keydown=15 4120:keyup=15 4160:keydown=0C 4200:keyup=0C 4240:keydown=11 4280:keyup=11 4320:keydown=17 4360:keyup=17 4400:keydown=2C 4440:keyup=2C 4480:keydown=23 4520:keyup=23 4560:mods=02 4580:keydown=25 4620:keyup=25 4640:mods=0 4680:keydown=24 4720:keyup=24 4760:keydown=28 4800:keyup=28 5800:snap=basic" \
            run vic20-basic "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L' 'back to the menu'
    else
        echo "vic20-basic"; echo "  (left out: VIC20_BIOS isn't a file)"
    fi
fi
if wanted vic20-prg; then
    if [ -f "${VIC20_BIOS:-}" ]; then
        # 10 PRINT "PARROT";FRE(0) / 20 GOTO 10, at $1201: 24K of RAM added, RUN typed
        python3 -c 'import sys
p = bytes([0x01, 0x12, 0x10, 0x12, 10, 0, 0x99]) + b"\"PARROT\";" + bytes([0xb8]) + b"(0)\0" + bytes([0x16, 0x12, 20, 0, 0x89]) + b"10\0\0\0"
open(sys.argv[1], "wb").write(p)' "$out/parrot.prg"
        card "MS-DOS FAT32:MBRSPUD:fat32" "$VIC20_BIOS=/BIOS/VIC20.ZIP" "$out/parrot.prg=/VIC-20/PARROT.PRG"
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fat32.cdr PC_OPEN="/VIC-20/PARROT.PRG" PC_END=6000 PC_SCRIPT="5800:snap=prg" \
            run vic20-prg "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L' 'back to the menu'
    else
        echo "vic20-prg"; echo "  (left out: VIC20_BIOS isn't a file)"
    fi
fi
# a cartridge as files of every kind, through the loader (the Mac model: no BIOS, no ROMs)
if wanted vic20-layouts; then
    echo "vic20-layouts"
    if "$kit/test/vic20/mk.sh" && python3 -I "$kit/test/vic20/layouts.py" "$kit/build-mac/vic20model" >"$out/layouts.txt" 2>&1; then
        echo "  $(tail -1 "$out/layouts.txt")"
    else echo "  FAIL:"; grep -A1 FAIL "$out/layouts.txt" | sed 's/^/  /'; status=1; fi
fi
# a 16K cartridge of our own, as one file, and as two (each opened) from a
# folder with others in it: the same picture. And with two files that could be its first half
if wanted vic20-parts; then
    if [ -f "${VIC20_BIOS:-}" ]; then
        # $A000: starts, and jumps to $6000, which sets the VIC-20 up and prints
        python3 -I -c 'import sys
o = sys.argv[1]
hi = (bytes([0x09, 0xa0, 0x09, 0xa0]) + b"A0\xc3\xc2\xcd" + bytes([0x4c, 0x00, 0x60])).ljust(0x2000, b"\0")
code = bytes([0x20, 0x8d, 0xfd, 0x20, 0x52, 0xfd, 0x20, 0xf9, 0xfd, 0x20, 0x18, 0xe5, 0x58, 0xa2, 0x00,
              0xbd, 0x40, 0x60, 0xf0, 0x06, 0x20, 0xd2, 0xff, 0xe8, 0xd0, 0xf5, 0x4c, 0x1a, 0x60])
lo = (code.ljust(0x40, b"\0") + b"BOTH HALVES ARE HERE\0").ljust(0x2000, b"\0")
for name, data in (("one.60", lo + hi), ("lo.prg", b"\0\x60" + lo), ("hi.prg", b"\0\xa0" + hi)):
    open(f"{o}/{name}", "wb").write(data)' "$out"
        card "MS-DOS FAT32:MBRSPUD:parts" "$VIC20_BIOS=/BIOS/VIC20.ZIP" "$out/one.60=/VIC-20/One.60" \
            "$out/lo.prg=/VIC-20/Halves-6000.prg" "$out/hi.prg=/VIC-20/Halves-a000.prg" "$out/hi.prg=/VIC-20/Others-a000.prg" \
            "$out/lo.prg=/VIC-20/Which-6000-NTSC.prg" "$out/lo.prg=/VIC-20/Which-6000-PAL.prg" "$out/hi.prg=/VIC-20/Which-a000.prg" \
            "$out/lo.prg=/VIC-20/Lone Half With a Long Name-6000.prg"
        for p in "one One.60" "first Halves-6000.prg" "second Halves-a000.prg" "ntsc Which-6000-NTSC.prg"; do
            # shellcheck disable=SC2086
            PC_CARD=$out/card-parts.cdr PC_OPEN="/VIC-20/${p#* }" PC_END=6000 \
                run "vic20-parts-${p%% *}" "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L' 'back to the menu'
            cmp -s "$out/vic20-parts-one/screen.png" "$out/vic20-parts-${p%% *}/screen.png" ||
                { echo "  FAIL: not the picture One.60 gives"; status=1; }
        done
        # shellcheck disable=SC2086
        PC_CARD=$out/card-parts.cdr PC_OPEN="/VIC-20/Which-a000.prg" PC_END=2500 \
            run vic20-parts-which "$kit/src" $vic20_build 'note "VIC-20: which other half\?"' 'back to the menu'
        # shellcheck disable=SC2086
        PC_CARD=$out/card-parts.cdr PC_OPEN="/VIC-20/Lone Half With a Long Name-6000.prg" PC_END=3500 \
            run vic20-parts-missing "$kit/src" $vic20_build 'note "VIC-20: its other half is gone' '!note "VIC20' 'back to the menu'
        # and a fire button starts it by itself (it could be a program, Vicmon-6000.prg): the VIC-20 at READY
        # shellcheck disable=SC2086
        PC_CARD=$out/card-parts.cdr PC_OPEN="/VIC-20/Lone Half With a Long Name-6000.prg" PC_END=9000 PC_SCRIPT="3500:joy=fire 3700:joy=" \
            run vic20-parts-anyway "$kit/src" $vic20_build 'note "VIC-20: its other half is gone' 'note "VIC20 [56][0-9]/s 0L' 'back to the menu'
    else
        echo "vic20-parts"; echo "  (left out: VIC20_BIOS isn't a file)"
    fi
fi
# a Mega-Cart ROM of our own: its menu, its banks and RAM, the reset button (both fires and 0), and the
# battery RAM saved, the last change on the way out: the .sav has the third start, on a card without it and with it
if wanted vic20-mega; then
    if [ -f "${VIC20_BIOS:-}" ]; then
        python3 -I "$kit/test/vic20/megamini.py" "$out/mini.rom"
        dd if=/dev/zero of="$out/big.rom" bs=1048576 count=2 2>/dev/null
        card "MS-DOS FAT32:MBRSPUD:mega" "$VIC20_BIOS=/BIOS/VIC20.ZIP" "$out/mini.rom=/VIC-20/Mini.rom" "$out/big.rom=/VIC-20/Big.rom"
        # shellcheck disable=SC2086
        PC_CARD=$out/card-mega.cdr PC_OPEN="/VIC-20/Mini.rom" PC_END=12000 \
            PC_SCRIPT="5500:snap=menu 6000:joy=fire 6200:joy= 8500:snap=banks 9000:joy=fire+fire2 9100:key=0 9300:key= 9400:joy= 11800:snap=again" \
            run vic20-mega "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L[^!]*"$' 'back to the menu'
        # shellcheck disable=SC2086
        PC_CARD=$out/card-mega.cdr PC_OPEN="/VIC-20/Mini.rom" PC_END=8500 PC_SCRIPT="6000:joy=fire 6200:joy=" \
            run vic20-mega-2 "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L[^!]*"$' 'back to the menu'
        cmp -s "$out/vic20-mega/banks.png" "$out/vic20-mega-2/screen.png" || { echo "  FAIL: the second start isn't like the first"; status=1; }
        python3 -I -c 'import sys
d = open(sys.argv[1], "rb").read()
sys.exit(0 if b"PARROT\3" in d and b"PARROT\4" not in d else "  FAIL: the battery RAM on the card has not counted three starts")' "$out/card-mega.cdr" || status=1
        card_fsck mega FAT32
        # shellcheck disable=SC2086
        PC_CARD=$out/card-mega.cdr PC_OPEN="/VIC-20/Big.rom" PC_END=2500 \
            run vic20-mega-not "$kit/src" $vic20_build 'note "VIC-20: the file is too big"' 'back to the menu'
        # shellcheck disable=SC2086
        PC_CARD=$out/card-mega.cdr PC_OPEN="/VIC-20/Mini.rom" PC_NO_PSRAM=1 PC_END=2500 \
            run vic20-mega-nopsram "$kit/src" $vic20_build "note \"VIC-20: the PSRAM didn't answer\"" 'back to the menu'
    else
        echo "vic20-mega"; echo "  (left out: VIC20_BIOS isn't a file)"
    fi
fi
if wanted vic20-game; then
    if [ -f "${VIC20_BIOS:-}" ] && [ -f "${VIC20_GAME:-}" ]; then
        card "MS-DOS FAT32:MBRSPUD:fat32" "$VIC20_BIOS=/BIOS/VIC20.ZIP" "$VIC20_GAME=/VIC-20/GAME.ZIP"
        # keypad 1 (F1), then the stick round with fire
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fat32.cdr PC_OPEN="/VIC-20/GAME.ZIP" PC_END=12000 PC_SCRIPT="5000:key=1 5200:key= 6000:joy=left+fire 6500:joy=right 7000:joy=up+fire 7500:joy=down 8000:joy= 11800:snap=game" \
            run vic20-game "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L' 'psg .*[9BDF][0-9A-E]( |$)' 'back to the menu'
    else
        echo "vic20-game"; echo "  (left out: VIC20_BIOS and VIC20_GAME aren't both files)"
    fi
fi
if wanted vic20-paddles; then
    if [ -f "${VIC20_BIOS:-}" ] && [ -f "${VIC20_PADDLES:-}" ]; then
        card "MS-DOS FAT32:MBRSPUD:fat32" "$VIC20_BIOS=/BIOS/VIC20.ZIP" "$VIC20_PADDLES=/VIC-20/PADDLES.ZIP"
        # keypad 1 (F1) twice starts it; the game reads the pots: paddles (the note's P). Paddle 1
        # turned right on the stick, its fire, then the mouse and a pad's stick; paddle 2 on
        # controller 2. Then both fires and # (the stick by hand), and both again (paddles)
        # shellcheck disable=SC2086
        PC_CARD=$out/card-fat32.cdr PC_OPEN="/VIC-20/PADDLES.ZIP" PC_END=22000 PC_SCRIPT="12000:key=1 12200:key= 13000:key=1 13200:key= 14000:joy=right 14600:joy= 14700:snap=right 14800:joy=fire 14900:joy= 15000:mouse=-300,0,0 15100:snap=mouse 15200:mouse=0,0,1 15300:mouse=0,0,0 15400:pad= 15500:lstick=1800,0 15700:snap=stick 15800:lstick=0,0 16000:joy2=left 16500:joy2=fire 16600:joy2= 17500:joy=fire+fire2 17600:key=# 17700:key= 17800:joy= 18000:snap=stick-mode 19500:joy=fire+fire2 19600:key=# 19700:key= 19800:joy= 21800:snap=paddles" \
            run vic20-paddles "$kit/src" $vic20_build 'note "VIC20 [56][0-9]/s 0L.* P"' 'note "VIC20 [56][0-9]/s 0L[^P]*"$' 'back to the menu, its bottom line "VIC20 .* P"'
    else
        echo "vic20-paddles"; echo "  (left out: VIC20_BIOS and VIC20_PADDLES aren't both files)"
    fi
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status
