#!/usr/bin/env bash
# SVG -> PNG -> monitor_claude_esp32/tsuki.h.   mascota_vizsla/hacer_sprites.sh <carpeta con BarlowSemiCondensed-*.ttf>
set -euo pipefail
cd "$(dirname "$0")/.."; t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
python3 -I mascota_vizsla/tsuki_svg.py mascota_vizsla/svg
google-chrome-stable --headless=new --no-first-run --user-data-dir="$t/c" --default-background-color=00000000 \
    --force-device-scale-factor=2 --window-size=3120,2520 --screenshot="$t/hoja.png" "file://$PWD/mascota_vizsla/svg/hoja.html" 2>/dev/null
uvx --with pillow python -I monitor_claude_esp32/generar_datos.py "$t/hoja.png" "$1" monitor_claude_esp32 ${2:+"$2"}
