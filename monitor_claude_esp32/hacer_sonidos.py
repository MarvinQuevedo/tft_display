"""Genera sonidos_datos.h: paquetes de sonidos reales de 8 bits a 22050 Hz.
  python3 -I monitor_claude_esp32/hacer_sonidos.py <carpeta de la biblioteca (con sonido.db)> monitor_claude_esp32 [carpeta para WAV de muestra]
Todos son de Freesound con licencia CC0 (dominio público); el número es su id: https://freesound.org/s/<id>/"""
import array, os, sqlite3, subprocess, sys, wave

BIB, SALE = sys.argv[1:3]
TASA = 22050
# t terminó · p te necesita · f falló · e enviada · c conectado
PAQUETES = {
    "Cristal": {"t": 456965, "p": 814938, "f": 335906, "e": 536748, "c": 399315},
    "Suave": {"t": 325805, "p": 235911, "f": 242503, "e": 253887, "c": 456161},
    "Juego": {"t": 242501, "p": 162464, "f": 476177, "e": 171697, "c": 368651},
    "Tsuki": {"t": 420449, "p": 277058, "f": 350593, "e": 445974, "c": 420447},
}
COMUNES = {"d": 320181, "k": 371274}               # sin la PC, toque

def ocho(m):
    """16 -> 8 bits; el error pasa a la muestra siguiente para que las colas suaves no raspen."""
    resto = 0; out = bytearray()
    for x in m:
        v = x / 256 + resto; o = max(-127, min(127, round(v))); resto = v - o; out.append(o & 255)
    return out

db = sqlite3.connect(f"file:{BIB}/sonido.db?mode=ro", uri=True)
def leer(i):
    arch, lic, tit, autor = db.execute("select archivo, licencia, titulo, autor from efectos where clave=?", (f"efecto_{i}",)).fetchone()
    assert lic == "CC0", (i, lic)
    # sin silencios al inicio ni al final, sin graves que la bocina no da, 2,4 s como máximo
    f = f"aresample={TASA},highpass=f=220,acompressor=threshold=-20dB:ratio=3:attack=3:release=80"
    r = subprocess.run(["ffmpeg", "-v", "error", "-i", f"{BIB}/{arch}", "-af", f, "-ac", "1", "-ar", str(TASA), "-f", "s16le", "-"], capture_output=True, check=True).stdout
    a = array.array("h", r); pico = max(map(abs, a)); suena = [j for j, v in enumerate(a) if abs(v) > pico * .012]     # -38 dB del pico
    a = a[max(0, suena[0] - 40):min(suena[-1] + 200, suena[0] + int(2.4 * TASA))]; n = len(a); fin = min(n, TASA // 8 if n > TASA // 3 else TASA // 50)
    a = array.array("h", (int(v * 30000 / pico * min(1, (n - j) / fin)) for j, v in enumerate(a)))
    return a, f"{tit} - {autor}"

datos = bytearray(); indice = {}; creditos = []
def meter(i):
    if i not in indice:
        a, cr = leer(i); indice[i] = (len(datos), len(a), a); datos.extend(ocho(a)); creditos.append(f"//   {i}: {cr.encode('ascii', 'replace').decode()}")
    return indice[i]
filas = []
for n, p in PAQUETES.items():
    filas.append(f'    {{"{n}", {{' + ", ".join("{%d, %d}" % meter(i)[:2] for i in p.values()) + "}},")
    if len(sys.argv) > 3:
        os.makedirs(sys.argv[3], exist_ok=True)
        with wave.open(f"{sys.argv[3]}/{n.lower()}.wav", "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(TASA)
            for i in p.values(): w.writeframes(indice[i][2].tobytes() + bytes(TASA))
    print(n, " ".join(f"{k}:{indice[i][1] / TASA:.2f}s" for k, i in p.items()))
com = ", ".join("{%d, %d}" % meter(i)[:2] for i in COMUNES.values())
renglones = ",\n".join(",".join(str(v - 256 if v > 127 else v) for v in datos[i:i + 400]) for i in range(0, len(datos), 400))
assert len(datos) == max(o + n for o, n, _ in indice.values())
open(f"{SALE}/sonidos_datos.h", "w").write("\n".join([
    "// Generado por hacer_sonidos.py: no editar a mano. Sonidos de Freesound en CC0 (dominio publico):", *creditos, "#pragma once", "#include <Arduino.h>",
    "struct Clip { uint32_t o, n; };                      // byte de inicio y cantidad de muestras",
    'struct Paquete { const char* n; Clip c[5]; };       // en el orden "tpfec"',
    f"static const int TASA = {TASA};",
    "static const Paquete PAQUETES[] = {", *filas, "};", f"static const Clip COMUNES[2] = {{{com}}};         // d, k",
    f"static const int8_t SONIDOS[] PROGMEM = {{{renglones}}};"]) + "\n")
print(len(datos) // 1024, "KB en total")
