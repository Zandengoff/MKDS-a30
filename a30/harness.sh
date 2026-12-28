#!/bin/bash
# A30 menu-aware test harness for the MKDS port.
# Usage: A30_DEVICE=user@host harness.sh status|start [CMD]|stop|log [N]|poke
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SSHX="${A30_SSHX:-}"
DEVICE="${A30_DEVICE:-}"
GAME_CMD="${A30_GAME_CMD:-sh '/mnt/SDCARD/Roms/A30PORTS/Mario Kart DS.sh'}"
PBDIR="/mnt/SDCARD/Roms/A30PORTS/Mario Kart DS"

if [ -z "$SSHX" ] && [ -z "$DEVICE" ]; then
  echo "set A30_DEVICE=user@host (or A30_SSHX to an ssh helper)" >&2
  exit 2
fi

run() {
  if [ -n "$SSHX" ]; then
    python3 "$SSHX" "$1"
  else
    ssh -T -o StrictHostKeyChecking=no -o ConnectTimeout=15 "$DEVICE" "$1"
  fi
}
runq() { local out; out="$(run "$1" 2>/dev/null)"; cleanids "$out"; }
cleanids() { printf '%s' "$1" | tr -d '\r' | tr '\n\t' '  ' | sed -e 's/[[:space:]]\{1,\}/ /g' -e 's/^ //' -e 's/ $//'; }
pidof_menu()  { runq "pidof MainUI 2>/dev/null"; }
pidof_game()  { runq "pidof mkds 2>/dev/null"; }
menu_up() { [ -n "$(pidof_menu)" ]; }
game_up() { [ -n "$(pidof_game)" ]; }
now() { date +%s; }
wait_for() { local deadline=$(( $(now) + $1 )); while [ "$(now)" -lt "$deadline" ]; do "$2" && { echo "    -> condition met"; return 0; }; sleep 2; done; echo "    (timeout: $3)" >&2; return 1; }
kill_menu() { local m; m="$(pidof_menu)"; [ -n "$m" ] && runq "kill $m" && echo "    killed menu: $m"; }
kill_game() {
  local g; g="$(pidof_game)"; [ -z "$g" ] && return 0
  runq "kill $g" >/dev/null 2>&1
  sleep 2
  local h; h="$(pidof_game)"
  [ -n "$h" ] && runq "kill -9 $h" >/dev/null 2>&1
  echo "    killed game: $g"
}
cmd_status() {
  echo "== A30 test state =="
  echo "menu (MainUI) : [ $(pidof_menu) ]"
  echo "game (mkds)   : [ $(pidof_game) ]"
}
set_bright() {
  local b
  b=$(runq 'B=/sys/devices/virtual/disp/disp/attr/lcdbl; [ -w "$B" ] && echo 255 > "$B"; cat "$B" 2>/dev/null')
  echo "[bright] backlight: ${b:-unknown}"
}
cmd_start() {
  local cmd="${1:-$GAME_CMD}"
  set_bright
  echo "[start] staging: $cmd"
  runq "printf '%s\n' \"$cmd\" > /tmp/cmd_to_run.sh"
  kill_menu
  wait_for 60 game_up "game did not start" || true
}
cmd_stop() { echo "[stop] killing mkds"; kill_game; wait_for 30 menu_up "menu did not return" || true; }
cmd_log() { local n="${1:-80}"; run "tail -n $n '$PBDIR/log.txt' 2>/dev/null"; }
cmd_poke() { echo "[poke] closing menu"; set_bright; kill_menu; wait_for 15 menu_up "menu did not relaunch" || true; }
case "${1:-status}" in
  status) cmd_status ;;
  start) shift; cmd_start "$@" ;;
  stop) cmd_stop ;;
  log) shift; cmd_log "$@" ;;
  poke) cmd_poke ;;
  *) echo "usage: $0 status|start [CMD]|stop|log [N]|poke" >&2; exit 2 ;;
esac
