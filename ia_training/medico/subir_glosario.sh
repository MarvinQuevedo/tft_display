#!/usr/bin/env bash
# Compila y sube el glosario médico (necesita el esquema de particiones Huge APP: 3 MB de programa).
set -euo pipefail
cd "$(dirname "$0")/../.."
PORT="${PORT:-/dev/cu.usbserial-0001}"
touch /tmp/esp32_upload.lock
trap 'rm -f /tmp/esp32_upload.lock' EXIT
sleep 1.5
arduino-cli compile --upload --port "$PORT" --fqbn esp32:esp32:esp32:PartitionScheme=huge_app \
    --library libraries/EspTftDisplay glosario_medico_esp32 "$@"
