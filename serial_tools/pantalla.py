"""Maneja el monitor (placa, versión de PC o las dos) y guarda lo que muestra la pantalla.

    uvx --with pillow --from pyserial python -I serial_tools/pantalla.py [--pc | --ambas] salida.png "V 2" C "D 160 180 160 60 250" 1.5 C
Cada argumento es una orden de monitor_claude_esp32.ino; un número suelto espera esos segundos; C captura; RESET reinicia la placa.
Con --ambas: arriba la placa, abajo la PC, y se imprime qué parte de los píxeles difiere.
"""
import os, struct, subprocess, sys, threading, time
from PIL import Image, ImageChops


class Placa:
    nombre = "placa"

    def __init__(self):
        import serial
        self.s = s = serial.Serial()
        s.port, s.baudrate, s.timeout = "/dev/ttyUSB0", 115200, 0.2
        s.dtr = s.rts = False
        s.open()

    def reset(self):
        self.s.rts = True; time.sleep(.1); self.s.rts = False

    def manda(self, t): self.s.write(t.encode() + b"\n")
    def linea(self): return self.s.readline()

    def bytes(self, n):
        self.s.baudrate = 921600; b = b""; t = time.time()
        while len(b) < n and time.time() - t < 6:
            b += self.s.read(n - len(b))
        self.s.baudrate = 115200; time.sleep(.2); self.s.reset_input_buffer()
        return b


class PC:
    nombre = "pc"

    def __init__(self):
        aqui = os.path.dirname(os.path.abspath(__file__))
        subprocess.run([aqui + "/../monitor_claude_pc/correr.sh", "--solo-compilar"], check=True)
        self.p = subprocess.Popen([os.path.expanduser("~/.cache/monitor-claude-pc/monitor")], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  env={**os.environ, "SDL_VIDEODRIVER": "offscreen", "SDL_AUDIODRIVER": "dummy"})      # las pruebas no suenan
        self.b, self.c = bytearray(), threading.Condition()
        threading.Thread(target=self._lee, daemon=True).start()

    def _lee(self):
        while d := self.p.stdout.read1(65536):
            with self.c:
                self.b += d; self.c.notify()

    def reset(self): pass
    def manda(self, t): self.p.stdin.write(t.encode() + b"\n"); self.p.stdin.flush()

    def linea(self):
        with self.c:
            if not self.c.wait_for(lambda: b"\n" in self.b, .2):
                return b""
            l, _, r = bytes(self.b).partition(b"\n"); self.b[:] = r
            return l

    def bytes(self, n):
        with self.c:
            self.c.wait_for(lambda: len(self.b) >= n, 6)
            r = bytes(self.b[:n]); del self.b[:n]
            return r


def oir(e, seg):
    fin = time.time() + seg
    while time.time() < fin:
        l = e.linea().decode(errors="replace").strip()
        if l == "[captura]":
            return True
        if l.startswith("[") or "Guru" in l or "Backtrace" in l:
            print(f"{e.nombre}: {l}"[:230], flush=True)


def foto(e):
    e.manda("C")
    b = e.bytes(153600) if oir(e, 5) else b""
    if len(b) < 153600:
        print(e.nombre, "captura incompleta", len(b)); return Image.new("RGB", (320, 240), "#f0f")
    im = Image.new("RGB", (320, 240))
    im.putdata([((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31) for p in struct.unpack("<76800H", b)])
    return im


def corre(e, ordenes, fotos):
    for a in ordenes:
        if a == "RESET": e.reset()
        elif a.replace(".", "").isdigit(): oir(e, float(a))
        elif a == "C": fotos.append(foto(e))
        else: e.manda(a); oir(e, .45)


args = sys.argv[1:]
modo = args.pop(0) if args[0].startswith("--") else ""
equipos = [PC()] if modo == "--pc" else [Placa(), PC()] if modo == "--ambas" else [Placa()]
fotos = [[] for _ in equipos]
hilos = [threading.Thread(target=corre, args=(e, args[1:], f)) for e, f in zip(equipos, fotos)]
for h in hilos: h.start()
for h in hilos: h.join()
if len(fotos) == 2:
    for i, (a, b) in enumerate(zip(*fotos)):
        d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 12 else 0)
        print(f"captura {i + 1}: {100 * d.histogram()[255] / 76800:.2f}% distinto", "zona", d.getbbox())
filas = fotos if len(fotos) == 2 else [fotos[0][i:i + 4] for i in range(0, len(fotos[0]), 4)]
if filas and filas[0]:
    h = Image.new("RGB", (len(filas[0]) * 328 - 8, len(filas) * 248 - 8), "#888")
    for y, fila in enumerate(filas):
        for x, im in enumerate(fila): h.paste(im, (x * 328, y * 248))
    h.save(args[0])
if modo: equipos[-1].p.kill()
