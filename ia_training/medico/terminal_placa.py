#!/usr/bin/env python3
"""Pregúntale palabras al glosario de la placa por el puerto serie (sin reiniciarla).

  palabra + Enter  -> definición (en pantalla y aquí)
  Enter solo       -> página siguiente en la pantalla
  ?                -> término al azar
  1..8             -> elegir una sugerencia
Uso: .venv/bin/python medico/terminal_placa.py [--port /dev/cu.usbserial-0001]
"""
import argparse, os, sys, threading, time
import serial

LOCK = "/tmp/esp32_upload.lock"
AM, NEG, TENUE, FIN = "\033[33m", "\033[1m", "\033[2m", "\033[0m"

def lector(ser):
    while True:
        try:
            raw = ser.readline()
        except Exception:
            return
        if not raw:
            continue
        l = raw.decode("utf-8", "replace").rstrip()
        if l.startswith("[def] "): print(f"\n{NEG}{l[6:]}{FIN}")
        elif l.startswith("── "): print(f"{AM}{l}{FIN}")
        elif l.startswith(("[fin]", "[sug]")): print(TENUE + "─" * 40 + FIN if l == "[fin]" else "", end="\n" if l == "[fin]" else "")
        elif l.startswith(("[busca]", "glosario:", "web:")): print(f"{TENUE}{l}{FIN}")
        elif l.startswith(("ets ", "rst:", "configsip", "clk_drv", "mode:", "load:", "entry", "ho ")): pass
        else: print(l)
        print("palabra> ", end="", flush=True)

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--port", default="/dev/cu.usbserial-0001")
    a = ap.parse_args()
    while os.path.exists(LOCK): time.sleep(0.5)
    ser = serial.Serial(); ser.port, ser.baudrate, ser.timeout = a.port, 115200, 0.2
    ser.dtr = ser.rts = False
    ser.open(); time.sleep(0.2); ser.reset_input_buffer()
    threading.Thread(target=lector, args=(ser,), daemon=True).start()
    print(f"{NEG}Glosario médico en la placa{FIN} — escribe una palabra (Ctrl+C para salir)")
    try:
        while True:
            q = input("palabra> ")
            ser.write((q + "\n").encode("utf-8"))
    except (EOFError, KeyboardInterrupt):
        print("\nchao")

if __name__ == "__main__":
    main()
