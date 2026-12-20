#!/system/bin/sh
# BYTE Engineering — Arena Breakout Global Root Auto-Offset Updater v1.0
# Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
#
# Usage (as root while inside Shooting Range or a Raid):
#   sh /data/local/tmp/update_ab_offsets.sh                          -> emits .hpp + .cpp + .ini + report into /sdcard/Download/ab_offsets_<ver>/
#   sh /data/local/tmp/update_ab_offsets.sh hpp                      -> emits ab_offsets.hpp only
#   sh /data/local/tmp/update_ab_offsets.sh cpp                      -> emits ab_offsets.cpp only
#   sh /data/local/tmp/update_ab_offsets.sh /sdcard/Download/my.hpp  -> auto-detects .hpp from filename!
#   sh /data/local/tmp/update_ab_offsets.sh /sdcard/Download/my.cpp  -> auto-detects .cpp from filename!

set -e

ARG1="${1:-both}"
DEV_NAME="${2:-diag_ipc0}"
PKG="${3:-com.proximabeta.mf.uamo}"
BIN="/data/local/tmp/ab_auto_update"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found or not executable."
    echo "Copy ab_auto_update from /sdcard/Download/ first:"
    echo "  cp /sdcard/Download/ab_auto_update /data/local/tmp/ && chmod 755 /data/local/tmp/ab_auto_update"
    exit 1
fi

if [ ! -e "/dev/$DEV_NAME" ]; then
    if [ -e "/dev/byte_kmem" ]; then
        DEV_NAME="byte_kmem"
    else
        echo "[ERROR] Kernel driver node (/dev/$DEV_NAME) not loaded. Load byte_mem.ko first."
        exit 1
    fi
fi

# Auto-detect installed Arena Breakout Global versionName & versionCode
VER_NAME="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionName=' | sed 's/.*versionName=//' | tr -d ' \r\n')"
VER_CODE="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionCode=' | sed 's/.*versionCode=//' | awk '{print $1}' | tr -d ' \r\n')"
[ -z "$VER_NAME" ] && VER_NAME="unknown"
[ -z "$VER_CODE" ] && VER_CODE="0"

SAFE_VER="$(echo "$VER_NAME" | tr -c 'A-Za-z0-9._-' '_')"
OUT_DIR="/sdcard/Download/ab_offsets_${SAFE_VER}"
mkdir -p "$OUT_DIR"

chown 0:0 "$BIN" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] Arena Breakout Global Auto-Offset Updater v1.0 (100% Read-Only)"
echo "[BYTE] Detected Package: $PKG | Version: $VER_NAME (code $VER_CODE)"
echo "[BYTE] Driver Node     : /dev/$DEV_NAME"

case "$ARG1" in
    hpp|header)
        OUT_HPP="${OUT_DIR}/ab_offsets.hpp"
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$OUT_HPP" --out-report "$REPORT"
        echo "[BYTE] Ready Header -> $OUT_HPP"
        ;;
    cpp|source)
        OUT_CPP="${OUT_DIR}/ab_offsets.cpp"
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "$OUT_CPP" --out-report "$REPORT"
        echo "[BYTE] Ready Source -> $OUT_CPP"
        ;;
    both|all)
        OUT_HPP="${OUT_DIR}/ab_offsets.hpp"
        OUT_CPP="${OUT_DIR}/ab_offsets.cpp"
        OUT_INI="${OUT_DIR}/ab_offsets.ini"
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$OUT_HPP" --out-cpp "$OUT_CPP" --out-ini "$OUT_INI" --out-report "$REPORT"
        cp "$OUT_INI" /data/local/tmp/ab_offsets.ini 2>/dev/null || true
        echo "[BYTE] Ready Bundle -> $OUT_DIR/"
        echo "       - ab_offsets.hpp  (drop straight into overlay/ab_offsets.hpp)"
        echo "       - ab_offsets.cpp  (for separate-TU .cpp builds)"
        echo "       - ab_offsets.ini  (also copied to /data/local/tmp/ab_offsets.ini)"
        echo "       - ab_update_report.txt"
        ;;
    *.hpp|*.h|*.hh)
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected HEADER mode -> $ARG1"
        ;;
    *.cpp|*.cc|*.cxx)
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected CPP mode -> $ARG1"
        ;;
    *.ini)
        REPORT="${OUT_DIR}/ab_update_report.txt"
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-ini "$ARG1" --out-report "$REPORT"
        echo "[BYTE] Auto-detected INI mode -> $ARG1"
        ;;
    *)
        echo "[ERROR] Unrecognized output mode/file: $ARG1"
        echo "Use: hpp | cpp | both | /path/to/file.hpp | /path/to/file.cpp | /path/to/file.ini"
        exit 1
        ;;
esac
