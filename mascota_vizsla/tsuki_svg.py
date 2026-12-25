"""Tsuki en vectores: un solo personaje por piezas, y cada sprite es una pose de esas piezas.
    python3 -I tsuki_svg.py svg/      -> un SVG por cuadro (estado_1..6.svg y cara_*.svg) y svg/hoja.html
Referencia: crudo/modelo.png. Lienzo de cada SVG: 520 x 360."""
import math, os, sys

P, S, L, B, N = "#d97a3a", "#b95c26", "#eb9a5c", "#4a1a10", "#7d3a2c"     # pelaje, sombra, luz, borde, nariz
MOR, MOS, AMB, DOR = "#8b4ff0", "#6a35c4", "#f0a020", "#ffd04a"
BW = 6

def el(t, **k):
    return f"<{t} " + " ".join(f'{a.replace("_", "-")}="{v}"' for a, v in k.items()) + "/>"
def path(d, fill="none", stroke=B, w=None, **k):
    return el("path", d=d, fill=fill, stroke=stroke, stroke_width=BW if w is None else w, stroke_linecap="round", stroke_linejoin="round", **k)
def elip(x, y, a, b, fill, stroke="none", w=None, **k):
    return el("ellipse", cx=x, cy=y, rx=a, ry=b, fill=fill, stroke=stroke, stroke_width=BW if w is None else w, **k)
def g(c, tr=""):
    return f'<g transform="{tr}">{c}</g>' if tr else f"<g>{c}</g>"

def oreja(ang, lado):
    d = "M96 42C62 34 34 78 22 128C12 172 18 236 48 250C78 262 98 232 101 196C104 160 92 120 104 84Z"
    luz = "M62 72C44 96 34 134 33 168C44 132 54 104 74 82Z"
    som = "M96 104C84 140 92 196 74 238C92 228 99 206 100 190C102 160 92 130 100 100Z"
    c = path(d, P) + path(som, S, "none", 0) + path(luz, L, "none", 0)
    c = g(c, f"rotate({ang} 94 58) translate(94 52) scale(.8 .88) translate(-98 -52)")
    return c if lado < 0 else g(c, "translate(340 0) scale(-1 1)")

def ojo(x, y, tipo, mx, my):
    if tipo == "feliz":
        return path(f"M{x-24} {y+8}Q{x} {y-22} {x+24} {y+8}", w=9)
    if tipo == "dormido":
        return path(f"M{x-24} {y+2}Q{x} {y+22} {x+24} {y+2}", w=8)
    if tipo == "x":
        return path(f"M{x-17} {y-17}L{x+17} {y+17}M{x+17} {y-17}L{x-17} {y+17}", w=10)
    if isinstance(tipo, tuple):                    # espiral girada
        pts = [(x + (3 + i * 1.02) * math.cos(i * .5 + tipo[1]), y + (3 + i * 1.02) * math.sin(i * .5 + tipo[1])) for i in range(23)]
        return elip(x, y, 30, 31, "#fff6e8", B) + path("M" + "L".join(f"{a:.1f} {b:.1f}" for a, b in pts), w=6)
    return (elip(x, y, 30, 32, "#ffffff", B) + elip(x + mx, y + my + 1, 24, 26, AMB) + elip(x + mx, y + my + 1, 16, 19, "#3a1410")
            + elip(x + mx - 7, y + my - 10, 9, 9, "#ffffff") + elip(x + mx + 8, y + my + 9, 4.5, 4.5, "#ffffff"))

def boca(tipo):
    if tipo == "abierta":
        return path("M132 176Q170 192 208 176Q206 222 170 224Q134 222 132 176Z", "#5a1512") + elip(170, 210, 20, 11, "#ff8fa0")
    if tipo == "ondulada":
        return path("M138 192Q146 180 154 190T170 190T186 190T202 188", w=6)
    if tipo == "triste":
        return path("M170 172V180M150 198Q170 180 190 198", w=6)
    lengua = path("M180 186Q184 206 198 200Q206 194 198 182Z", "#ff8fa0", w=4) if tipo == "lengua" else ""
    return lengua + path("M170 172V182M170 182Q156 198 142 184M170 182Q184 198 198 184", w=6)

