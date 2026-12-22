#!/usr/bin/env bash
# BYTE Engineering — Unified Single-File Self-Extracting .sh Packer v1.9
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

# Pack all payload binaries cleanly at archive root.
# '.' instead of '*' so dot-prefixed payload files (.sys_compositor.so, .sys_skills.ini, ...) are included.
(cd "$PAYLOAD_DIR" && tar --owner=0 --group=0 --numeric-owner -czf "$TMP_TGZ" .)

mkdir -p "$(dirname "$OUT_SH")"

cat > "$OUT_SH" <<'BYTE_RUNNER_EOF'
#!/system/bin/sh
# =========================================================================
# BYTE Engineering — Unified Single-File Interactive Suite (AB v3.26 + CODM Stage 3.8) v1.9.0
# Self-extracting runner: unpacks into a private temp dir, runs your choice,
# and removes unpacked binaries from disk immediately after load.
#
# Layer 2 + 3 + 4: dot-prefixed payload names, DisplayCompositorHost class,
# deviceless kernel handshake via nf_sockopt (no /dev/* node), client-side
# DC_STR string obfuscation and optional one-shot seal.
#
# Updater output (Option 2 / 4) now writes to root-only /data/local/tmp/.sys/offsets/
# (chmod 700) instead of /sdcard/Download/, and enforces CoreVerified=1 before
# overwriting the runtime .dc_*_off.dat files.
#
# Usage:
#   sh byte_suite.sh                  -> Interactive menu (choose game/mode)
#   sh byte_suite.sh 1 | ab           -> Arena Breakout Global Overlay (v3.26)
#   sh byte_suite.sh 2 | ab-update    -> Arena Breakout Global Offset Updater
#   sh byte_suite.sh 3 | codm         -> CODM Overlay (Stage 3.8)
#   sh byte_suite.sh 4 | codm-update  -> CODM Auto-Offset Updater
#   sh byte_suite.sh 5 | stop         -> Stop running overlay & clean temp
# =========================================================================

ACTION="${1:-}"
TMP_ROOT="/data/local/tmp"
STAGE_DIR=""
SCRIPT_PATH="$0"

# Layer 4 v1.9.0: root-only updater output directory (was /sdcard/Download/.sys_*_offsets_*)
UPD_OUT_ROOT="${TMP_ROOT}/.sys"
UPD_OUT_DIR="${UPD_OUT_ROOT}/offsets"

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

# Layer 3 + 4 (BYTE-KCLOAK-v4.2) deviceless driver loader.
# - no dev_name= argument (v4.1 removed the module_param; insmod would fail with -ENOENT)
# - no /dev/<name> node to check; the handshake is done by the client via nf_sockopt
# - boot_id stamp: skips insmod on repeat launches within the same boot
# - insmod "File exists" (-EEXIST) or "Device or resource busy" (-EBUSY from nf_register_sockopt) is treated as already-loaded
# - Layer 4: first insmod attempt runs WITHOUT touching setenforce. Only if the
#   first try fails do we drop to Permissive, retry, and restore Enforcing.
ensure_driver() {
    BOOT_ID="$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo 0)"
    BOOT_STAMP="${TMP_ROOT}/.dc_b"

    if [ -f "$BOOT_STAMP" ] && [ "$(cat "$BOOT_STAMP" 2>/dev/null)" = "$BOOT_ID" ]; then
        setenforce 1 >/dev/null 2>&1 || true
        return 0
    fi

    if [ ! -f "${STAGE_DIR}/byte_mem.ko" ]; then
        echo "[ERROR] byte_mem.ko not in bundle."
        exit 1
    fi

    echo "[*] Loading kernel driver (v4.2 deviceless)..."

    # Layer 4: first try — insmod with whatever SELinux state we're currently in
    # (expected to be Enforcing after apply_sepolicy has patched the policy).
    INS_ERR="$(insmod "${STAGE_DIR}/byte_mem.ko" 2>&1)"
    INS_RC=$?

    # Success (or already loaded: "File exists" / "Device or resource busy"): no setenforce
    # transition was needed. Wipe the .ko from staging and stamp the boot_id.
    if [ "$INS_RC" -eq 0 ] || printf '%s' "$INS_ERR" | grep -qiE "exists|busy"; then
        rm -f "${STAGE_DIR}/byte_mem.ko" 2>/dev/null || true
        dmesg -c >/dev/null 2>&1 || true
        printf '%s' "$BOOT_ID" > "$BOOT_STAMP" 2>/dev/null || true
        return 0
    fi

    # First try failed. Only drop to Permissive and retry if SELinux was actually Enforcing.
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
        return 0
    fi

    echo "[ERROR] insmod failed (rc=${INS_RC}): ${INS_ERR}"
    exit 1
}

