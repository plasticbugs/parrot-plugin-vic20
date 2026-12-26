#!/bin/sh
# Builds the Mac model (test/vic20/model.c) into build-mac/vic20model.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build-mac
cc -O2 -g -std=c11 -Wall -Wextra -Wno-missing-field-initializers -Isrc -Ilib -Isdk/firmware/revc/sdk \
    -Itools/mame-compare -DARC_ROMS_NO_CARD "$@" test/vic20/model.c src/vic20.c src/via6522.c src/vic6560.c \
    src/megacart.c src/vicload.c src/vicview.c lib/scalen/scalen.c lib/arcade/arcroms.c sdk/firmware/revc/sdk/swzip.c -o build-mac/vic20model 2>&1 | grep -v 'reducing alignment' || true
