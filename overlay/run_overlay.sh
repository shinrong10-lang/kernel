#!/system/bin/sh
# BYTE Engineering — Stage 2 External Luveun Overlay Launcher (RAM-only, zero bootloop)
set -e

DEV_NAME="${1:-diag_ipc0}"
TMP_DIR="/data/local/tmp"

if [ ! -e "/dev/${DEV_NAME}" ]; then
    echo "[*] Loading byte_mem.ko (dev_name=${DEV_NAME})..."
    insmod "${TMP_DIR}/byte_mem.ko" "dev_name=${DEV_NAME}"
fi

echo "[*] Launching BYTE Stage 2 External Luveun Overlay..."
CLASSPATH="${TMP_DIR}/byte_overlay.dex" app_process "${TMP_DIR}" ByteOverlayHost "/dev/${DEV_NAME}" "${TMP_DIR}/libbyte_overlay.so"
