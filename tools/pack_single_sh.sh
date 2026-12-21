#!/usr/bin/env bash
# BYTE Engineering — Unified Single-File Self-Extracting .sh Packer v1.3
# Packs byte_mem.ko + AB overlay/updater + CODM overlay/updater into ONE interactive byte_suite.sh!
#
# Usage:
#   bash tools/pack_single_sh.sh <payload_dir> <output_sh_path>
set -euo pipefail

PAYLOAD_DIR="${1:?Usage: pack_single_sh.sh <payload_dir> <output_sh>}"
OUT_SH="${2:?Usage: pack_single_sh.sh <payload_dir> <output_sh>}"

if [ ! -d "$PAYLOAD_DIR" ]; then
    echo "[ERROR] Payload directory not found: $PAYLOAD_DIR" >&2
    exit 1
fi

TMP_TGZ="$(mktemp)"
trap 'rm -f "$TMP_TGZ"' EXIT

# Pack all payload binaries cleanly at archive root
(cd "$PAYLOAD_DIR" && tar --owner=0 --group=0 --numeric-owner -czf "$TMP_TGZ" *)

mkdir -p "$(dirname "$OUT_SH")"

cat > "$OUT_SH" <<'BYTE_RUNNER_EOF'
#!/system/bin/sh
# =========================================================================
# BYTE Engineering — Unified Single-File Interactive Suite (AB v3.14 + CODM v1.1) v1.1
# Self-extracting runner: unpacks into a private temp dir, runs your choice,
# and removes unpacked binaries from disk immediately after load.
#
# Usage:
#   sh byte_suite.sh                  -> Interactive menu (choose game/mode)
#   sh byte_suite.sh 1 | ab           -> Arena Breakout Global Overlay (v3.13)
#   sh byte_suite.sh 2 | ab-update    -> Arena Breakout Global Offset Updater
#   sh byte_suite.sh 3 | codm         -> CODM Overlay (Stage 2.14)
#   sh byte_suite.sh 4 | codm-update  -> CODM Auto-Offset Updater (v1.0)
#   sh byte_suite.sh 5 | stop         -> Stop running overlay & clean temp
# =========================================================================

ACTION="${1:-}"
DEV_NAME="${2:-diag_ipc0}"
TMP_ROOT="/data/local/tmp"
STAGE_DIR=""
SCRIPT_PATH="$0"

cleanup_stage() {
    if [ -n "$STAGE_DIR" ] && [ -d "$STAGE_DIR" ]; then
        rm -rf "$STAGE_DIR" 2>/dev/null || true
    fi
}
trap cleanup_stage EXIT INT TERM

# Resolve real script path if invoked via sh from PATH or relative path
if [ ! -f "$SCRIPT_PATH" ] && [ -f "./$SCRIPT_PATH" ]; then
    SCRIPT_PATH="./$SCRIPT_PATH"
fi

ensure_root() {
    if [ "$(id -u 2>/dev/null || echo 1)" != "0" ]; then
        echo "[ERROR] Root required. Run inside a root (#) shell: su -c 'sh $SCRIPT_PATH'"
        exit 1
    fi
}

extract_payload() {
    if [ -n "$STAGE_DIR" ] && [ -d "$STAGE_DIR" ]; then
        return 0
    fi
    if [ ! -f "$SCRIPT_PATH" ]; then
        echo "[ERROR] Cannot locate self script ($SCRIPT_PATH) to extract payload."
        exit 1
    fi
    RAND_TAG="$$_$(date +%s 2>/dev/null || echo 0)"
    STAGE_DIR="${TMP_ROOT}/.rt_${RAND_TAG}"
    mkdir -p "$STAGE_DIR"
    chmod 700 "$STAGE_DIR" 2>/dev/null || true

    if ! sed '1,/^__BYTE_PAYLOAD__$/d' "$SCRIPT_PATH" | base64 -d | gzip -dc | tar -xof - -C "$STAGE_DIR"; then
        echo "[ERROR] Failed to unpack embedded payload (corrupted file or missing base64/gzip/tar)."
        cleanup_stage
        exit 1
    fi
    return 0
}

apply_sepolicy() {
    if command -v ksud >/dev/null 2>&1; then
        ksud sepolicy patch "allow su device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
        ksud sepolicy patch "allow su uhid_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
        ksud sepolicy patch "allow su input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    elif command -v magiskpolicy >/dev/null 2>&1; then
        magiskpolicy --live "allow magisk device chr_file { open read write ioctl getattr }" \
                            "allow magisk input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    fi
}

