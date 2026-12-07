#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
APP_DIR="$HOME/Applications"

mkdir -p "$VST3_DIR" "$AU_DIR" "$APP_DIR"

echo "=================================================="
echo "  CAI DAT BEP ANH TRUNG (macOS 10.13+ Universal)"
echo "=================================================="
echo ""

installed=0

install_bundle() {
    local src="$1"
    local dst_dir="$2"
    local label="$3"
    local name
    name="$(basename "$src")"
    local dst="$dst_dir/$name"

    echo "-> Dang cai $label: $name"
    rm -rf "$dst"
    cp -R "$src" "$dst"
    xattr -cr "$dst" 2>/dev/null || true
    if command -v codesign >/dev/null 2>&1; then
        codesign --force --deep --sign - "$dst" >/dev/null 2>&1 || true
    fi
    installed=$((installed + 1))
}

for f in "$SCRIPT_DIR"/*.vst3; do
    [ -e "$f" ] && install_bundle "$f" "$VST3_DIR" "VST3"
done

for f in "$SCRIPT_DIR"/*.component; do
    [ -e "$f" ] && install_bundle "$f" "$AU_DIR" "AU (Logic/GarageBand)"
done

for f in "$SCRIPT_DIR"/*.app; do
    [ -e "$f" ] && install_bundle "$f" "$APP_DIR" "Standalone App"
done

if [ "$installed" -eq 0 ]; then
    echo "[!] Khong tim thay file .vst3, .component hoac .app cung thu muc voi script nay."
    echo "    Hay giai nen toan bo file .zip roi chay lai CAI-DAT-MAC.command."
    exit 1
fi

# Refresh macOS Audio Unit cache so Logic Pro / GarageBand sees the plugin immediately
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo ""
echo "=================================================="
echo "  HOAN TAT! Da cai $installed goi vao:"
echo "   - VST3 : $VST3_DIR"
echo "   - AU   : $AU_DIR"
echo "   - App  : $APP_DIR"
echo ""
echo "  Hay mo lai DAW (Logic Pro, Ableton, FL Studio,"
echo "  Cubase, Reaper...) va quet lai plug-in."
echo "=================================================="
