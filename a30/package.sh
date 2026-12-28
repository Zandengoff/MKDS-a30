#!/bin/sh
# Package the A30 build in the A30PORTS layout. The ROM is NOT included:
# the player puts their own Europe (AMCP) dump in the game folder as rom.nds.
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
OUT="$HERE/dist"
NAME="Mario Kart DS"
rm -rf "$OUT"
mkdir -p "$OUT/stage/$NAME/saves"
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/src" -w /src a30-toolchain:latest \
    arm-linux-gnueabihf-strip -o "a30/dist/stage/$NAME/mkds" "mkds-a30"
cp "$HERE/launcher/Mario Kart DS.sh" "$OUT/stage/"
cp "$HERE/launcher/menu.png" "$OUT/stage/$NAME/menu.png"
cp "$HERE/README-a30.md" "$OUT/stage/$NAME/README.md" 2>/dev/null || true
(cd "$OUT/stage" && zip -9 -r -q "$OUT/mkds-a30.zip" "Mario Kart DS.sh" "$NAME")
(cd "$OUT" && sha256sum mkds-a30.zip > mkds-a30.zip.sha256)
ls -lh "$OUT/mkds-a30.zip"
