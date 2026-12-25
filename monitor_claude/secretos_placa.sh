#!/usr/bin/env bash
# Crea monitor_claude_esp32/secrets.h (ignorado por git): WiFi del reloj + IP, token y CA del servidor.
set -euo pipefail
cd "$(dirname "$0")/.."; c="$HOME/.config/monitor-claude"; s=monitor_claude_esp32/secrets.h; umask 077
{ echo "#pragma once"; grep -E '^#define WIFI_(SSID|PASS)' tft_clock_esp32/secrets.h
  echo "#define SERVIDOR_IP \"$(python3 -I -c "import json;print(json.load(open('$c/config.json'))['ip'])")\""
  echo "#define SERVIDOR_TOKEN \"$(cat "$c/token")\""
  echo "static const char SERVIDOR_CA[] = R\"PEM("; cat "$c/ca.crt"; echo ")PEM\";"; } > "$s"
git check-ignore -q "$s" && echo "creado $s (ignorado por git)"