ensure_driver() {
    if [ -e "/dev/${DEV_NAME}" ]; then
        setenforce 1 >/dev/null 2>&1 || true
        return 0
    fi
    if [ -e "/dev/byte_kmem" ] && [ "$DEV_NAME" = "diag_ipc0" ]; then
        DEV_NAME="byte_kmem"
        setenforce 1 >/dev/null 2>&1 || true
        return 0
    fi

    if [ ! -f "${STAGE_DIR}/byte_mem.ko" ]; then
        echo "[ERROR] /dev/${DEV_NAME} not loaded and byte_mem.ko not in bundle."
        exit 1
    fi

    WAS_ENF="$(getenforce 2>/dev/null || echo Enforcing)"
    [ "$WAS_ENF" = "Enforcing" ] && setenforce 0 2>/dev/null || true
    echo "[*] Loading kernel driver (/dev/${DEV_NAME})..."
    insmod "${STAGE_DIR}/byte_mem.ko" "dev_name=${DEV_NAME}"
    setenforce 1 >/dev/null 2>&1 || true
    rm -f "${STAGE_DIR}/byte_mem.ko" 2>/dev/null || true
    dmesg -c >/dev/null 2>&1 || true

    if [ ! -e "/dev/${DEV_NAME}" ]; then
        echo "[ERROR] Driver loaded but /dev/${DEV_NAME} did not appear."
        exit 1
    fi
}

stop_overlays() {
    pkill -f ByteOverlayHost 2>/dev/null || true
    pkill -f system_helper 2>/dev/null || true
    wm size reset >/dev/null 2>&1 || true
    rm -rf "${TMP_ROOT}"/.rt_* "${TMP_ROOT}/.sys_bg_tmp.png" 2>/dev/null || true
    setenforce 1 >/dev/null 2>&1 || true
    echo "[OK] Stopped running overlay and cleaned temp staging files."
}

launch_overlay() {
    LIB_FILE="$1"
    LABEL="$2"

    ensure_root
    extract_payload
    apply_sepolicy
    ensure_driver

    LIB_PATH="${STAGE_DIR}/${LIB_FILE}"
    DEX_PATH="${STAGE_DIR}/byte_overlay.dex"

    if [ ! -f "$LIB_PATH" ]; then
        FOUND_EXT=""
        for cand in "${TMP_ROOT}/${LIB_FILE}" "/sdcard/Download/${LIB_FILE}" "/sdcard/Download/out_stage2/${LIB_FILE}"; do
            if [ -f "$cand" ]; then
                FOUND_EXT="$cand"
                break
            fi
        done
        if [ -n "$FOUND_EXT" ]; then
            echo "[*] Using external ${LIB_FILE} from ${FOUND_EXT}"
            cp -f "$FOUND_EXT" "$LIB_PATH"
        else
            echo "[ERROR] ${LIB_FILE} is not packed in this bundle and not found in /data/local/tmp/ or /sdcard/Download/."
            echo "        Fix Option A: Put your overlay/byte_overlay.cpp in the repo's overlay/ folder and re-run GitHub Actions."
            echo "        Fix Option B: Copy your existing libbyte_overlay.so into /sdcard/Download/ or /data/local/tmp/ and re-run option 3."
            exit 1
        fi
    fi
    if [ ! -f "$DEX_PATH" ]; then
        echo "[ERROR] byte_overlay.dex missing from bundle."
        exit 1
    fi

    # Install byte_skills.ini if packed for CODM and not already present
    if [ "$LIB_FILE" = "libbyte_overlay.so" ] && [ ! -f "${TMP_ROOT}/byte_skills.ini" ]; then
        if [ -f "${STAGE_DIR}/byte_skills.ini" ]; then
            cp -f "${STAGE_DIR}/byte_skills.ini" "${TMP_ROOT}/byte_skills.ini" 2>/dev/null || true
        elif [ -f "/sdcard/Download/byte_skills.ini" ]; then
            cp -f "/sdcard/Download/byte_skills.ini" "${TMP_ROOT}/byte_skills.ini" 2>/dev/null || true
        fi
    fi

    pkill -f ByteOverlayHost 2>/dev/null || true
    pkill -f system_helper 2>/dev/null || true

    chown 0:0 "$LIB_PATH" "$DEX_PATH" 2>/dev/null || true
    chmod 755 "$LIB_PATH" 2>/dev/null || true
    chmod 444 "$DEX_PATH" 2>/dev/null || true
    chcon u:object_r:system_file:s0 "$LIB_PATH" 2>/dev/null || true
    chcon u:object_r:shell_data_file:s0 "$DEX_PATH" 2>/dev/null || true

    APP_PROC="app_process64"
    command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

    echo "[*] SELinux: $(getenforce 2>/dev/null || echo unknown) | Driver: /dev/${DEV_NAME}"
    echo "[*] Launching ${LABEL}..."

    CLASSPATH="$DEX_PATH" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper ByteOverlayHost "/dev/${DEV_NAME}" "$LIB_PATH" >/dev/null 2>&1 &
    HOST_PID=$!

    # Wait briefly for ART + dlopen() to map .dex and .so into RAM, then wipe staging dir from disk!
    sleep 2
    if kill -0 "$HOST_PID" 2>/dev/null; then
        cleanup_stage
        echo "[OK] ${LABEL} running in RAM (PID=${HOST_PID}). Staging files wiped from disk."
        echo "     To stop later: sh $SCRIPT_PATH stop"
    else
        echo "[ERROR] ${LABEL} exited immediately. Re-running foreground to show stderr:"
        CLASSPATH="$DEX_PATH" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper ByteOverlayHost "/dev/${DEV_NAME}" "$LIB_PATH"
    fi
}

