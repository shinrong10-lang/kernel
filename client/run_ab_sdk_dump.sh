#!/system/bin/sh
# BYTE Engineering — Arena Breakout Global Read-Only UE4 Reflection Dumper Runner v1.2
DEV_NAME="${1:-diag_ipc0}"
BIN="/data/local/tmp/ab_sdk_dump"
OUT="/data/local/tmp/ab_sdk_dump.txt"
SD_OUT="/sdcard/Download/ab_sdk_dump.txt"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found. Copy from /sdcard/Download/ab_sdk_dump and chmod 755."
    exit 1
fi
if [ ! -e "/dev/$DEV_NAME" ]; then
    [ -e "/dev/byte_kmem" ] && DEV_NAME="byte_kmem" || { echo "[ERROR] Kernel driver node missing."; exit 1; }
fi

chown 0:0 "$BIN" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] Running 100% Read-Only Arena Breakout UE4 SDK Dumper via /dev/$DEV_NAME..."
"$BIN" --dev "/dev/$DEV_NAME" --out "$OUT"
RC=$?
if [ -f "$OUT" ]; then
    cp "$OUT" "$SD_OUT" 2>/dev/null || true
    echo "[BYTE] Saved copy to: $SD_OUT"
fi
exit $RC
