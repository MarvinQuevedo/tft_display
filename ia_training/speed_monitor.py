#!/usr/bin/env python3
"""
Monitor en vivo de la velocidad de la mini IA en el ESP32.

Lee el puerto serie SIN reiniciar la placa y muestra, cada segundo:
  - infer : letras/s que calcula el modelo (solo cálculo, sin esperas)
  - gen   : letras/s que realmente genera (se frena si la cola está llena)
  - typed : letras/s que se escriben en la pantalla
  - buf   : letras que el modelo ya tiene listas en la cola (máx 256)
y el texto de cada párrafo cuando termina.

Se reconecta solo si la placa se desconecta o se reinicia. Mientras exista el
archivo /tmp/esp32_upload.lock, suelta el puerto (para poder subir otro programa).

Uso:
  .venv/bin/python speed_monitor.py [--port /dev/cu.usbserial-0001]
"""
import argparse
import os
import re
import sys
import time

import serial

LOCK = "/tmp/esp32_upload.lock"
LOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "runs", "serial_live.log")   # todo lo que llega, con hora
SPD = re.compile(r"\[spd\] up=(\d+)s infer=([\d.]+) gen=([\d.]+) typed=([\d.]+) buf=(\d+) heap=(\d+) tot=(\d+)(?: util=(\d+) turbo=(\d))?")

DIM, BOLD, GREEN, CYAN, YELLOW, RED, RESET = "\033[2m", "\033[1m", "\033[32m", "\033[36m", "\033[33m", "\033[31m", "\033[0m"


def bar(v, vmax, width=30):
    n = int(round(min(v, vmax) / vmax * width)) if vmax else 0
    return "█" * n + "·" * (width - n)


def open_port(port):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr = False   # no tocar EN/IO0: así abrir el puerto no reinicia la placa
    s.rts = False
    s.open()
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="/dev/cu.usbserial-0001")
    args = ap.parse_args()

    best = 0.0
    hist = []
    last_rst = 0.0
    ser = None
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    print(f"{BOLD}Monitor de velocidad · ESP32 tiny-ia{RESET}  ({args.port}, Ctrl+C para salir)\n")
    while True:
        try:
            if os.path.exists(LOCK):
                if ser:
                    ser.close(); ser = None
                    print(f"{YELLOW}… subiendo programa nuevo, puerto liberado{RESET}")
                time.sleep(0.5); continue
            if ser is None:
                if not os.path.exists(args.port):
                    print(f"{DIM}esperando la placa en {args.port}…{RESET}", end="\r"); time.sleep(1); continue
                ser = open_port(args.port)
                time.sleep(0.3); ser.reset_input_buffer()   # descartar restos viejos del puerto
                print(f"{GREEN}conectado{RESET}                                   ")
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", "replace").rstrip()
            with open(LOG, "a") as lf:
                lf.write(f"{time.strftime('%H:%M:%S')} {line}\n")
            m = SPD.search(line)
            if m:
                up, infer, gen, typed, buf, heap, tot, util, turbo = m.groups()
                infer, gen, typed = float(infer), float(gen), float(typed)
                if infer > 0:
                    hist.append(infer); hist[:] = hist[-30:]
                    best = max(best, infer)
                avg = sum(hist) / len(hist) if hist else 0
                print(f"{DIM}{int(up):5d}s{RESET} modelo {BOLD}{CYAN}{infer:6.1f}{RESET} letras/s {bar(infer, 150)} "
                      f"prom30 {avg:5.1f}  máx {best:5.1f} │ uso {int(util or 0):3d}% │ pantalla {typed:5.1f}/s"
                      f"{YELLOW + ' directo' + RESET if turbo == '1' else ''} │ cola {int(buf):3d} │ "
                      f"heap {int(heap)//1024}K")
            elif line.startswith("selftest"):
                ok = "OK" in line
                print(f"{GREEN if ok else RED}{line}{RESET}")
                if "tok/s" in line:
                    hist.clear(); best = 0.0
            elif line.startswith("[cmd]"):
                print(f"{BOLD}{YELLOW}{line}{RESET}")
            elif line.startswith("[gen]"):
                print(f"{DIM}{line}{RESET}")
            elif line.startswith("[par]"):
                print(f"\n{YELLOW}{line}{RESET}")
            elif line.startswith("rst:"):
                if time.time() - last_rst > 5:   # el arranque puede llegar repetido al conectar
                    print(f"{YELLOW}— la placa se reinició —{RESET}")
                last_rst = time.time()
            elif line and not line.startswith(("[", ">", " ", "ets", "configsip", "clk_drv", "mode:", "load:", "entry", "ho ")):
                print(f"  {line}")   # texto del párrafo
        except (serial.SerialException, OSError):
            if ser:
                try: ser.close()
                except Exception: pass
            ser = None
            print(f"{RED}puerto perdido, reintentando…{RESET}")
            time.sleep(1)
        except KeyboardInterrupt:
            print("\nchao")
            return


if __name__ == "__main__":
    main()
