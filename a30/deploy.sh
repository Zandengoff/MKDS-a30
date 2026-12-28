#!/bin/sh
# Deploy the packaged A30 build to a test device (A30PORTS layout).
# The ROM is not uploaded: copy your own rom.nds into the game folder on the device.
#
# Set A30_DEVICE (user@host) and optionally A30_PASSWORD (used by the askpass
# helper) before running. A30_SSHX may point to an external ssh command wrapper.
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
DEVICE=${A30_DEVICE:-}
SSHX=${A30_SSHX:-}
REMOTE_ROOT=/mnt/SDCARD/Roms/A30PORTS
NAME="Mario Kart DS"
ZIP="$HERE/dist/mkds-a30.zip"
REMOTE_ZIP="$REMOTE_ROOT/mkds-a30.zip"

if [ -z "$SSHX" ] && [ -z "$DEVICE" ]; then
    echo "[deploy] set A30_DEVICE=user@host (and A30_PASSWORD if using the askpass helper)" >&2
    exit 2
fi

run_remote() {
    if [ -n "$SSHX" ]; then
        python3 "$SSHX" "$1"
    else
        ssh -T -o StrictHostKeyChecking=no -o ConnectTimeout=15 "$DEVICE" "$1"
    fi
}

echo "[deploy] checking device"
run_remote "echo A30_OK; hostname; df -h /mnt/SDCARD 2>/dev/null | tail -1" || {
    echo "[deploy] device is not reachable; power it on and connect it to WiFi" >&2
    exit 2
}

[ -f "$ZIP" ] || "$HERE/package.sh"

echo "[deploy] uploading $(du -h "$ZIP" | cut -f1)"
if [ -n "$SSHX" ]; then
    run_remote "cat > '$REMOTE_ZIP'" < "$ZIP"
elif [ -n "${A30_PASSWORD:-}" ]; then
    DISPLAY=:0 SSH_ASKPASS="$HERE/tools/askpass.sh" SSH_ASKPASS_REQUIRE=force \
        setsid ssh -T -o StrictHostKeyChecking=no -o ConnectTimeout=15 \
        "$DEVICE" "cat > '$REMOTE_ZIP'" < "$ZIP"
else
    ssh -T -o StrictHostKeyChecking=no -o ConnectTimeout=15 \
        "$DEVICE" "cat > '$REMOTE_ZIP'" < "$ZIP"
fi
run_remote "wc -c '$REMOTE_ZIP'"

echo "[deploy] extracting on device"
run_remote "mkdir -p '$REMOTE_ROOT' && unzip -oq '$REMOTE_ZIP' -d '$REMOTE_ROOT' && rm -f '$REMOTE_ZIP' && chmod +x '$REMOTE_ROOT/$NAME.sh' '$REMOTE_ROOT/$NAME/mkds'; true" || true
run_remote "test -f '$REMOTE_ROOT/$NAME/mkds' && echo INSTALL_OK" | grep -q INSTALL_OK || {
    echo "[deploy] installed files are incomplete" >&2
    exit 1
}

echo "[deploy] installed:"
run_remote "ls -lh '$REMOTE_ROOT/$NAME.sh' '$REMOTE_ROOT/$NAME/mkds'"

echo "[deploy] launching through the spruce menu supervisor"
A30_DEVICE="$DEVICE" A30_SSHX="$SSHX" bash "$HERE/harness.sh" start "sh '$REMOTE_ROOT/$NAME.sh'"
sleep 8
A30_DEVICE="$DEVICE" A30_SSHX="$SSHX" bash "$HERE/harness.sh" status
A30_DEVICE="$DEVICE" A30_SSHX="$SSHX" bash "$HERE/harness.sh" log 60
