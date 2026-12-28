#!/bin/sh
# MKDS (native port) - Miyoo A30 spruceOS launcher, A30PORTS layout.
# Put this script and the "Mario Kart DS" folder in /mnt/SDCARD/Roms/A30PORTS/.
# The player's own Mario Kart DS (Europe, AMCP) dump goes in the folder as rom.nds.
GAME_DIR="$(CDPATH= cd -- "$(dirname "$0")" && pwd)/Mario Kart DS"
cd "$GAME_DIR" || exit 1
export HOME="$GAME_DIR"
export LD_LIBRARY_PATH="/usr/miyoo/lib:/usr/miyoo/lib/sdl2:/usr/lib:$GAME_DIR/lib:$LD_LIBRARY_PATH"
export SDL_VIDEODRIVER=mali
export SDL_AUDIODRIVER=alsa
# spruceOS menu artwork: the title screen logo, published as Imgs/<game folder>.png (the same convention
# the Paper Mario A30 port uses). Only copied when missing, so it survives a reinstall of the game files.
ICON_DIR="$(dirname "$GAME_DIR")/Imgs"
if [ ! -f "$ICON_DIR/Mario Kart DS.png" ] && [ -f "$GAME_DIR/menu.png" ]; then
    mkdir -p "$ICON_DIR"
    cp "$GAME_DIR/menu.png" "$ICON_DIR/Mario Kart DS.png"
fi
# The A30 stick daemon: d-pad mode while the game runs.
killall -q -USR2 joystickinput 2>/dev/null
[ -f log.1.txt ] && mv -f log.1.txt log.2.txt
[ -f log.txt ] && mv -f log.txt log.1.txt
./mkds "$@" > log.txt 2>&1
ret=$?
killall -q -USR1 joystickinput 2>/dev/null
exit $ret
