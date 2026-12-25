#!/usr/bin/env bash
# Compila (y opcionalmente sube) un sketch para una de las dos placas.
#
#   ./placa.sh proto  tft_clock_esp32              # protoboard ST7789V (como siempre)
#   ./placa.sh cyd024 tft_clock_esp32 --upload     # CYD 2.4" de Temu
#   PORT=/dev/ttyUSB1 ./placa.sh cyd024 cyd_probe --upload
#
# FINAL=1 delante: versión final del monitor, sin mensajes, órdenes ni capturas por USB (carpeta de compilación aparte).
# Extra: EXTRA_FLAGS="-DTFT_INVERT=1" para probar banderas sin tocar el código.
set -euo pipefail
cd "$(dirname "$0")"

placa="${1:-}"; sketch="${2:-}"; shift 2 || true
if [[ -z "$placa" || -z "$sketch" ]]; then
    sed -n 2,10p "$0"; exit 1
fi

case "$placa" in
    proto)  flags="" ;;
    # Configuración de TFT_eSPI como banderas (USER_SETUP_LOADED). Pines del demo de fábrica
    # (2.4inch_ESP32-2432S024), pero el panel de esta placa es nativamente HORIZONTAL y RGB:
    # se comporta como ILI9342 (320x240), no como el ILI9341 240x320 que dice el demo.
    # Comprobado con el barrido de MADCTL de cyd_probe (0x80 = horizontal derecho).
    cyd024) flags="-DTFT_BOARD_CYD024 -DUSER_SETUP_LOADED=1 -DILI9342_DRIVER=1
        -DTFT_WIDTH=320 -DTFT_HEIGHT=240 -DTFT_RGB_ORDER=1
        -DTFT_MISO=12 -DTFT_MOSI=13 -DTFT_SCLK=14 -DTFT_CS=15 -DTFT_DC=2 -DTFT_RST=-1
        -DTFT_BL=27 -DTFT_BACKLIGHT_ON=HIGH -DTOUCH_CS=33
        -DLOAD_GLCD=1 -DLOAD_FONT2=1 -DLOAD_FONT4=1 -DLOAD_FONT6=1 -DLOAD_FONT7=1
        -DLOAD_FONT8=1 -DLOAD_GFXFF=1 -DSMOOTH_FONT=1
        -DSPI_FREQUENCY=55000000 -DSPI_READ_FREQUENCY=20000000 -DSPI_TOUCH_FREQUENCY=2500000"
        flags="$(echo $flags)" ;;   # a una sola línea
    *) echo "placa desconocida: $placa (usa proto o cyd024)"; exit 1 ;;
esac
flags="$flags ${EXTRA_FLAGS:-}"; salida="build/$placa/$sketch"
if [[ "${FINAL:-0}" == 1 ]]; then flags="$flags -DDEPURAR=0"; salida="build/$placa-final/$sketch"; fi

libs=(--library libraries/EspTftDisplay)
for l in EspTinyIA EspLienzo; do
    if grep -qs "$l" "$sketch"/*.ino; then libs+=(--library "libraries/$l"); fi
done

args=(compile --fqbn "${FQBN:-esp32:esp32:esp32}" "${libs[@]}"
      --build-path "$salida"
      --build-property "compiler.cpp.extra_flags=$flags"
      --build-property "compiler.c.extra_flags=$flags")

if [[ -f "$sketch/partitions.csv" ]]; then          # el sketch trae su propio reparto de la memoria: el límite es el de su app0
    args+=(--build-property "upload.maximum_size=$(( $(awk -F, '$1 ~ /^app0/ {gsub(/ /, "", $5); print $5}' "$sketch/partitions.csv") ))")
fi

if [[ "${1:-}" == "--upload" ]]; then
    port="${PORT:-$(ls /dev/ttyUSB* /dev/cu.usbserial-* 2>/dev/null | head -1)}"
    [[ -z "$port" ]] && { echo "no encuentro el puerto; usa PORT=/dev/..."; exit 1; }
    args+=(--upload --port "$port")
fi

echo "arduino-cli ${args[*]} $sketch"
exec arduino-cli "${args[@]}" "$sketch"