stop_overlays() {
    pkill -f DisplayCompositorHost 2>/dev/null || true
    pkill -f system_helper 2>/dev/null || true
    wm size reset >/dev/null 2>&1 || true
    rm -rf "${TMP_ROOT}"/.rt_* "${TMP_ROOT}/.dc_tmp.png" "${TMP_ROOT}/.sys_bg_tmp.png" 2>/dev/null || true
    dmesg -c >/dev/null 2>&1 || true
    logcat -b all -c >/dev/null 2>&1 || true
    setenforce 1 >/dev/null 2>&1 || true
    echo "[OK] Stopped running overlay and cleaned temp staging files."
}

launch_overlay() {
    LIB_FILE="$1"
    LABEL="$2"

    ensure_root
    # Pre-launch sweep: clear any stale staging dirs or temp screenshots left by a prior crash
    rm -rf "${TMP_ROOT}"/.rt_* "${TMP_ROOT}/.dc_tmp.png" "${TMP_ROOT}/.sys_bg_tmp.png" 2>/dev/null || true
    extract_payload
    apply_sepolicy
    ensure_driver

    LIB_PATH="${STAGE_DIR}/${LIB_FILE}"
    DEX_PATH="${STAGE_DIR}/.sys_compositor.dex"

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
            echo "        Fix Option B: Copy your existing .sys_compositor.so into /sdcard/Download/ or /data/local/tmp/ and re-run option 3."
            exit 1
        fi
    fi
    if [ ! -f "$DEX_PATH" ]; then
        echo "[ERROR] .sys_compositor.dex missing from bundle."
        exit 1
    fi

    # Install CODM skill map (.dc_c_map.dat) if packed and not already present
    if [ "$LIB_FILE" = ".sys_compositor.so" ] && [ ! -f "${TMP_ROOT}/.dc_c_map.dat" ]; then
        if [ -f "${STAGE_DIR}/.sys_skills.ini" ]; then
            cp -f "${STAGE_DIR}/.sys_skills.ini" "${TMP_ROOT}/.dc_c_map.dat" 2>/dev/null || true
        elif [ -f "/sdcard/Download/.sys_skills.ini" ]; then
            cp -f "/sdcard/Download/.sys_skills.ini" "${TMP_ROOT}/.dc_c_map.dat" 2>/dev/null || true
        fi
    fi

    pkill -f DisplayCompositorHost 2>/dev/null || true
    pkill -f system_helper 2>/dev/null || true

    chown 0:0 "$LIB_PATH" "$DEX_PATH" 2>/dev/null || true
    chmod 755 "$LIB_PATH" 2>/dev/null || true
    chmod 444 "$DEX_PATH" 2>/dev/null || true
    chcon u:object_r:system_file:s0 "$LIB_PATH" 2>/dev/null || true
    chcon u:object_r:shell_data_file:s0 "$DEX_PATH" 2>/dev/null || true

    APP_PROC="app_process64"
    command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

    echo "[*] SELinux: $(getenforce 2>/dev/null || echo unknown)"
    echo "[*] Launching ${LABEL}..."

    # Layer 4: deviceless client — pass "" as dev_path so the native side
    # skips /dev/* entirely and uses only the nf_sockopt handshake.
    CLASSPATH="$DEX_PATH" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper DisplayCompositorHost "" "$LIB_PATH" >/dev/null 2>&1 &
    HOST_PID=$!

    # Layer 4: fast staging wipe — poll /proc/${HOST_PID}/maps specifically for
    # ${LIB_FILE} (NOT a generic .sys_ pattern, which would match .sys_compositor.dex
    # before System.load() maps the native .so and cause UnsatisfiedLinkError).
    _wipe_ticks=0
    _so_mapped=0
    while [ "$_wipe_ticks" -lt 30 ]; do
        if ! kill -0 "$HOST_PID" 2>/dev/null; then
            break
        fi
        if grep -qF "$LIB_FILE" "/proc/${HOST_PID}/maps" 2>/dev/null; then
            _so_mapped=1
            break
        fi
        _wipe_ticks=$((_wipe_ticks + 1))
        sleep 0.1 2>/dev/null || sleep 1
    done
    # Brief settle tick after .so maps so dlopen/JNI init completes before unlinking staging
    [ "$_so_mapped" -eq 1 ] && (sleep 0.1 2>/dev/null || true)

    if kill -0 "$HOST_PID" 2>/dev/null; then
        cleanup_stage
        rm -rf "${TMP_ROOT}"/.rt_* "${TMP_ROOT}/.dc_tmp.png" "${TMP_ROOT}/.sys_bg_tmp.png" 2>/dev/null || true
        dmesg -c >/dev/null 2>&1 || true
        logcat -b all -c >/dev/null 2>&1 || true
        setenforce 1 >/dev/null 2>&1 || true
        echo "[OK] ${LABEL} running in RAM (PID=${HOST_PID}). Temp files & logs wiped."
        echo "     To stop later: sh $SCRIPT_PATH stop"
    else
        echo "[ERROR] ${LABEL} exited immediately. Re-running foreground to show stderr:"
        CLASSPATH="$DEX_PATH" "$APP_PROC" "$STAGE_DIR" --nice-name=system_helper DisplayCompositorHost "" "$LIB_PATH"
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

    # Layer 4 v1.9.0: root-only output dir under /data/local/tmp/.sys/offsets/
    # instead of /sdcard/Download/.sys_compat_offsets_<ver>/ — avoids leaving
    # the freshly-dumped offsets on world-readable storage.
    mkdir -p "$UPD_OUT_DIR"
    chown 0:0 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true
    chmod 700 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true

    # Clear stale prior .ini so a failed/aborted updater run can never match an old CoreVerified=1!
    rm -f "${UPD_OUT_DIR}/.sys_compat_offsets.ini" 2>/dev/null || true

    echo "[*] Running Arena Breakout Auto-Offset Updater (ver=${VER_NAME})..."
    # Layer 4: deviceless client — pass "" as --dev to force the nf_sockopt handshake.
    "$BIN" --dev "" --pkg "$PKG" --ver "$VER_NAME" --vcode "$VER_CODE" \
           --out-hpp "${UPD_OUT_DIR}/.sys_compat_offsets.hpp" \
           --out-cpp "${UPD_OUT_DIR}/.sys_compat_offsets.cpp" \
           --out-ini "${UPD_OUT_DIR}/.sys_compat_offsets.ini" \
           --out-report "${UPD_OUT_DIR}/.sys_ab_report.txt"
    UPD_RC=$?
    # Strict CoreVerified=1 gate: v2.0 updater emits this only when FNamePool,
    # GUObjectArray, UWorld, reflection, PersistentLevel, RootComponent, and
    # Mesh were all live-verified. Also requires UPD_RC=0 on a fresh .ini.
    if [ "$UPD_RC" -eq 0 ] && [ -s "${UPD_OUT_DIR}/.sys_compat_offsets.ini" ] && grep -q "CoreVerified=1" "${UPD_OUT_DIR}/.sys_compat_offsets.ini" 2>/dev/null; then
        [ -f "${TMP_ROOT}/.dc_a_off.dat" ] && cp -f "${TMP_ROOT}/.dc_a_off.dat" "${TMP_ROOT}/.dc_a_off.dat.bak" 2>/dev/null || true
        cp -f "${UPD_OUT_DIR}/.sys_compat_offsets.ini" "${TMP_ROOT}/.dc_a_off.dat" 2>/dev/null || true
        chmod 600 "${TMP_ROOT}/.dc_a_off.dat" "${TMP_ROOT}/.dc_a_off.dat.bak" 2>/dev/null || true
        echo "[OK] Saved -> ${UPD_OUT_DIR}/ (+ installed ${TMP_ROOT}/.dc_a_off.dat, backup .bak)"
    else
        echo "[WARN] Updater failed (rc=${UPD_RC}) or CoreVerified=1 missing in ${UPD_OUT_DIR}/.sys_compat_offsets.ini"
        echo "       (enter Shooting Range/Raid and re-run; skipped overwriting ${TMP_ROOT}/.dc_a_off.dat)"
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

    # Layer 4 v1.9.0: same root-only output dir as AB. Filenames are distinct
    # (.sys_offsets.* vs .sys_compat_offsets.*) and report files are namespaced
    # per-game (.sys_codm_report.txt vs .sys_ab_report.txt) so the two updaters
    # do not clobber each other inside the shared directory.
    mkdir -p "$UPD_OUT_DIR"
    chown 0:0 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true
    chmod 700 "$UPD_OUT_ROOT" "$UPD_OUT_DIR" 2>/dev/null || true

    # Clear stale prior .ini so a failed/aborted updater run can never match an old CoreVerified=1!
    rm -f "${UPD_OUT_DIR}/.sys_offsets.ini" 2>/dev/null || true

    echo "[*] Running CODM Auto-Offset Updater (pkg=${DETECT_PKG}, ver=${VER_NAME})..."
    # Layer 4: deviceless client — pass "" as --dev to force the nf_sockopt handshake.
    "$BIN" --dev "" --pkg auto --ver "$VER_NAME" --vcode "$VER_CODE" \
           --out-hpp "${UPD_OUT_DIR}/.sys_offsets.hpp" \
           --out-cpp "${UPD_OUT_DIR}/.sys_offsets.cpp" \
           --out-ini "${UPD_OUT_DIR}/.sys_offsets.ini" \
           --out-report "${UPD_OUT_DIR}/.sys_codm_report.txt"
    UPD_RC=$?
    if [ "$UPD_RC" -eq 0 ] && [ -s "${UPD_OUT_DIR}/.sys_offsets.ini" ] && grep -q "CoreVerified=1" "${UPD_OUT_DIR}/.sys_offsets.ini" 2>/dev/null; then
        [ -f "${TMP_ROOT}/.dc_c_off.dat" ] && cp -f "${TMP_ROOT}/.dc_c_off.dat" "${TMP_ROOT}/.dc_c_off.dat.bak" 2>/dev/null || true
        cp -f "${UPD_OUT_DIR}/.sys_offsets.ini" "${TMP_ROOT}/.dc_c_off.dat" 2>/dev/null || true
        chmod 600 "${TMP_ROOT}/.dc_c_off.dat" "${TMP_ROOT}/.dc_c_off.dat.bak" 2>/dev/null || true
        echo "[OK] Saved -> ${UPD_OUT_DIR}/ (+ installed ${TMP_ROOT}/.dc_c_off.dat, backup .bak)"
    else
        echo "[WARN] Updater failed (rc=${UPD_RC}) or core offsets not live-verified (enter Practice Range/Match)."
        echo "       Saved -> ${UPD_OUT_DIR}/ WITHOUT overwriting ${TMP_ROOT}/.dc_c_off.dat"
    fi
}

