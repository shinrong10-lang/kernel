#!/usr/bin/env bash
set -euo pipefail

# Packs libdc_mlbb.so + dc_host.dex into a single-file MLBB-only launcher (mlbb_helper.sh).
# Usage:
#   bash scripts/pack_mlbb_helper.sh <libdc_mlbb.so> <dc_host.dex> [out_helper.sh] [host/launch_args.txt]

if [[ $# -lt 2 ]]; then
    echo "Usage: $0 <libdc_mlbb.so> <dc_host.dex> [out_mlbb_helper.sh] [host/launch_args.txt]" >&2
    exit 1
fi

SO_PATH="$1"
DEX_PATH="$2"
OUT_PATH="${3:-mlbb_helper.sh}"
ARGS_FILE="${4:-host/launch_args.txt}"

[[ -f "$SO_PATH" ]] || { echo "ERROR: missing $SO_PATH" >&2; exit 1; }
[[ -f "$DEX_PATH" ]] || { echo "ERROR: missing $DEX_PATH" >&2; exit 1; }

HOST_CLASS="DisplayCompositorHost"
DEFAULT_ARGS="--lib __SO__ --dev __DEV__"
if [[ -f "$ARGS_FILE" ]]; then
    CFG_CLASS="$(grep -E '^HOST_CLASS=' "$ARGS_FILE" | head -n1 | cut -d= -f2- || true)"
    CFG_ARGS="$(grep -E '^HOST_ARGS=' "$ARGS_FILE" | head -n1 | cut -d= -f2- || true)"
    [[ -n "$CFG_CLASS" ]] && HOST_CLASS="$CFG_CLASS"
    [[ -n "$CFG_ARGS" ]] && DEFAULT_ARGS="$CFG_ARGS"
fi

SO_B64="$(base64 < "$SO_PATH" | tr -d '\n')"
DEX_B64="$(base64 < "$DEX_PATH" | tr -d '\n')"

mkdir -p "$(dirname "$OUT_PATH")"
cat > "$OUT_PATH" <<EOF
#!/system/bin/sh
# ==============================================================================
# BYTE MLBB — Single-File External Kernel Launcher (Stage 1.1)
# Standalone Mobile Legends: Bang Bang launcher (ESP + Minimap + Auto-Retri)
# Zero game hooks · Zero MLBB memory writes · Strict 700/600 runtime permissions
# ==============================================================================
set -u

RT_DIR="/data/local/tmp/.mlbb_rt"
SO_OUT="\$RT_DIR/libdc_mlbb.so"
DEX_OUT="\$RT_DIR/dc_host.dex"
PID_FILE="\$RT_DIR/host.pid"
DIAG_FILE="/data/local/tmp/.dc_m_diag.txt"
PREFS_FILE="/data/local/tmp/.dc_m_prefs.dat"
HOST_CLASS="${HOST_CLASS}"
HOST_ARGS_TPL='${DEFAULT_ARGS}'

require_root() {
    if [ "\$(id -u 2>/dev/null || echo 1)" -ne 0 ]; then
        echo "[!] Root required. Run with: su -c \"sh \$0\""
        exit 1
    fi
}

detect_driver() {
    if [ -c "/dev/diag_ipc0" ]; then
        DRV_STATUS="READY (/dev/diag_ipc0)"
        DRV_ARG="/dev/diag_ipc0"
    elif [ -n "\${MLBB_DEV_ARG:-}" ]; then
        DRV_STATUS="READY (override: \$MLBB_DEV_ARG)"
        DRV_ARG="\$MLBB_DEV_ARG"
    else
        # Deviceless kernel hook (no /dev node exposed until opened by host)
        DRV_STATUS="READY (deviceless)"
        DRV_ARG="deviceless"
    fi
}

detect_selinux() {
    if command -v getenforce >/dev/null 2>&1; then
        SE_STATUS="\$(getenforce 2>/dev/null || echo Unknown)"
    else
        SE_STATUS="Unknown"
    fi
}

unpack_payload() {
    umask 077
    mkdir -p "\$RT_DIR"
    chmod 700 "\$RT_DIR"

    cat <<'__MLBB_SO_B64__' | base64 -d > "\$SO_OUT"
${SO_B64}
__MLBB_SO_B64__

    cat <<'__MLBB_DEX_B64__' | base64 -d > "\$DEX_OUT"
${DEX_B64}
__MLBB_DEX_B64__

    chmod 700 "\$SO_OUT"
    chmod 600 "\$DEX_OUT"
}

is_host_running() {
    if [ -f "\$PID_FILE" ]; then
        P="\$(cat "\$PID_FILE" 2>/dev/null || true)"
        if [ -n "\$P" ] && kill -0 "\$P" 2>/dev/null; then
            return 0
        fi
    fi
    return 1
}

stop_and_clean() {
    if [ -f "\$PID_FILE" ]; then
        P="\$(cat "\$PID_FILE" 2>/dev/null || true)"
        if [ -n "\$P" ] && kill -0 "\$P" 2>/dev/null; then
            kill "\$P" 2>/dev/null || true
            sleep 1
            kill -9 "\$P" 2>/dev/null || true
        fi
    fi
    for pdir in /proc/[0-9]*; do
        [ -r "\$pdir/cmdline" ] || continue
        cmd="\$(tr '\0' ' ' < "\$pdir/cmdline" 2>/dev/null || true)"
        case "\$cmd" in
            *"\$DEX_OUT"*|*"\$HOST_CLASS"*)
                kill "\${pdir#/proc/}" 2>/dev/null || true
                ;;
        esac
    done
    rm -rf "\$RT_DIR" "\$DIAG_FILE"
    echo "[+] Stopped overlay and wiped temp runtime + diag files."
    echo "    (Saved toggles/alignment kept at \$PREFS_FILE — delete manually if desired.)"
}

launch_mlbb() {
    if is_host_running; then
        echo "[!] MLBB overlay already running (PID \$(cat "\$PID_FILE")). Stop it first with [3]."
        return 1
    fi
    unpack_payload

    if [ -n "\${MLBB_HOST_ARGS:-}" ]; then
        RESOLVED_ARGS="\$MLBB_HOST_ARGS"
    else
        RESOLVED_ARGS="\$(printf '%s' "\$HOST_ARGS_TPL" | sed -e "s|__SO__|\$SO_OUT|g" -e "s|__DEV__|\$DRV_ARG|g")"
    fi

    echo "[*] Launching \$HOST_CLASS (MLBB-only, perms locked to 700/600)..."
    # shellcheck disable=SC2086
    APP_PROC="app_process64"
    command -v app_process64 >/dev/null 2>&1 || APP_PROC="app_process"
    CLASSPATH="\$DEX_OUT" LD_LIBRARY_PATH="\$RT_DIR:/system/lib64" \
        nohup "\$APP_PROC" "\$RT_DIR" --nice-name=system_helper "\$HOST_CLASS" "" "\$SO_OUT" >/dev/null 2>&1 &
    HPID=\$!
    echo "\$HPID" > "\$PID_FILE"
    chmod 600 "\$PID_FILE"

    sleep 1
    if kill -0 "\$HPID" 2>/dev/null; then
        echo "[+] MLBB overlay running (PID \$HPID)."
        echo "    Driver mode : \$DRV_STATUS"
        echo "    Open MLBB Practice first -> Tap pill -> Auto Retri -> align crosshair."
        echo "    Tip: force-close MT Manager / delete extracted mlbb_helper.sh before playing."
    else
        echo "[!] Host exited early (PID \$HPID)."
        echo "    Check DisplayCompositorHost.main() CLI flags in host/launch_args.txt"
        echo "    or override via: MLBB_HOST_ARGS=\"...\" sh \$0 1"
        rm -f "\$PID_FILE"
        return 1
    fi
}

diag_menu() {
    if [ -f "\$DIAG_FILE" ]; then
        echo "---------- \$DIAG_FILE ----------"
        cat "\$DIAG_FILE"
        echo "---------------------------------"
        printf "Delete diag file now? [y/N]: "
        read -r ans
        case "\$ans" in
            y|Y) rm -f "\$DIAG_FILE"; echo "[+] Deleted \$DIAG_FILE" ;;
            *) echo "[*] Kept \$DIAG_FILE" ;;
        esac
    else
        echo "[*] No diag dump found at \$DIAG_FILE yet."
        echo "    Open overlay menu -> Settings -> Dump Practice Diag."
    fi
}

