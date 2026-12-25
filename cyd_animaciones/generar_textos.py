"""Genera textos.h: palabras en Barlow Semi Condensed Bold (licencia OFL) como máscaras de 4 bits.
Uso: uvx --with pillow python -I cyd_animaciones/generar_textos.py BarlowSemiCondensed-Bold.ttf cyd_animaciones/textos.h"""
import sys
from PIL import Image, ImageDraw, ImageFont

PALABRAS = [("TERMINO", "Terminó"), ("PERMISO", "Pide permiso"), ("FALLO", "Falló"),
            ("CUOTA", "Cuota al 90%"), ("TRABAJA", "Trabajando"), ("CALMA", "Todo tranquilo")]
fuente = ImageFont.truetype(sys.argv[1], 50)
out = ["// Generado por generar_textos.py: no editar a mano.", "#pragma once", "#include <Arduino.h>",
       "// Texto: ver EspLienzo.h"]
for ident, txt in PALABRAS:
    x0, y0, x1, y1 = fuente.getbbox(txt)
    w, h = (x1 - x0 + 1) & ~1, y1 - y0
    im = Image.new("L", (w, h))
    ImageDraw.Draw(im).text((-x0, -y0), txt, font=fuente, fill=255)
    p = [v * 15 // 255 for v in im.tobytes()]
    b = [p[i] << 4 | p[i + 1] for i in range(0, len(p), 2)]
    out.append(f"static const uint8_t A_{ident}[] PROGMEM = {{{','.join(map(str, b))}}};")
    out.append(f"static const Texto T_{ident} = {{{w}, {h}, A_{ident}}};")
    print(txt, w, h, len(b))
open(sys.argv[2], "w").write("\n".join(out) + "\n")