def cabeza(ojos="abierto", bo="normal", cejas=0, oi=0, od=0, mx=0, my=0, burbuja=0):
    c = path("M170 18C222 16 262 52 262 108C262 164 222 214 170 214C118 214 78 164 78 108C78 52 118 16 170 18Z", P)
    c += path("M170 24C150 24 136 30 126 38C150 34 158 60 160 96H180C182 60 190 34 214 38C204 30 190 24 170 24Z", L, "none", 0)
    c += path("M92 150C104 188 136 208 170 208C204 208 236 188 248 150C232 178 208 190 170 190C132 190 108 178 92 150Z", S, "none", 0)
    c += elip(170, 170, 47, 35, L)
    c += boca(bo)
    c += path("M140 146C140 132 154 127 170 127C186 127 200 132 200 146C200 161 182 170 170 170C158 170 140 161 140 146Z", N) + elip(161, 140, 9, 4.5, "#b9786a")
    c += ojo(124, 106, ojos, mx, my) + ojo(216, 106, ojos, mx, my)
    for s in (-1, 1):                              # cejas: + tristes/suplicantes, - concentradas
        x = 170 + s * 48
        c += path(f"M{x - s*18} {62 - cejas}Q{x} {54} {x + s*18} {64 + cejas}", stroke=S, w=8)
    c += oreja(oi, -1) + oreja(od, 1)
    if burbuja:
        c += elip(200 + burbuja, 150 + burbuja * .3, burbuja, burbuja, "#cfeaff", "#5b88b8", 4) + elip(200 + burbuja * .7, 150 - burbuja * .1, burbuja * .25, burbuja * .25, "#ffffff")
    return c

def collar(y=0):
    luna = "M176 {0}A12 12 0 1 0 176 {1}A9 9 0 1 1 176 {0}Z".format(232 + y, 250 + y)
    return (path(f"M124 {202+y}Q170 {222+y} 216 {202+y}V{216+y}Q170 {238+y} 124 {216+y}Z", MOR) + elip(170, 241 + y, 16, 16, MOS, B, 5) + path(luna, DOR, "none", 0))

def cola(a):
    return g(path("M232 316C262 318 284 304 292 276C300 300 288 336 238 336Z", P), f"rotate({a} 236 326)")

def pata(x, y0, y1, ang=0):
    c = path(f"M{x-17} {y0}V{y1-18}Q{x-24} {y1} {x-4} {y1}H{x+6}Q{x+24} {y1} {x+17} {y1-18}V{y0}", P) + path(f"M{x-5} {y1-3}V{y1-12}M{x+6} {y1-3}V{y1-12}", w=4)
    return g(c, f"rotate({ang} {x} {y0})")

def sentada(pi=0, pd=0, a_cola=0, laptop=False):
    c = cola(a_cola)
    c += path("M124 212C108 250 98 290 104 330H236C242 290 232 250 216 212Z", P) + path("M144 226C138 262 144 296 170 304C196 296 202 262 196 226Z", L, "none", 0)
    for s in (-1, 1):
        x = 170 + s * 66
        c += elip(x, 306, 32, 34, P, B) + path(f"M{x-20} 322A32 34 0 0 0 {x+20} 322A40 30 0 0 1 {x-20} 322Z", S, "none", 0) + elip(170 + s * 72, 338, 27, 13, P, B)
    if not laptop:
        c += pata(150, 262, 348, pi) + pata(190, 262, 348, pd)
    return c

def laptop(yi, yd):
    c = path("M88 282H252L244 350H96Z", "#3a3440") + path("M80 350H260", w=10)
    c += path("M178 304A15 15 0 1 0 178 330A11 11 0 1 1 178 304Z", MOR, "none", 0)
    for x, dy in ((132, yi), (208, yd)):
        c += path(f"M{x-17} {284+dy}V{268+dy}Q{x} {248+dy} {x+17} {268+dy}V{284+dy}Q{x} {296+dy} {x-17} {284+dy}Z", P) + path(f"M{x-5} {287+dy}V{279+dy}M{x+6} {287+dy}V{279+dy}", w=4)
    return c