require_root
detect_driver
detect_selinux

if [ "\$#" -ge 1 ]; then
    case "\$1" in
        1) launch_mlbb; exit \$? ;;
        2) diag_menu; exit 0 ;;
        3) stop_and_clean; exit 0 ;;
        0) exit 0 ;;
        *) echo "Usage: sh \$0 [1|2|3|0]"; exit 1 ;;
    esac
fi

while true; do
    echo "================================================"
    echo "  BYTE MLBB - Single-File Launcher (Stage 1.1)"
    echo "================================================"
    echo "  Driver  : \$DRV_STATUS"
    echo "  SELinux : \$SE_STATUS"
    echo ""
    echo "  [1] Mobile Legends (Global) - Launch Overlay"
    echo "      (ESP + 45-deg Minimap + External Auto-Retri)"
    echo "  [2] Mobile Legends (Global) - View / Clean Diag"
    echo "  [3] Stop Running Overlay & Clean Temp Files"
    echo "  [0] Exit"
    echo "------------------------------------------------"
    printf "Select option [0-3]: "
    read -r opt
    case "\$opt" in
        1) launch_mlbb ;;
        2) diag_menu ;;
        3) stop_and_clean ;;
        0) exit 0 ;;
        *) echo "[!] Invalid option." ;;
    esac
    echo ""
done
EOF

chmod 755 "$OUT_PATH"
echo "[+] Packed single-file launcher: $OUT_PATH ($(wc -c < "$OUT_PATH") bytes)"
