#!/usr/bin/env bash
# SVG -> PNG -> monitor_claude_esp32/tsuki.h.   mascota_vizsla/hacer_sprites.sh <carpeta con BarlowSemiCondensed-*.ttf> [muestra.png]
set -euo pipefail
cd "$(dirname "$0")/.."; t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
python3 -I mascota_vizsla/tsuki_svg.py mascota_vizsla/svg
python3 -B mascota_vizsla/variantes.py --hojas "$t"
foto() {   # nombre, alto, página
    google-chrome-stable --headless=new --no-first-run --user-data-dir="$t/c_$1" --default-background-color=00000000 \
        --force-device-scale-factor=2 --window-size=3120,"$2" --screenshot="$t/$1.png" "file://$3" 2>/dev/null
}
foto hoja 2520 "$PWD/mascota_vizsla/svg/hoja.html" & p=($!)
for e in trabaja termino permiso fallo calma; do foto "variantes_$e" 1560 "$t/variantes_$e.html" & p+=($!); done
for i in "${p[@]}"; do wait "$i"; done
uvx --with pillow python -B monitor_claude_esp32/generar_datos.py "$t/hoja.png" "$1" monitor_claude_esp32 ${2:+"$2"}