def teclea(i):
    """De frente, con la laptop baja: se ven los brazos, y las patitas suben y golpean por turnos."""
    izq, der = [(0, 1), (0, .55), (.55, 0), (1, 0), (.55, 0), (0, .55)][i]      # altura de cada pata: 0 en las teclas, 1 arriba
    c = sentada(a_cola=[10, 4, -4, -10, -4, 4][i], laptop=True) + collar()
    for sg, h in ((-1, izq), (1, der)):
        y = 300 - 46 * h; x = 214 + 8 * h
        d = f"M210 236Q{240 + 6 * h:.0f} {262 - 14 * h:.0f} {x:.0f} {y:.0f}"
        b = path(d, w=40) + elip(x - 4, y + 2, 23, 19, P, B) + path(d, stroke=P, w=28) + path(f"M{x-11:.0f} {y+15:.0f}v-9M{x+1:.0f} {y+16:.0f}v-9", w=4)
        if not h:                                   # golpe: rayitas a los lados
            b += path("M252 288l15 -11M256 303h18", stroke=DOR, w=6)
        c += g(b, "" if sg > 0 else "translate(340 0) scale(-1 1)")
    c += path("M84 302H256L247 350H93Z", "#3a3440") + path("M76 350H264", w=10)
    c += path("M177 314A13 13 0 1 0 177 337A9.5 9.5 0 1 1 177 314Z", MOR, "none", 0)
    lado = -1 if izq < der else 1                   # mira la pata que golpea
    return c + g(cabeza("abierto", "lengua", -7, 2 * lado, -2 * lado, 5 * lado, 9), f"translate(0 {[0, 3, 0, 0, 3, 0][i]}) rotate({1.5 * lado} 170 200)")

