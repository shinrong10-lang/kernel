#!/system/bin/sh
DEV_NAME="${1:-diag_ipc0}"
TMP_DIR="/data/local/tmp"

if [ "$(id -u)" -ne 0 ]; then
    echo "[ERR] Run this script as root (su first)!"
    exit 1
fi

setenforce 0 2>/dev/null

# Ensure kernel module is loaded
if [ ! -e "/dev/${DEV_NAME}" ]; then
    if [ ! -f "${TMP_DIR}/byte_mem.ko" ]; then
        echo "[ERR] ${TMP_DIR}/byte_mem.ko not found!"
        exit 1
    fi
    insmod "${TMP_DIR}/byte_mem.ko" "dev_name=${DEV_NAME}" || exit 1
fi

# Lock exact permissions & SELinux labels for Android 14/15/16 HyperOS
chown 0:0 "${TMP_DIR}/libbyte_overlay.so" "${TMP_DIR}/byte_overlay.dex"
chmod 755 "${TMP_DIR}/libbyte_overlay.so"
chmod 444 "${TMP_DIR}/byte_overlay.dex"
chcon u:object_r:system_file:s0 "${TMP_DIR}/libbyte_overlay.so" 2>/dev/null
chcon u:object_r:shell_data_file:s0 "${TMP_DIR}/byte_overlay.dex" 2>/dev/null

echo "[*] Launching BYTE Stage 2.1 SurfaceControl Overlay (/dev/${DEV_NAME})..."
exec env CLASSPATH="${TMP_DIR}/byte_overlay.dex" app_process64 "${TMP_DIR}" ByteOverlayHost "/dev/${DEV_NAME}" "${TMP_DIR}/libbyte_overlay.so"
