#!/system/bin/sh
# Stage 2.13 (v3.3 COW) — Hardened External Launcher (Auto Permissions + SELinux Enforcing Restore + Neutral Process Name + Auto wm Reset)
set -e

DEV_NAME="${1:-diag_ipc0}"
TMP_DIR="/data/local/tmp"

cleanup() {
    wm size reset >/dev/null 2>&1 || true
    rm -f "${TMP_DIR}/.sys_bg_tmp.png" 2>/dev/null || true
    setenforce 1 >/dev/null 2>&1 || true
}
trap cleanup EXIT INT TERM

# 1. Ensure clean ownership, permissions, and Android 14/15 HyperOS SELinux contexts (prevents segment 2 PROT_EXEC / dex denials)
chown 0:0 "${TMP_DIR}/libbyte_overlay.so" "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true
chmod 755 "${TMP_DIR}/libbyte_overlay.so" 2>/dev/null || true
chmod 444 "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true
chcon u:object_r:system_file:s0 "${TMP_DIR}/libbyte_overlay.so" 2>/dev/null || true
chcon u:object_r:shell_data_file:s0 "${TMP_DIR}/byte_overlay.dex" 2>/dev/null || true

# 2. Inject minimal live SELinux policy (if KernelSU/Magisk policy tool exists) so we can stay ENFORCING!
if command -v ksud >/dev/null 2>&1; then
    ksud sepolicy patch "allow su device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    ksud sepolicy patch "allow su uhid_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
    ksud sepolicy patch "allow su input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
elif command -v magiskpolicy >/dev/null 2>&1; then
    magiskpolicy --live "allow magisk device chr_file { open read write ioctl getattr }" \
                        "allow magisk input_device chr_file { open read write ioctl getattr }" >/dev/null 2>&1 || true
fi

# 3. Load hidden kernel module (briefly toggle permissive ONLY if insmod needs it, then IMMEDIATELY restore Enforcing!)
if [ ! -e "/dev/${DEV_NAME}" ]; then
    WAS_ENF="$(getenforce 2>/dev/null || echo Enforcing)"
    if [ "${WAS_ENF}" = "Enforcing" ]; then
        setenforce 0 2>/dev/null || true
    fi
    echo "[*] Loading kernel module (/dev/${DEV_NAME})..."
    insmod "${TMP_DIR}/byte_mem.ko" "dev_name=${DEV_NAME}"
    # Immediately lock back to SELinux Enforcing before launching!
    setenforce 1 2>/dev/null || true
    # Clear dmesg ring buffer so no insmod trace sits in kernel logs
    dmesg -c >/dev/null 2>&1 || true
else
    setenforce 1 2>/dev/null || true
fi

APP_PROC="app_process64"
command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"

echo "[*] SELinux mode: $(getenforce 2>/dev/null || echo unknown)"
echo "[*] Launching Stage 2.13 (v3.3 COW) overlay host as system_helper..."

# 4. Launch under a neutral process nice-name (blends into ps -A)
CLASSPATH="${TMP_DIR}/byte_overlay.dex" "${APP_PROC}" "${TMP_DIR}" --nice-name=system_helper ByteOverlayHost "/dev/${DEV_NAME}" "${TMP_DIR}/libbyte_overlay.so"
