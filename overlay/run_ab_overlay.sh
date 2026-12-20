#!/system/bin/sh
# BYTE Engineering — Arena Breakout Global Stage 1 Pure-External Visuals Launcher (100% Read-Only)
set -e

DEV_NAME="${1:-diag_ipc0}"
TMP_DIR="/data/local/tmp"

cleanup() {
    wm size reset >/dev/null 2>&1 || true
    rm -f "${TMP_DIR}/.sys_bg_tmp.png" 2>/dev/null || true
    setenforce 1 >/dev/null 2>&1 || true
}
trap cleanup EXIT INT TERM

chown 0:0 "${TMP_DIR}/libab_overlay.so" "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true
chmod 755 "${TMP_DIR}/libab_overlay.so" 2>/dev/null || true
chmod 444 "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true
chcon u:object_r:system_file:s0 "${TMP_DIR}/libab_overlay.so" 2>/dev/null || true
chcon u:object_r:shell_data_file:s0 "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true

if command -v ksud >/dev/null 2>&1; then
    ksud sepolicy patch "allow su device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    ksud sepolicy patch "allow su input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
elif command -v magiskpolicy >/dev/null 2>&1; then
    magiskpolicy --live "allow magisk device chr_file { open read write ioctl getattr }" \
                        "allow magisk input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
fi

if [ ! -e "/dev/${DEV_NAME}" ]; then
    WAS_ENF="$(getenforce 2>/dev/null || echo Enforcing)"
    [ "${WAS_ENF}" = "Enforcing" ] && setenforce 0 2>/dev/null || true
    echo "[*] Loading kernel module (/dev/${DEV_NAME})..."
    insmod "${TMP_DIR}/byte_mem.ko" "dev_name=${DEV_NAME}"
    setenforce 1 2>/dev/null || true
    dmesg -c >/dev/null 2>&1 || true
else
    setenforce 1 2>/dev/null || true
fi

APP_PROC="app_process64"
command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

echo "[*] SELinux mode: $(getenforce 2>/dev/null || echo unknown)"
echo "[*] libab_overlay.so: $(ls -lh "${TMP_DIR}/libab_overlay.so" 2>/dev/null)"
echo "[*] Launching Arena Breakout v3.10 Read-Only Overlay as system_helper..."
CLASSPATH="${TMP_DIR}/byte_overlay.dex" "${APP_PROC}" "${TMP_DIR}" --nice-name=system_helper ByteOverlayHost "/dev/${DEV_NAME}" "${TMP_DIR}/libab_overlay.so"
