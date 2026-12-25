#!/usr/bin/env python3
"""
Manda comandos a la placa por el puerto serie y muestra la respuesta.

    uvx --from pyserial python -I serial_tools/placa_cmd.py --reset            # solo ver el arranque
    uvx --from pyserial python -I serial_tools/placa_cmd.py diag
    uvx --from pyserial python -I serial_tools/placa_cmd.py "formatear SI" --timeout 600

Cada comando espera hasta que la placa contesta "OK" (o hasta --timeout segundos).
"""
import argparse
import sys
import time

import serial


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("comandos", nargs="*")
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--reset", action="store_true", help="reinicia la placa y muestra el arranque")
    ap.add_argument("--arranque", type=float, default=6.0, help="segundos de arranque a mostrar")
    ap.add_argument("--timeout", type=float, default=30.0)
    a = ap.parse_args()

    s = serial.Serial(a.port, a.baud, timeout=0.2)
    if a.reset:
        s.dtr = False
        s.rts = True
        time.sleep(0.1)
        s.rts = False
        fin = time.time() + a.arranque
        while time.time() < fin:
            sys.stdout.write(s.read(4096).decode("latin1"))
            sys.stdout.flush()
    else:
        time.sleep(0.2)
        s.reset_input_buffer()

    for cmd in a.comandos:
        s.write((cmd + "\n").encode())
        fin = time.time() + a.timeout
        buf = ""
        while time.time() < fin:
            chunk = s.read(4096).decode("latin1")
            if chunk:
                sys.stdout.write(chunk)
                sys.stdout.flush()
                buf += chunk
                if "\nOK" in buf or buf.startswith("OK"):
                    break
        else:
            print(f"\n[timeout esperando respuesta a: {cmd}]")
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
