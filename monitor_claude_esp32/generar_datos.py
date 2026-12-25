"""Genera tsuki.h (sprites) y letras.h (fuentes) para el monitor.
  uvx --with pillow python -I monitor_claude_esp32/generar_datos.py <hojas> <carpeta con BarlowSemiCondensed-*.ttf> monitor_claude_esp32
<hojas>: "-" para hacer solo las letras; o la carpeta con las hojas de Codex, o el PNG transparente de mascota_vizsla/svg/hoja.html (6 columnas de 520x360).
Sprites: paleta de 128 colores con opacidad, 1 byte por pixel. Las fuentes Barlow tienen licencia OFL."""
import colorsys, sys
from PIL import Image, ImageDraw, ImageFont

CRUDO, FUENTES, SALE = sys.argv[1:4]
MORADO = 0.755                                   # tono del collar de Tsuki

LATIN = "".join(chr(c) for c in [*range(32, 127), *range(161, 256)])
f = ["// Generado por generar_datos.py: Barlow Semi Condensed (OFL), 4 bits por pixel.", "#pragma once", "#include <Arduino.h>",
     "struct Glifo { uint32_t o; uint8_t w, h; int8_t x, y; uint8_t av; };",
     "struct Fuente { const Glifo* g; const uint8_t* a; uint8_t alto; const char* solo; };   // solo: si no es Latin-1 completa"]
