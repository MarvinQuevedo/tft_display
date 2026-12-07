#!/usr/bin/env python3
"""Une las fuentes (JSONL) en un glosario y lo empaqueta para el ESP32.

Formato (todo en flash):
  claves normalizadas ordenadas (término + alias) -> nº de entrada
  entradas agrupadas en bloques de ~8 KB, cada bloque comprimido con deflate crudo (tinfl de la ROM)
  cada entrada en su bloque: título CP437 \\0 texto CP437 \\0 ; en el texto, \\x01Fuente\\n abre cada sección

Uso: python -I empaquetar.py <salida.h> <salida.bin> fuente1.jsonl [fuente2.jsonl ...]
  (salida.bin = el mismo contenido, para probar la búsqueda en el Mac con consulta.py)
"""
import json, re, struct, sys, unicodedata, zlib

ORDEN = {"Wikcionario": 0, "MedlinePlus": 1, "Wikipedia": 2}
MAXDEF = {"Wikcionario": 1500, "MedlinePlus": 1600, "Wikipedia": 1200}
BLOQUE = 8192
MAXENT = 4000

def normal(s):
    s = unicodedata.normalize("NFD", s.lower())
    s = "".join(c for c in s if unicodedata.category(c) != "Mn")
    s = re.sub(r"[^a-z0-9]+", " ", s)
    return s.strip()

REEMP = {"Á": "A", "Í": "I", "Ó": "O", "Ú": "U", "À": "A", "È": "E", "Ì": "I", "Ò": "O", "Ù": "U",
         "“": '"', "”": '"', "„": '"', "‘": "'", "’": "'", "´": "'", "–": "-", "—": "-", "‐": "-", "−": "-",
         "…": "...", " ": " ", " ": " ", "​": "", "×": "x", "≥": ">=", "≤": "<=", "→": "->",
         "®": "(R)", "©": "(C)", "™": "(TM)", "ã": "a", "õ": "o", "ç": "c", "Ç": "C", "β": "ß", "μ": "µ",
         "₂": "2", "₁": "1", "₃": "3", "³": "3", "¹": "1"}

def cp437(s):
    s = "".join(REEMP.get(c, c) for c in s)
    out = s.encode("cp437", errors="replace")
    return out.replace(b"\x00", b"")

def recortar(t, n):
    if len(t) <= n:
        return t
    corte = t[:n]
    p = max(corte.rfind(". "), corte.rfind(".\n"))
    return (corte[:p + 1] if p > n * 0.5 else corte.rsplit(" ", 1)[0] + "...").strip()