run_ab_updater() {
    ensure_root
    extract_payload
    apply_sepolicy
    ensure_driver

    BIN="${STAGE_DIR}/ab_auto_update"
    if [ ! -f "$BIN" ]; then
        echo "[ERROR] ab_auto_update not packed in this bundle."
        exit 1
    fi
    chown 0:0 "$BIN" 2>/dev/null || true
    chmod 755 "$BIN" 2>/dev/null || true

    PKG="com.proximabeta.mf.uamo"
    VER_NAME="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionName=' | sed 's/.*versionName=//' | tr -d ' \r\n')"
    VER_CODE="$(dumpsys package "$PKG" 2>/dev/null | grep -m 1 'versionCode=' | sed 's/.*versionCode=//' | awk '{print $1}' | tr -d ' \r\n')"
    [ -z "$VER_NAME" ] && VER_NAME="unknown"
    [ -z "$VER_CODE" ] && VER_CODE="0"

    SAFE_VER="$(printf '%s' "$VER_NAME" | tr -c 'A-Za-z0-9._-' '_')"
    OUT_DIR="/sdcard/Download/ab_offsets_${SAFE_VER}"
    mkdir -p "$OUT_DIR"

    echo "[*] Running Arena Breakout Auto-Offset Updater (ver=${VER_NAME})..."
    "$BIN" --dev "/dev/${DEV_NAME}" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
           --out-hpp "${OUT_DIR}/ab_offsets.hpp" \
           --out-cpp "${OUT_DIR}/ab_offsets.cpp" \
           --out-ini "${OUT_DIR}/ab_offsets.ini" \
           --out-report "${OUT_DIR}/ab_update_report.txt"
    if [ -s "${OUT_DIR}/ab_offsets.ini" ] && grep -q "kRvaGWorld=0x" "${OUT_DIR}/ab_offsets.ini" 2>/dev/null; then
        [ -f "${TMP_ROOT}/ab_offsets.ini" ] && cp -f "${TMP_ROOT}/ab_offsets.ini" "${TMP_ROOT}/ab_offsets.ini.bak" 2>/dev/null || true
        cp -f "${OUT_DIR}/ab_offsets.ini" "${TMP_ROOT}/ab_offsets.ini" 2>/dev/null || true
        echo "[OK] Saved -> ${OUT_DIR}/ (+ installed ${TMP_ROOT}/ab_offsets.ini, backup .bak)"
    else
        echo "[WARN] Saved -> ${OUT_DIR}/ (skipped overwriting ${TMP_ROOT}/ab_offsets.ini — verify inside Shooting Range/Raid)"
    fi
}

