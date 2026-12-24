#!/usr/bin/env bash
set -euo pipefail

# BYTE MLBB — Single-File Standalone Packer (Stage 1.4: .so + .dex + byte_mem.ko)
# Usage:
#   bash scripts/pack_mlbb_helper.sh <libdc_mlbb.so> <dc_host.dex> <byte_mem.ko> [out_mlbb_helper.sh]

if [[ $# -lt 3 ]]; then
    echo "Usage: $0 <libdc_mlbb.so> <dc_host.dex> <byte_mem.ko> [out_mlbb_helper.sh]" >&2
    exit 1
fi

SO_PATH="$1"
DEX_PATH="$2"
KO_PATH="$3"
OUT_PATH="${4:-dist/mlbb_helper.sh}"

for req in "$SO_PATH" "$DEX_PATH" "$KO_PATH"; do
    [[ -s "$req" ]] || { echo "ERROR: missing or empty $req" >&2; exit 1; }
done

STAGE_PACK="$(mktemp -d)"
TMP_TGZ="$(mktemp)"
trap 'rm -rf "$STAGE_PACK" "$TMP_TGZ"' EXIT

cp -f "$SO_PATH"  "$STAGE_PACK/.sys_mlbb.so"
cp -f "$DEX_PATH" "$STAGE_PACK/.sys_mlbb.dex"
cp -f "$KO_PATH"  "$STAGE_PACK/byte_mem.ko"

(cd "$STAGE_PACK" && tar --owner=0 --group=0 --numeric-owner -czf "$TMP_TGZ" .)

mkdir -p "$(dirname "$OUT_PATH")"

cat > "$OUT_PATH" <<'__MLBB_RUNNER_EOF__'
#!/system/bin/sh
# ==============================================================================
# BYTE MLBB — Standalone Single-File External Kernel Launcher (Stage 1.4)
# Self-extracting: bundles byte_mem.ko (GKI 6.1 v4.2) + .sys_mlbb.so + .sys_mlbb.dex
# Zero game hooks · Zero MLBB memory writes · Auto-wipes staged files after load
#
# Usage:
#   sh mlbb_helper.sh      -> Interactive menu
#   sh mlbb_helper.sh 1    -> Load driver (if needed) & launch MLBB overlay
#   sh mlbb_helper.sh 2    -> View / clean /data/local/tmp/.dc_m_diag.txt
#   sh mlbb_helper.sh 3    -> Stop running overlay & clean temp files
# ==============================================================================
set -u

TMP_ROOT="/data/local/tmp"
SCRIPT_PATH="$0"
STAGE_DIR=""
PID_FILE="${TMP_ROOT}/.mlbb_host.pid"
BOOT_STAMP="${TMP_ROOT}/.dc_b"
DIAG_FILE="${TMP_ROOT}/.dc_m_diag.txt"
PREFS_FILE="${TMP_ROOT}/.dc_m_prefs.dat"
HOST_CLASS="DisplayCompositorHost"

if [ ! -f "$SCRIPT_PATH" ] && [ -f "./$SCRIPT_PATH" ]; then
    SCRIPT_PATH="./$SCRIPT_PATH"
fi

cleanup_stage() {
    if [ -n "$STAGE_DIR" ] && [ -d "$STAGE_DIR" ]; then
        rm -rf "$STAGE_DIR" 2>/dev/null || true
    fi
}
trap cleanup_stage EXIT INT TERM

require_root() {
    if [ "$(id -u 2>/dev/null || echo 1)" != "0" ]; then
        echo "[!] Root required. Run with: su -c \"sh $SCRIPT_PATH\""
        exit 1
    fi
}

extract_payload() {
    if [ -n "$STAGE_DIR" ] && [ -d "$STAGE_DIR" ]; then
        return 0
    fi
    if [ ! -f "$SCRIPT_PATH" ]; then
        echo "[!] Cannot locate script ($SCRIPT_PATH) to unpack embedded payload."
        exit 1
    fi
    umask 077
    RAND_TAG="$$_$(date +%s 2>/dev/null || echo 0)"
    STAGE_DIR="${TMP_ROOT}/.mlbb_rt_${RAND_TAG}"
    mkdir -p "$STAGE_DIR"
    chmod 700 "$STAGE_DIR" 2>/dev/null || true

    if ! sed '1,/^__MLBB_PAYLOAD__$/d' "$SCRIPT_PATH" | base64 -d | gzip -dc | tar -xof - -C "$STAGE_DIR"; then
        echo "[!] Failed to unpack embedded payload (corrupted file or missing base64/gzip/tar)."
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
    BOOT_ID="$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo 0)"
    if [ -f "$BOOT_STAMP" ] && [ "$(cat "$BOOT_STAMP" 2>/dev/null)" = "$BOOT_ID" ]; then
        setenforce 1 >/dev/null 2>&1 || true
        return 0
    fi

    if [ ! -f "${STAGE_DIR}/byte_mem.ko" ]; then
        echo "[!] byte_mem.ko missing from embedded bundle."
        exit 1
    fi

    echo "[*] Loading bundled kernel driver (v4.2 deviceless)..."
    INS_ERR="$(insmod "${STAGE_DIR}/byte_mem.ko" 2>&1)"
    INS_RC=$?

    if [ "$INS_RC" -eq 0 ] || printf '%s' "$INS_ERR" | grep -qiE "exists|busy"; then
        rm -f "${STAGE_DIR}/byte_mem.ko" 2>/dev/null || true
        dmesg -c >/dev/null 2>&1 || true
        printf '%s' "$BOOT_ID" > "$BOOT_STAMP" 2>/dev/null || true
        chmod 600 "$BOOT_STAMP" 2>/dev/null || true
        return 0
    fi

    WAS_ENF="$(getenforce 2>/dev/null || echo Enforcing)"
    if [ "$WAS_ENF" = "Enforcing" ]; then
        setenforce 0 2>/dev/null || true
        echo "[*] Retrying insmod under permissive..."
        INS_ERR="$(insmod "${STAGE_DIR}/byte_mem.ko" 2>&1)"
        INS_RC=$?
        setenforce 1 >/dev/null 2>&1 || true
    fi

    rm -f "${STAGE_DIR}/byte_mem.ko" 2>/dev/null || true
    dmesg -c >/dev/null 2>&1 || true

    if [ "$INS_RC" -eq 0 ] || printf '%s' "$INS_ERR" | grep -qiE "exists|busy"; then
        printf '%s' "$BOOT_ID" > "$BOOT_STAMP" 2>/dev/null || true
        chmod 600 "$BOOT_STAMP" 2>/dev/null || true
        return 0
    fi

    echo "[!] insmod failed (rc=${INS_RC}):${INS_ERR}"
    echo "    Kernel: $(uname -r 2>/dev/null || echo unknown)"
    exit 1
}

detect_status() {
    BOOT_ID="$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo 0)"
    if [ -f "$BOOT_STAMP" ] && [ "$(cat "$BOOT_STAMP" 2>/dev/null)" = "$BOOT_ID" ]; then
        DRV_STATUS="LOADED (deviceless, this boot)"
    else
        DRV_STATUS="BUNDLED (auto-loads on [1])"
    fi
    if command -v getenforce >/dev/null 2>&1; then
        SE_STATUS="$(getenforce 2>/dev/null || echo Unknown)"
    else
        SE_STATUS="Unknown"
    fi
}

stop_and_clean() {
    if [ -f "$PID_FILE" ]; then
        P="$(cat "$PID_FILE" 2>/dev/null || true)"
        if [ -n "$P" ] && kill -0 "$P" 2>/dev/null; then
            kill "$P" 2>/dev/null || true
            sleep 1
            kill -9 "$P" 2>/dev/null || true
        fi
        rm -f "$PID_FILE" 2>/dev/null || true
    fi
    pkill -f "$HOST_CLASS" 2>/dev/null || true
    pkill -f "system_helper" 2>/dev/null || true
    rm -rf "${TMP_ROOT}"/.mlbb_rt_* "${TMP_ROOT}/.mlbb_rt" "$DIAG_FILE" 2>/dev/null || true
    dmesg -c >/dev/null 2>&1 || true
    logcat -b all -c >/dev/null 2>&1 || true
    setenforce 1 >/dev/null 2>&1 || true
    echo "[+] Stopped overlay and wiped temp staging + diag files."
    echo "    (Saved toggles/alignment kept at $PREFS_FILE)"
}

launch_mlbb() {
    rm -rf "${TMP_ROOT}"/.mlbb_rt_* "${TMP_ROOT}/.mlbb_rt" 2>/dev/null || true
    extract_payload
    apply_sepolicy
    ensure_driver

    SO_OUT="${STAGE_DIR}/.sys_mlbb.so"
    DEX_OUT="${STAGE_DIR}/.sys_mlbb.dex"

    if [ ! -f "$SO_OUT" ] || [ ! -f "$DEX_OUT" ]; then
        echo "[!] Embedded .sys_mlbb.so or .sys_mlbb.dex missing."
        exit 1
    fi

    pkill -f "$HOST_CLASS" 2>/dev/null || true
    pkill -f "system_helper" 2>/dev/null || true

    chown 0:0 "$SO_OUT" "$DEX_OUT" 2>/dev/null || true
    chmod 755 "$SO_OUT" 2>/dev/null || true
    chmod 444 "$DEX_OUT" 2>/dev/null || true
    chcon u:object_r:system_file:s0 "$SO_OUT" 2>/dev/null || true
    chcon u:object_r:shell_data_file:s0 "$DEX_OUT" 2>/dev/null || true

    APP_PROC="app_process64"
    command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

    echo "[*] SELinux: $(getenforce 2>/dev/null || echo unknown)"
    echo "[*] Launching MLBB Stage 1.4 Overlay (standalone, deviceless)..."

    CLASSPATH="$DEX_OUT" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper "$HOST_CLASS" "" "$SO_OUT" >/dev/null 2>&1 &
    HPID=$!
    printf '%s' "$HPID" > "$PID_FILE"
    chmod 600 "$PID_FILE" 2>/dev/null || true

    _ticks=0
    _mapped=0
    while [ "$_ticks" -lt 30 ]; do
        if ! kill -0 "$HPID" 2>/dev/null; then
            break
        fi
        if grep -qF ".sys_mlbb.so" "/proc/${HPID}/maps" 2>/dev/null; then
            _mapped=1
            break
        fi
        _ticks=$((_ticks + 1))
        sleep 0.1 2>/dev/null || sleep 1
    done
    [ "$_mapped" -eq 1 ] && (sleep 0.1 2>/dev/null || true)

    if kill -0 "$HPID" 2>/dev/null; then
        cleanup_stage
        rm -rf "${TMP_ROOT}"/.mlbb_rt_* 2>/dev/null || true
        dmesg -c >/dev/null 2>&1 || true
        logcat -b all -c >/dev/null 2>&1 || true
        setenforce 1 >/dev/null 2>&1 || true
        echo "[+] MLBB overlay running in RAM (PID=${HPID}). Staged .ko/.so/.dex wiped."
        echo "    Open MLBB Practice first -> Tap pill -> verify Home telemetry & Auto-Retri."
    else
        echo "[!] Host exited early. Re-running foreground to show stderr:"
        CLASSPATH="$DEX_OUT" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper "$HOST_CLASS" "" "$SO_OUT"
        rm -f "$PID_FILE" 2>/dev/null || true
        return 1
    fi
}

diag_menu() {
    if [ -f "$DIAG_FILE" ]; then
        echo "---------- $DIAG_FILE ----------"
        cat "$DIAG_FILE"
        echo "---------------------------------"
        printf "Delete diag file now? [y/N]: "
        read -r ans || true
        case "${ans:-}" in
            y|Y) rm -f "$DIAG_FILE"; echo "[+] Deleted $DIAG_FILE" ;;
            *) echo "[*] Kept $DIAG_FILE" ;;
        esac
    else
        echo "[*] No diag dump found at $DIAG_FILE yet."
        echo "    Open overlay menu -> Settings -> Dump Practice Diag."
    fi
}

