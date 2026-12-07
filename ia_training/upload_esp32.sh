#!/usr/bin/env bash
# Compila y sube ia_texto_esp32 a la placa. Si speed_monitor.py está corriendo,
# le pide que suelte el puerto mientras sube (archivo /tmp/esp32_upload.lock).
set -euo pipefail
cd "$(dirname "$0")/.."
PORT="${PORT:-/dev/cu.usbserial-0001}"
touch /tmp/esp32_upload.lock
trap 'rm -f /tmp/esp32_upload.lock' EXIT
sleep 1.5
arduino-cli compile --upload --port "$PORT" --fqbn esp32:esp32:esp32 \
    --library libraries/EspTftDisplay --library libraries/EspTinyIA ia_texto_esp32 "$@"
