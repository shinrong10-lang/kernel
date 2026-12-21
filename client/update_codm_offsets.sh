#!/system/bin/sh
# BYTE Engineering — CODM Root Auto-Offset Updater v1.1 (100% Read-Only, Safe INI Install)
#
# Usage (run as root while inside Practice Range or a Match):
#   sh /data/local/tmp/update_codm_offsets.sh                     -> emits .hpp + .cpp + .ini + report
#   sh /data/local/tmp/update_codm_offsets.sh hpp                 -> emits codm_offsets.hpp only
#   sh /data/local/tmp/update_codm_offsets.sh cpp                 -> emits codm_offsets.cpp only
#   sh /data/local/tmp/update_codm_offsets.sh both diag_ipc0 auto -> auto-detect Garena/Global/VNG/CN

set -e

ARG1="${1:-both}"
DEV_NAME="${2:-diag_ipc0}"
PKG="${3:-auto}"
BIN="/data/local/tmp/codm_auto_update"

if [ ! -x "$BIN" ]; then
    echo "[ERROR] $BIN not found or not executable."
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

DETECT_PKG="$PKG"
if [ "$DETECT_PKG" = "auto" ]; then
    for cand in com.garena.game.codm com.activision.callofduty.shooter com.vng.codmvn com.tencent.tmgp.cod; do
        if pidof "$cand" >/dev/null 2>&1; then
            DETECT_PKG="$cand"
            break
        fi
    done
    [ "$DETECT_PKG" = "auto" ] && DETECT_PKG="com.garena.game.codm"
fi

VER_NAME="$(dumpsys package "$DETECT_PKG" 2>/dev/null | grep -m 1 'versionName=' | sed 's/.*versionName=//' | tr -d ' \r\n')"
VER_CODE="$(dumpsys package "$DETECT_PKG" 2>/dev/null | grep -m 1 'versionCode=' | sed 's/.*versionCode=//' | awk '{print $1}' | tr -d ' \r\n')"
[ -z "$VER_NAME" ] && VER_NAME="unknown"
[ -z "$VER_CODE" ] && VER_CODE="0"

SAFE_VER="$(printf '%s' "$VER_NAME" | tr -c 'A-Za-z0-9._-' '_')"
OUT_DIR="/sdcard/Download/codm_offsets_${SAFE_VER}"
mkdir -p "$OUT_DIR"

chown 0:0 "$BIN" 2>/dev/null || true
chmod 755 "$BIN" 2>/dev/null || true

echo "[BYTE] CODM Auto-Offset Updater v2.0 (100% Read-Only, Page-Safe Batched)"
echo "[BYTE] Detected Package: $DETECT_PKG | Version: $VER_NAME (code $VER_CODE)"
echo "[BYTE] Driver Node     : /dev/$DEV_NAME"

install_ini_safe() {
    SRC_INI="$1"
    DST_INI="/data/local/tmp/codm_offsets.ini"
    if grep -q "CoreVerified=1" "$SRC_INI" 2>/dev/null; then
        [ -f "$DST_INI" ] && cp -f "$DST_INI" "${DST_INI}.bak" 2>/dev/null || true
        cp -f "$SRC_INI" "$DST_INI" 2>/dev/null || true
        echo "[BYTE] Installed verified INI -> $DST_INI (backup: ${DST_INI}.bak)"
    else
        echo "[WARN] Core offsets (MatchGame/MainCamera) NOT live-verified (are you in Lobby?)."
        echo "       Saved output to $SRC_INI WITHOUT overwriting $DST_INI."
        echo "       Enter Practice Range or a Match and re-run to auto-install."
    fi
}

case "$ARG1" in
    hpp|header)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "${OUT_DIR}/codm_offsets.hpp" --out-report "${OUT_DIR}/codm_update_report.txt"
        ;;
    cpp|source)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "${OUT_DIR}/codm_offsets.cpp" --out-report "${OUT_DIR}/codm_update_report.txt"
        ;;
    both|all)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "${OUT_DIR}/codm_offsets.hpp" --out-cpp "${OUT_DIR}/codm_offsets.cpp" \
               --out-ini "${OUT_DIR}/codm_offsets.ini" --out-report "${OUT_DIR}/codm_update_report.txt"
        install_ini_safe "${OUT_DIR}/codm_offsets.ini"
        echo "[BYTE] Ready Bundle -> $OUT_DIR/"
        ;;
    *.hpp|*.h|*.hh)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-hpp "$ARG1" --out-report "${OUT_DIR}/codm_update_report.txt"
        ;;
    *.cpp|*.cc|*.cxx)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-cpp "$ARG1" --out-report "${OUT_DIR}/codm_update_report.txt"
        ;;
    *.ini)
        "$BIN" --dev "/dev/$DEV_NAME" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
               --out-ini "$ARG1" --out-report "${OUT_DIR}/codm_update_report.txt"
        ;;
    *)
        echo "[ERROR] Unrecognized output mode/file: $ARG1"
        exit 1
        ;;
esac