require_root
detect_status

if [ "$#" -ge 1 ]; then
    case "$1" in
        1|start|mlbb) launch_mlbb; exit $? ;;
        2|diag)       diag_menu; exit 0 ;;
        3|stop|clean) stop_and_clean; exit 0 ;;
        0|q|exit)     exit 0 ;;
        *) echo "Usage: sh $SCRIPT_PATH [1|2|3|0]"; exit 1 ;;
    esac
fi

while true; do
    detect_status
    echo "================================================"
    echo "  BYTE MLBB - Standalone Launcher (Stage 1.4)"
    echo "================================================"
    echo "  Driver  : $DRV_STATUS"
    echo "  SELinux : $SE_STATUS"
    echo ""
    echo "  [1] Mobile Legends (Global) - Launch Overlay"
    echo "      (Bundled GKI 6.1 Driver + ESP + Minimap + Auto-Retri)"
    echo "  [2] Mobile Legends (Global) - View / Clean Diag"
    echo "  [3] Stop Running Overlay & Clean Temp Files"
    echo "  [0] Exit"
    echo "------------------------------------------------"
    printf "Select option [0-3]: "
    read -r opt || exit 0
    case "$opt" in
        1) launch_mlbb ;;
        2) diag_menu ;;
        3) stop_and_clean ;;
        0) exit 0 ;;
        *) echo "[!] Invalid option." ;;
    esac
    echo ""
done

exit 0
__MLBB_PAYLOAD__
__MLBB_RUNNER_EOF__

base64 "$TMP_TGZ" >> "$OUT_PATH"
chmod 755 "$OUT_PATH"

awk '/^__MLBB_PAYLOAD__$/{exit} {print}' "$OUT_PATH" | sh -n
echo "[+] Packed standalone launcher: $OUT_PATH ($(wc -c < "$OUT_PATH") bytes)"