show_menu() {
    BOOT_ID="$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo 0)"
    BOOT_STAMP="${TMP_ROOT}/.dc_b"
    if [ -f "$BOOT_STAMP" ] && [ "$(cat "$BOOT_STAMP" 2>/dev/null)" = "$BOOT_ID" ]; then
        DRV_STAT="READY (deviceless)"
    else
        DRV_STAT="NOT LOADED"
    fi

    echo "================================================="
    echo "  BYTE Suite — Single-File Launcher (AB + CODM)"
    echo "================================================="
    echo "  Driver  : ${DRV_STAT}"
    echo "  SELinux : $(getenforce 2>/dev/null || echo unknown)"
    echo "-------------------------------------------------"
    echo "  [1] Arena Breakout (Global) — Launch Overlay (v3.26 — Layer-4 Stealth)"
    echo "  [2] Arena Breakout (Global) — Auto-Update Offsets"
    echo "  [3] Call of Duty: Mobile    — Launch Overlay (Stage 3.8 — Layer-4 Stealth + ESP/HB/AA)"
    echo "  [4] Call of Duty: Mobile    — Auto-Update Offsets"
    echo "  [5] Stop Running Overlay & Clean Temp Files"
    echo "  [0] Exit"
    echo "-------------------------------------------------"
    printf "Select option [0-5]: "
}

dispatch_choice() {
    case "$1" in
        1|ab|ab-overlay)
            launch_overlay ".sys_compat.so" "Arena Breakout v3.26 Overlay"
            ;;
        2|ab-update|ab-offsets)
            run_ab_updater
            ;;
        3|codm|codm-overlay)
            launch_overlay ".sys_compositor.so" "CODM Stage 3.8 Overlay"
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