run_codm_updater() {
    ensure_root
    extract_payload
    apply_sepolicy
    ensure_driver

    BIN="${STAGE_DIR}/codm_auto_update"
    if [ ! -f "$BIN" ]; then
        echo "[ERROR] codm_auto_update not packed in this bundle."
        exit 1
    fi
    chown 0:0 "$BIN" 2>/dev/null || true
    chmod 755 "$BIN" 2>/dev/null || true

    DETECT_PKG="com.garena.game.codm"
    for cand in com.garena.game.codm com.activision.callofduty.shooter com.vng.codmvn com.tencent.tmgp.cod; do
        if pidof "$cand" >/dev/null 2>&1; then
            DETECT_PKG="$cand"
            break
        fi
    done

    VER_NAME="$(dumpsys package "$DETECT_PKG" 2>/dev/null | grep -m 1 'versionName=' | sed 's/.*versionName=//' | tr -d ' \r\n')"
    VER_CODE="$(dumpsys package "$DETECT_PKG" 2>/dev/null | grep -m 1 'versionCode=' | sed 's/.*versionCode=//' | awk '{print $1}' | tr -d ' \r\n')"
    [ -z "$VER_NAME" ] && VER_NAME="unknown"
    [ -z "$VER_CODE" ] && VER_CODE="0"

    SAFE_VER="$(printf '%s' "$VER_NAME" | tr -c 'A-Za-z0-9._-' '_')"
    OUT_DIR="/sdcard/Download/codm_offsets_${SAFE_VER}"
    mkdir -p "$OUT_DIR"

    echo "[*] Running CODM Auto-Offset Updater (pkg=${DETECT_PKG}, ver=${VER_NAME})..."
    "$BIN" --dev "/dev/${DEV_NAME}" --pkg auto --ver "$VER_NAME" --vcode "$VER_CODE" \
           --out-hpp "${OUT_DIR}/codm_offsets.hpp" \
           --out-cpp "${OUT_DIR}/codm_offsets.cpp" \
           --out-ini "${OUT_DIR}/codm_offsets.ini" \
           --out-report "${OUT_DIR}/codm_update_report.txt"
    if grep -q "CoreVerified=1" "${OUT_DIR}/codm_offsets.ini" 2>/dev/null; then
        [ -f "${TMP_ROOT}/codm_offsets.ini" ] && cp -f "${TMP_ROOT}/codm_offsets.ini" "${TMP_ROOT}/codm_offsets.ini.bak" 2>/dev/null || true
        cp -f "${OUT_DIR}/codm_offsets.ini" "${TMP_ROOT}/codm_offsets.ini" 2>/dev/null || true
        echo "[OK] Saved -> ${OUT_DIR}/ (+ installed ${TMP_ROOT}/codm_offsets.ini, backup .bak)"
    else
        echo "[WARN] Core offsets not live-verified (enter Practice Range/Match). Saved -> ${OUT_DIR}/ WITHOUT overwriting ${TMP_ROOT}/codm_offsets.ini"
    fi
}

show_menu() {
    DRV_STAT="NOT LOADED"
    [ -e "/dev/${DEV_NAME}" ] && DRV_STAT="READY (/dev/${DEV_NAME})"
    [ -e "/dev/byte_kmem" ] && [ "$DRV_STAT" = "NOT LOADED" ] && DRV_STAT="READY (/dev/byte_kmem)"

    echo "================================================="
    echo "  BYTE Suite — Single-File Launcher (AB + CODM)"
    echo "================================================="
    echo "  Driver  : ${DRV_STAT}"
    echo "  SELinux : $(getenforce 2>/dev/null || echo unknown)"
    echo "-------------------------------------------------"
    echo "  [1] Arena Breakout (Global) — Launch Overlay (v3.14 — All-OFF Boot)"
    echo "  [2] Arena Breakout (Global) — Auto-Update Offsets"
    echo "  [3] Call of Duty: Mobile    — Launch Overlay (Stage 3.5 — ESP + HB + Aim Assist)"
    echo "  [4] Call of Duty: Mobile    — Auto-Update Offsets"
    echo "  [5] Stop Running Overlay & Clean Temp Files"
    echo "  [0] Exit"
    echo "-------------------------------------------------"
    printf "Select option [0-5]: "
}

dispatch_choice() {
    case "$1" in
        1|ab|ab-overlay)
            launch_overlay "libab_overlay.so" "Arena Breakout v3.14 Overlay"
            ;;
        2|ab-update|ab-offsets)
            run_ab_updater
            ;;
        3|codm|codm-overlay)
            launch_overlay "libbyte_overlay.so" "CODM Stage 3.5 Overlay"
            ;;
        4|codm-update|codm-offsets)
            run_codm_updater
            ;;
        5|stop|clean)
            ensure_root
            stop_overlays
            ;;
        0|q|quit|exit)
            echo "[*] Bye."
            exit 0
            ;;
        *)
            echo "[ERROR] Invalid choice: '$1'"
            exit 1
            ;;
    esac
}

if [ -n "$ACTION" ]; then
    dispatch_choice "$ACTION"
else
    show_menu
    read -r CHOICE || exit 0
    dispatch_choice "$CHOICE"
fi

exit 0
__BYTE_PAYLOAD__
BYTE_RUNNER_EOF

base64 "$TMP_TGZ" >> "$OUT_SH"
chmod 755 "$OUT_SH"

# Verify shell syntax of the generated single-file script (header before payload)
awk '/^__BYTE_PAYLOAD__$/{exit} {print}' "$OUT_SH" | sh -n
echo "[OK] Packed self-extracting bundle -> $OUT_SH ($(wc -c < "$OUT_SH") bytes)"
