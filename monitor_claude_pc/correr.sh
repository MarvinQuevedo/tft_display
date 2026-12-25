#!/usr/bin/env bash
# Compila monitor_claude_esp32.ino para esta PC y abre la ventana.   --solo-compilar para no abrirla
# El programa lleva dentro el token (secrets.h): se guarda en ~/.cache, no en el repo.
set -euo pipefail
cd "$(dirname "$0")/.."; d="$HOME/.cache/monitor-claude-pc"; mkdir -p "$d"; chmod 700 "$d"
if [ ! -x "$d/monitor" ] || [ -n "$(find monitor_claude_pc monitor_claude_esp32 libraries/EspLienzo -newer "$d/monitor" -type f -print -quit)" ]; then
    g++ -std=gnu++20 -O2 -w -Imonitor_claude_pc/shim -Imonitor_claude_esp32 -Ilibraries/EspLienzo/src -I"$HOME/Arduino/libraries/ArduinoJson/src" \
        monitor_claude_pc/main.cpp -o "$d/monitor" $(pkg-config --cflags --libs sdl2 openssl libjpeg) -pthread
fi
[ "${1:-}" = --solo-compilar ] || exec "$d/monitor"