def cuadro(estado, i):
    f = i / 6 * 2 * math.pi; s, c = math.sin(f), math.cos(f)
    if estado == "trabaja":
        return teclea(i)
    if estado == "termino":
        h = [0, -16, -30, -34, -22, -6][i]; v = [10, 34, 56, 62, 44, 20][i]
        cu = g(cola(-28 + 30 * (-1) ** i), "translate(0 -26)")
        cu += path("M126 212C108 246 112 292 134 308Q170 322 206 308C228 292 232 246 214 212Z", P) + path("M146 228C140 262 148 288 170 294C192 288 200 262 194 228Z", L, "none", 0)
        for sg in (-1, 1):
            cu += g(path("M196 292C222 292 238 306 232 320Q222 334 204 322L186 306Z", P), "" if sg > 0 else "translate(340 0) scale(-1 1)")
            brazo = path("M204 238C228 226 250 206 262 190Q282 184 280 206C266 232 238 256 212 262Z", P)
            cu += g(brazo, ("" if sg > 0 else "translate(340 0) scale(-1 1) ") + f"rotate({8*s:.1f} 206 250)")
        return g(cu + collar() + cabeza("feliz", "abierta", 0, v, v), f"translate(0 {h + 26})")
    if estado == "permiso":
        cab = cabeza("abierto", "normal", 10, 5 + 4 * s, 9 + 4 * s, 0, -4)
        brazo = g(path("M182 250C204 236 236 240 256 250Q276 262 266 280Q254 294 240 280C222 274 200 280 188 280Z", P) + path("M258 284V274M248 284V276", w=4), f"rotate({-14 + 12*s:.1f} 188 264)")
        return sentada(a_cola=18 * s).replace(pata(190, 262, 348, 0), "") + collar() + g(cab, f"rotate({5 + 3*c:.1f} 170 200)") + brazo
    if estado == "fallo":
        cab = cabeza(("esp", -f), "ondulada", 12, -4, -4)
        out = sentada(a_cola=35) + collar() + g(cab, f"translate({5*s:.1f} 6) rotate({7*s:.1f} 170 214)")
        for k in range(3):
            a = f / 3 + k * 2 * math.pi / 3; x, y, r = 170 + 104 * math.cos(a), 26 + 15 * math.sin(a), 13
            pts = " ".join(f"{x + (r if j % 2 == 0 else r*.45)*math.sin(j*math.pi/5):.1f},{y - (r if j % 2 == 0 else r*.45)*math.cos(j*math.pi/5):.1f}" for j in range(10))
            out += el("polygon", points=pts, fill=DOR, stroke=B, stroke_width=4, stroke_linejoin="round")
        return out
    if estado == "conecta":                        # arranque: una punta del cable en cada pata; cuadros 1-3 miran a la izquierda y 4-6 a la derecha
        lado, s = (-1, i - 1) if i < 3 else (1, i - 4)
        cu = sentada(a_cola=[8, 0, -8, 8, 0, -8][i], laptop=True) + collar()
        x = {-1: 65, 1: 275}; x[lado] += 5 * s * lado; d = f"M{x[-1]} 262Q170 390 {x[1]} 262"
        for sg in (-1, 1):                         # brazos desde el hombro
            m = f"M{170 + sg * 40} 238Q{170 + sg * 74} 286 {x[sg]} 260"
            cu += path(m, w=40) + path(m, stroke=P, w=28)
        cu += path(d, w=17) + path(d, stroke="#a06bff", w=10)       # el cable; las patitas cierran encima
        for sg in (-1, 1):
            cu += g(elip(0, 0, 21, 19, P, B) + path("M-7 16v-10M6 17v-10", w=4), f"translate({x[sg]} 260) rotate({-18 * sg})")
        return cu + g(cabeza("abierto", "lengua", -7, 4 * s, -4 * s, 9 * lado, 8), f"translate(0 {2 * abs(s)}) rotate({4 * lado} 170 200)")
    # calma: echada, con la cabeza sobre las patas
    r = 3 * s
    cu = path(f"M126 {238-r}C176 {186-r} 292 {196-r} 316 {268-r}C330 318 306 346 262 348H120Z", P) + path("M232 264C262 250 296 272 292 316", stroke=S, w=6)
    cu += path("M250 348C290 350 324 340 322 314C318 326 296 330 250 328Z", P)
    cu += path("M70 330Q58 348 78 350H142Q156 340 142 328Z", P) + path("M150 330Q140 348 160 350H216Q230 340 216 328Z", P)
    return cu + g(cabeza("dormido", "normal", 4, 5, 5, burbuja=14 + 8 * s), f"translate(-6 {134 - r*.6:.1f}) scale(.94)")

CARAS = {"trabaja": dict(ojos="abierto", bo="lengua", cejas=-9, my=6), "termino": dict(ojos="feliz", bo="abierta", oi=10, od=10), "permiso": dict(ojos="abierto", bo="normal", cejas=11, my=-4),
         "fallo": dict(ojos="x", bo="ondulada", cejas=12), "calma": dict(ojos="dormido", bo="normal", cejas=4)}
ESTADOS = ["trabaja", "termino", "permiso", "fallo", "calma"]
POSES = ESTADOS + ["conecta"]

def svg(c):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-90 0 520 360" width="520" height="360">{c}</svg>'

if __name__ == "__main__":
    d = sys.argv[1]; os.makedirs(d, exist_ok=True); hoja = []
    for e in POSES:
        for i in range(6):
            t = svg(cuadro(e, i)); hoja.append(t); open(f"{d}/{e}_{i+1}.svg", "w").write(t)
    BW = 10                                        # caras a 38 px: contorno más grueso
    for e in ESTADOS:
        t = svg(g(cabeza(**CARAS[e]), "translate(0 40)")); hoja.append(t); open(f"{d}/cara_{e}.svg", "w").write(t)
    open(f"{d}/hoja.html", "w").write('<body style="margin:0;width:3120px;font-size:0;line-height:0">' + "".join(hoja))
