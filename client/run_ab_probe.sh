#!/system/bin/sh
# BYTE Engineering — Arena Breakout Global Read-Only Recon Runner v1.1
# Usage: sh /data/local/tmp/run_ab_probe.sh [diag_ipc0] [com.proximabeta.mf.uamo]

DEV_NAME="${1:-diag_ipc0}"
PKG="${2:-com.proximabeta.mf.uamo}"
BIN="/data/local/tmp/ab_probe"
OUT="/data/local/tmp/ab_probe.txt"
SD_OUT="/sdcard/Download/ab_probe.txt"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found or not executable."
    echo "Copy ab_probe from /sdcard/Download/ first:"
    echo "  cp /sdcard/Download/ab_probe /data/local/tmp/ && chmod 755 /data/local/tmp/ab_probe"
    exit 1
fi

if [ ! -e "/dev/$DEV_NAME" ]; then
    echo "[WARN] /dev/$DEV_NAME not found; trying /dev/byte_kmem..."
    if [ -e "/dev/byte_kmem" ]; then
        DEV_NAME="byte_kmem"
    else
        echo "[ERROR] Kernel driver node not loaded. Load byte_mem.ko first."
        exit 1
    fi
fi

chown 0:0 "$BIN" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] Running strictly Read-Only Arena Breakout probe v1.1 via /dev/$DEV_NAME..."
"$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --out "$OUT"
RC=$?

if [ -f "$OUT" ]; then
    cp "$OUT" "$SD_OUT" 2>/dev/null || true
    echo ""
    echo "[BYTE] Copy also saved to: $SD_OUT"
fi
exit $RC