for nombre, peso, tam, letras in (("F13", "Medium", 13, LATIN), ("F16", "SemiBold", 16, LATIN), ("F18", "Bold", 18, LATIN), ("F20", "SemiBold", 20, LATIN), ("F24", "SemiBold", 24, LATIN), ("F36", "Bold", 36, LATIN), ("F60", "Bold", 60, "0123456789:")):
    tt = ImageFont.truetype(f"{FUENTES}/BarlowSemiCondensed-{peso}.ttf", tam); datos = []; gs = []
    for c in letras:
        x0, y0, x1, y1 = tt.getbbox(c, anchor="ls"); w, h = max(0, x1 - x0), max(0, y1 - y0); o = len(datos)
        if w and h:
            im = Image.new("L", (w, h)); ImageDraw.Draw(im).text((-x0, -y0), c, font=tt, fill=255, anchor="ls")
            p = [v * 15 // 255 for v in im.tobytes()] + [0]
            datos += [p[i] << 4 | p[i + 1] for i in range(0, w * h, 2)]
        gs.append(f"{{{o},{w},{h},{x0},{y0},{round(tt.getlength(c))}}}")
    f += [f"static const uint8_t A_{nombre}[] PROGMEM = {{{','.join(map(str, datos))}}};", f"static const Glifo G_{nombre}[] PROGMEM = {{{','.join(gs)}}};",
          f"static const Fuente {nombre} = {{G_{nombre}, A_{nombre}, {tam}, {'nullptr' if letras is LATIN else chr(34) + letras + chr(34)}}};"]
    print(nombre, len(datos) // 1024, "KB")
open(f"{SALE}/letras.h", "w").write("\n".join(f) + "\n")
if CRUDO == "-":
    sys.exit()                                   # solo las letras

def pixel(r, g, b):
    """Verde de fondo -> transparente; collar turquesa -> morado."""
    exceso = g - max(r, b)
    a = max(0, min(255, int(255 - (exceso - 25) * 255 / 130))) if exceso > 25 else 255
    if a == 0:
        return (0, 0, 0, 0)
    if exceso > 0 and not (b > r + 30):
        g = max(r, b)                            # quita el reflejo verde del borde
    h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
    if 0.44 < h < 0.62 and s > 0.3 and v > 0.2:
        r, g, b = (int(c * 255) for c in colorsys.hsv_to_rgb(MORADO, min(1, s * 0.85), min(1, v * 1.02)))
    return (r, g, b, a)

def limpiar(n):
    im = Image.open(f"{CRUDO}/{n}.png").convert("RGB")
    cache = {}
    out = Image.new("RGBA", im.size)
    out.putdata([cache.get(p) or cache.setdefault(p, pixel(*p)) for p in im.getdata()])
    return out

VECTOR = CRUDO.endswith(".png")
FILAS = ["trabaja", "termino", "permiso", "fallo", "calma", "conecta", "cara"]

def celdas(n, k):
    if VECTOR:
        im = Image.open(CRUDO).convert("RGBA"); w, h = im.width // 6, im.height // len(FILAS); f = FILAS.index(n)
        return [im.crop((i * w, f * h, i * w + w, f * h + h)) for i in range(k)]
    im = limpiar(n); w, h = im.width // 3, im.height // 2
    return [im.crop((i % 3 * w, i // 3 * h, i % 3 * w + w, i // 3 * h + h)) for i in range(k)]

def caja(cs):
    bs = [c.getchannel("A").point(lambda v: 255 if v > 40 else 0).getbbox() for c in cs]
    return min(b[0] for b in bs), min(b[1] for b in bs), max(b[2] for b in bs), max(b[3] for b in bs)

def anclar(cs, salta):
    """Quita el temblor: mismas patas en todos los cuadros (si salta, solo se centra a lo ancho)."""
    if VECTOR:
        return cs                                # los vectores ya vienen alineados
    ref, out = None, []
    for c in cs:
        m = c.getchannel("A").point(lambda v: 255 if v > 40 else 0); b = m.getbbox(); alto = b[3] - b[1]
        pies = m.crop((0, b[3] - alto // 5, c.width, b[3])).getbbox()
        p = ((pies[0] + pies[2]) // 2, b[3]); ref = ref or p
        n = Image.new("RGBA", c.size); n.paste(c, (ref[0] - p[0], 0 if salta else ref[1] - p[1])); out.append(n)
    return out

def escalar(c, tam):
    # con alfa premultiplicado para que el borde no se ensucie
    p = c.convert("RGBa").resize(tam, Image.LANCZOS)
    return p.convert("RGBA")

out = ["// Generado por generar_datos.py: no editar a mano. Mascota: Tsuki.", "#pragma once", "#include <Arduino.h>",
       "struct Sprite { int16_t w, h, n; const uint32_t* pal; const uint8_t* px; };   // pal: 0xAARRGGBB"]
total = 0; muestra = []
def emitir(nombre, cuadros):
    global total
    w, h = cuadros[0].size
    tira = Image.new("RGBA", (w, h * len(cuadros)))
    for i, c in enumerate(cuadros): tira.paste(c, (0, i * h))
    q = tira.quantize(128, method=Image.Quantize.FASTOCTREE)
    pal = q.getpalette("RGBA"); pal += [0] * (512 - len(pal))
    cols = [f"0x{pal[i+3]:02X}{pal[i]:02X}{pal[i+1]:02X}{pal[i+2]:02X}" for i in range(0, 512, 4)]
    d = q.tobytes(); total += len(d)
    out.append(f"static const uint32_t P_{nombre}[128] PROGMEM = {{{','.join(cols)}}};")
    out.append(f"static const uint8_t D_{nombre}[] PROGMEM = {{{','.join(map(str, d))}}};")
    out.append(f"static const Sprite S_{nombre} = {{{w}, {h}, {len(cuadros)}, P_{nombre}, D_{nombre}}};")
    print(nombre, w, h, len(cuadros)); muestra.append(q.convert("RGBA").crop((0, 0, w, h * len(cuadros))))

for n in ("trabaja", "termino", "permiso", "fallo", "calma", "conecta"):
    cs = anclar(celdas(n, 6), n == "termino"); b = caja(cs); cs = [c.crop(b) for c in cs]; w, h = cs[0].size
    for suf, mw, mh in (("", 104, 98), ("_G", 230, 172)):
        if not suf and n == "conecta":
            continue                              # solo sale en grande, al arrancar
        if suf and n == "calma":
            mw = 172                              # dormida, más chica: junto al reloj de la pantalla principal
        k = min(mw / w, mh / h); tam = (max(1, round(w * k)), max(1, round(h * k)))
        emitir(n.upper() + suf, [escalar(c, tam) for c in cs])
cs = celdas("cara", 5); b = caja(cs); k = min(38 / (b[2] - b[0]), 38 / (b[3] - b[1]))
emitir("CARA", [escalar(c.crop(b), (round((b[2] - b[0]) * k), round((b[3] - b[1]) * k))) for c in cs])
open(f"{SALE}/tsuki.h", "w").write("\n".join(out) + "\n")
print("sprites KB", total // 1024)

W = max(m.width for m in muestra) * len(muestra); hoja = Image.new("RGB", (sum(m.width + 8 for m in muestra), max(m.height for m in muestra)), "#35c9b6"); x = 0
for m in muestra: hoja.paste(m, (x, 0), m); x += m.width + 8
if len(sys.argv) > 4: hoja.save(sys.argv[4])