def main(out_h, out_bin, *fuentes):
    ent = {}       # clave normal del título -> {"titulo", "secs": {fuente: def}, "alias": set}
    for fn in fuentes:
        for linea in open(fn):
            r = json.loads(linea)
            k = normal(r["termino"])
            if not k:
                continue
            e = ent.setdefault(k, {"titulo": r["termino"], "secs": {}, "alias": set()})
            if r["fuente"] not in e["secs"]:
                e["secs"][r["fuente"]] = recortar(r["def"].strip(), MAXDEF.get(r["fuente"], 1200))
            if ORDEN.get(r["fuente"], 9) < min(ORDEN.get(f, 9) for f in e["secs"]) or r["termino"][:1].isupper():
                pass
            e["alias"].update(a for a in r.get("alias", []) if a)
    claves = sorted(ent)
    # mayúscula inicial al título
    blobs = []
    for k in claves:
        e = ent[k]
        t = e["titulo"]; t = t[:1].upper() + t[1:]
        texto = "\n".join(f"\x01{f}\n{d}" for f, d in sorted(e["secs"].items(), key=lambda x: ORDEN.get(x[0], 9)))
        b = cp437(t)[:60] + b"\0" + cp437(texto)[:MAXENT] + b"\0"
        blobs.append(b)
    # bloques
    bloques, ent_blk, ent_off = [], [], []
    actual = b""
    for b in blobs:
        if actual and len(actual) + len(b) > BLOQUE:
            bloques.append(actual); actual = b""
        ent_blk.append(len(bloques)); ent_off.append(len(actual))
        actual += b
    if actual:
        bloques.append(actual)
    comp = []
    for b in bloques:
        c = zlib.compressobj(9, zlib.DEFLATED, -15, 9); comp.append(c.compress(b) + c.flush())
    blk_off = [0]
    for c in comp:
        blk_off.append(blk_off[-1] + len(c))
    data = b"".join(comp)
    # índice de claves: título + alias (si el alias no choca con otro título)
    idx = {}
    for i, k in enumerate(claves):
        idx.setdefault(k, i)
    for i, k in enumerate(claves):
        for a in ent[k]["alias"]:
            na = normal(a)
            if na and na not in idx:
                idx[na] = i
    kl = sorted(idx)
    keystr = b""; keyoff = []
    for k in kl:
        keyoff.append(len(keystr)); keystr += k.encode("ascii") + b"\0"
    keyent = [idx[k] for k in kl]
    maxraw = max(len(b) for b in bloques)

    # binario para el Mac
    with open(out_bin, "wb") as f:
        hdr = struct.pack("<8I", len(claves), len(kl), len(bloques), len(keystr), len(data), maxraw, 0, 0)
        f.write(hdr + struct.pack(f"<{len(kl)}I", *keyoff) + struct.pack(f"<{len(kl)}H", *keyent)
                + struct.pack(f"<{len(claves)}H", *ent_blk) + struct.pack(f"<{len(claves)}H", *ent_off)
                + struct.pack(f"<{len(bloques)+1}I", *blk_off) + keystr + data)

    def arr(tipo, nombre, vals, por=16):
        filas = [", ".join(str(v) for v in vals[i:i + por]) for i in range(0, len(vals), por)]
        return f"static const {tipo} {nombre}[{len(vals)}] = {{\n" + ",\n".join(filas) + "\n};\n"
    def bytes_arr(nombre, b):
        filas = [",".join(str(x) for x in b[i:i + 40]) for i in range(0, len(b), 40)]
        return f"static const uint8_t {nombre}[{len(b)}] = {{\n" + ",\n".join(filas) + "\n};\n"
    fuentes_txt = ", ".join(sorted({f for e in ent.values() for f in e["secs"]}, key=lambda x: ORDEN.get(x, 9)))
    with open(out_h, "w") as f:
        f.write("// GENERADO por ia_training/medico/empaquetar.py — no editar a mano.\n")
        f.write(f"// Fuentes: {fuentes_txt} (MedlinePlus: dominio público NLM; Wikcionario/Wikipedia: CC BY-SA 4.0)\n")
        f.write("#pragma once\n#include <stdint.h>\n")
        f.write(f"#define GL_NENT {len(claves)}\n#define GL_NKEYS {len(kl)}\n#define GL_NBLK {len(bloques)}\n#define GL_MAXRAW {maxraw}\n")
        f.write(f'#define GL_FUENTES "{fuentes_txt}"\n')
        f.write(arr("uint32_t", "GL_KEYOFF", keyoff))
        f.write(arr("uint16_t", "GL_KEYENT", keyent))
        f.write(arr("uint16_t", "GL_ENTBLK", ent_blk))
        f.write(arr("uint16_t", "GL_ENTOFF", ent_off))
        f.write(arr("uint32_t", "GL_BLKOFF", blk_off))
        f.write("static const char GL_KEYSTR[] = {\n" + ",\n".join(
            ",".join(str(x) for x in keystr[i:i + 40]) for i in range(0, len(keystr), 40)) + "\n};\n")
        f.write(bytes_arr("GL_DATA", data))
        tabla = [ord(bytes([b]).decode("cp437")) for b in range(128, 256)]
        f.write(arr("uint16_t", "GL_CP437_UNI", tabla))   # CP437 0x80..0xFF -> Unicode (para la web)
    raw = sum(len(b) for b in bloques)
    print(f"{len(claves)} entradas, {len(kl)} claves, {len(bloques)} bloques; texto {raw/1e6:.2f} MB -> "
          f"comprimido {len(data)/1e6:.2f} MB ({len(data)/raw:.0%}); índice {(len(keystr)+6*len(kl)+4*len(claves))/1e3:.0f} KB; "
          f"bloque máx {maxraw} B")

if __name__ == "__main__":
    main(*sys.argv[1:])
