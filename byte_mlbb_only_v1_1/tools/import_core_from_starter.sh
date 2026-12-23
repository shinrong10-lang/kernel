#!/usr/bin/env bash
set -euo pipefail

# Imports ONLY shared core files (NO AB/CODM files!) from your existing starter zip or repo folder:
#   - byte_mem_client.hpp          -> overlay/byte_mem_client.hpp
#   - StudioFonts.h                -> overlay/StudioFonts.h
#   - DisplayCompositorHost.java   -> host/DisplayCompositorHost.java
#   - Dear ImGui + opengl3 backend -> third_party/imgui/
# Also inspects any existing helper/workflow scripts for DisplayCompositorHost launch args.
#
# Usage:
#   bash tools/import_core_from_starter.sh /path/to/byte_gki61_kernel_starter_v5.8.zip

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <existing-starter.zip | existing-repo-dir>" >&2
    exit 1
fi

SRC="$1"
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMP_DIR=""
cleanup() { [[ -n "$TMP_DIR" && -d "$TMP_DIR" ]] && rm -rf "$TMP_DIR"; }
trap cleanup EXIT

if [[ -f "$SRC" ]]; then
    TMP_DIR="$(mktemp -d)"
    unzip -q "$SRC" -d "$TMP_DIR"
    SEARCH_ROOT="$TMP_DIR"
elif [[ -d "$SRC" ]]; then
    SEARCH_ROOT="$SRC"
else
    echo "ERROR: $SRC not found." >&2
    exit 1
fi

copy_first() {
    local fname="$1"
    local dst="$2"
    local hit
    hit="$(find "$SEARCH_ROOT" -type f -name "$fname" | head -n1 || true)"
    if [[ -n "$hit" ]]; then
        mkdir -p "$(dirname "$dst")"
        cp -f "$hit" "$dst"
        echo "[+] Imported $fname -> ${dst#"$REPO_ROOT"/}"
        return 0
    else
        echo "[!] NOT FOUND: $fname"
        return 1
    fi
}

MISSING=0
copy_first "byte_mem_client.hpp"        "$REPO_ROOT/overlay/byte_mem_client.hpp" || MISSING=$((MISSING+1))
copy_first "StudioFonts.h"              "$REPO_ROOT/overlay/StudioFonts.h"       || MISSING=$((MISSING+1))
copy_first "DisplayCompositorHost.java" "$REPO_ROOT/host/DisplayCompositorHost.java" || MISSING=$((MISSING+1))

IMGUI_FILES=(
    "imgui.h"
    "imgui.cpp"
    "imgui_draw.cpp"
    "imgui_tables.cpp"
    "imgui_widgets.cpp"
    "imgui_internal.h"
    "imconfig.h"
    "imstb_rectpack.h"
    "imstb_textedit.h"
    "imstb_truetype.h"
    "imgui_impl_opengl3.h"
    "imgui_impl_opengl3.cpp"
)
for f in "${IMGUI_FILES[@]}"; do
    copy_first "$f" "$REPO_ROOT/third_party/imgui/$f" || {
        if [[ "$f" != "imconfig.h" ]]; then MISSING=$((MISSING+1)); fi
    }
done

for opt_hdr in "stealth_str.hpp" "dc_str.hpp" "obfuscate.h"; do
    hit="$(find "$SEARCH_ROOT" -type f -name "$opt_hdr" | head -n1 || true)"
    if [[ -n "$hit" ]]; then
        cp -f "$hit" "$REPO_ROOT/overlay/$opt_hdr"
        echo "[+] Imported optional header $opt_hdr -> overlay/$opt_hdr"
    fi
done

echo ""
if grep -q "DC_STR" "$REPO_ROOT/overlay/byte_mem_client.hpp" 2>/dev/null; then
    echo "[+] Confirmed DC_STR macro reference inside overlay/byte_mem_client.hpp."
else
    echo "[!] Check where DC_STR is defined in your starter repo (mlbb_overlay.cpp uses DC_STR(...))."
fi

echo ""
echo "[*] Scanning starter source for DisplayCompositorHost launch lines..."
LAUNCH_HITS="$(grep -rn "app_process.*DisplayCompositorHost\|DisplayCompositorHost" "$SEARCH_ROOT" --include="*.sh" --include="*.yml" --include="*.yaml" 2>/dev/null | head -n10 || true)"
if [[ -n "$LAUNCH_HITS" ]]; then
    echo "$LAUNCH_HITS"
    echo ""
    echo "[*] Review those args and update host/launch_args.txt if they differ from:"
    echo "    HOST_CLASS=DisplayCompositorHost"
    echo "    HOST_ARGS=--lib __SO__ --dev __DEV__"
else
    echo "    (No launch lines found — verify DisplayCompositorHost.main(String[] args) manually.)"
fi

cat > "$REPO_ROOT/host/launch_args.txt.example" <<'EOF'
# Rename to host/launch_args.txt and adjust HOST_ARGS to match DisplayCompositorHost.main(String[] args).
# Placeholders replaced at runtime by mlbb_helper.sh:
#   __SO__  -> /data/local/tmp/.mlbb_rt/libdc_mlbb.so
#   __DEV__ -> /dev/diag_ipc0 (if present) or deviceless
HOST_CLASS=DisplayCompositorHost
HOST_ARGS=--lib __SO__ --dev __DEV__
EOF

echo ""
if [[ "$MISSING" -eq 0 ]]; then
    echo "[+] All required shared core files imported cleanly (zero AB/CODM files copied)."
else
    echo "[!] Missing $MISSING required file(s). Add them manually before running CI."
    exit 2
fi
