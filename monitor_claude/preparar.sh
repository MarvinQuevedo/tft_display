#!/usr/bin/env bash
# Crea la CA propia, el certificado del servidor y el token en ~/.config/monitor-claude (fuera del repo).
#   monitor_claude/preparar.sh 192.168.1.50
set -euo pipefail
ip="${1:?uso: preparar.sh <IP de este equipo en la red local>}"
d="$HOME/.config/monitor-claude"; umask 077; mkdir -p "$d"; cd "$d"
if [[ ! -f ca.key ]]; then
    openssl ecparam -name prime256v1 -genkey -noout -out ca.key
    openssl req -x509 -new -key ca.key -sha256 -days 3650 -subj "/CN=Monitor Claude CA" \
        -addext "basicConstraints=critical,CA:TRUE,pathlen:0" -addext "keyUsage=critical,keyCertSign,cRLSign" -out ca.crt
fi
openssl ecparam -name prime256v1 -genkey -noout -out servidor.key
openssl req -new -key servidor.key -subj "/CN=$ip" -out servidor.csr
openssl x509 -req -in servidor.csr -CA ca.crt -CAkey ca.key -CAcreateserial -sha256 -days 3650 -out servidor.crt \
    -extfile <(printf 'subjectAltName=IP:%s,DNS:%s.local\nbasicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\nkeyUsage=digitalSignature\n' "$ip" "$(uname -n)") 2>/dev/null
rm -f servidor.csr
[[ -f token ]] || openssl rand -hex 32 > token
[[ -f config.json ]] || printf '{"ip": "%s", "remotas": {}, "aviso_desde_segundos": 120}\n' "$ip" > config.json
openssl verify -CAfile ca.crt servidor.crt
