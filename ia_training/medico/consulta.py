#!/usr/bin/env python3
"""Prueba en el Mac la misma búsqueda que hace el ESP32 sobre glosario.bin.

Uso: python consulta.py [glosario.bin] palabra...      (sin palabras: modo interactivo)
"""
import os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from empaquetar import normal

class Glosario:
    def __init__(self, fn):
        b = open(fn, "rb").read()
        self.n, self.nk, self.nb, lks, ld, self.maxraw, _, _ = struct.unpack_from("<8I", b, 0)
        p = 32
        self.keyoff = struct.unpack_from(f"<{self.nk}I", b, p); p += 4 * self.nk
        self.keyent = struct.unpack_from(f"<{self.nk}H", b, p); p += 2 * self.nk
        self.entblk = struct.unpack_from(f"<{self.n}H", b, p); p += 2 * self.n
        self.entoff = struct.unpack_from(f"<{self.n}H", b, p); p += 2 * self.n
        self.blkoff = struct.unpack_from(f"<{self.nb + 1}I", b, p); p += 4 * (self.nb + 1)
        self.keystr = b[p:p + lks]; p += lks
        self.data = b[p:p + ld]

    def clave(self, i):
        o = self.keyoff[i]
        return self.keystr[o:self.keystr.index(b"\0", o)].decode()

    def lower_bound(self, q):
        lo, hi = 0, self.nk
        while lo < hi:
            m = (lo + hi) // 2
            if self.clave(m) < q: lo = m + 1
            else: hi = m
        return lo

    def exacta(self, q):
        i = self.lower_bound(q)
        return self.keyent[i] if i < self.nk and self.clave(i) == q else None

    def entrada(self, e):
        bk = self.entblk[e]
        raw = zlib.decompress(self.data[self.blkoff[bk]:self.blkoff[bk + 1]], -15)
        o = self.entoff[e]
        t_fin = raw.index(b"\0", o); d_fin = raw.index(b"\0", t_fin + 1)
        return raw[o:t_fin].decode("cp437"), raw[t_fin + 1:d_fin].decode("cp437")

    def buscar(self, texto, maxsug=8):
        """-> (entrada o None, [sugerencias (clave, entrada)])"""
        q = normal(texto)
        if not q:
            return None, []
        variantes = [q, q + "s", q + "es"]
        if q.endswith("es"): variantes.append(q[:-2])
        if q.endswith("s"): variantes.append(q[:-1])
        for v in variantes:
            e = self.exacta(v)
            if e is not None:
                return e, []
        sug, vistas = [], set()
        def add(i):
            e = self.keyent[i]
            if e not in vistas:
                vistas.add(e); sug.append((self.clave(i), e))
        i = self.lower_bound(q)                       # 1) empieza por...
        while i < self.nk and len(sug) < maxsug and self.clave(i).startswith(q):
            add(i); i += 1
        if len(sug) < maxsug:                         # 2) contiene la palabra
            for i in range(self.nk):
                k = self.clave(i)
                if (" " + q) in (" " + k):
                    add(i)
                    if len(sug) >= maxsug: break
        if not sug:                                   # 3) parecida (errores de tecleo)
            mejores = []
            for i in range(self.nk):
                k = self.clave(i)
                if abs(len(k) - len(q)) <= 2:
                    d = lev(q, k, 2)
                    if d <= 2: mejores.append((d, i))
            for _, i in sorted(mejores)[:maxsug]:
                add(i)
        return None, sug

def lev(a, b, tope):
    prev = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        cur = [i] + [0] * len(b)
        for j, cb in enumerate(b, 1):
            cur[j] = min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (ca != cb))
        if min(cur) > tope: return tope + 1
        prev = cur
    return prev[-1]

def mostrar(g, palabra):
    e, sug = g.buscar(palabra)
    if e is None and len(sug) == 1:
        e = sug[0][1]
    if e is not None:
        t, d = g.entrada(e)
        print(f"\n\033[1m{t}\033[0m")
        print(d.replace("\x01", "\n\033[33m── ").replace("\n\033[33m── ", "\n\033[33m── ", 1) + "\033[0m")
    elif sug:
        print("¿Quisiste decir?: " + " · ".join(k for k, _ in sug))
    else:
        print("sin resultados")

if __name__ == "__main__":
    args = sys.argv[1:]
    fn = args.pop(0) if args and args[0].endswith(".bin") else os.path.join(os.path.dirname(__file__), "..", "data", "medico", "glosario.bin")
    g = Glosario(fn)
    print(f"{g.n} entradas, {g.nk} claves")
    if args:
        for a in args: mostrar(g, a)
    else:
        while True:
            try: mostrar(g, input("\npalabra> "))
            except (EOFError, KeyboardInterrupt): break
