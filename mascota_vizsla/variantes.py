"""Cinco variantes de cada estado, con las piezas de tsuki_svg.py. La 0 es la pose de siempre.
    python3 variantes.py --hojas svg/  -> una hoja por estado, para hacer_sprites.sh
    python3 variantes.py salida.html   -> una hoja por cuadro (6 hojas de 5 x 5) para revisarlas"""
import math, sys
import tsuki_svg as T
from tsuki_svg import P, S, L, B, N, MOR, MOS, DOR, el, path, elip, g, cabeza, collar, cola, sentada, cuadro

BL, GR, OSC, AZ, VE, RO = "#ffffff", "#cfc8d8", "#3a3440", "#1f5fd0", "#35c9b6", "#e5484d"

def onda(i, fase=0.0): return math.sin(i / 6 * 2 * math.pi + fase)
def mano(sg, x, y, xc=None, yc=None):
    """Brazo de frente desde el hombro hasta (x, y), medido en el lado derecho; sg = -1 lo refleja."""
    xc, yc = 246 if xc is None else xc, (236 + y) / 2 if yc is None else yc
    d = f"M210 236Q{xc:.0f} {yc:.0f} {x:.0f} {y:.0f}"
    c = path(d, w=40) + elip(x, y + 2, 22, 19, P, B) + path(d, stroke=P, w=28) + path(f"M{x-6:.0f} {y+15:.0f}v-8M{x+6:.0f} {y+15:.0f}v-8", w=4)
    return g(c, "" if sg > 0 else "translate(340 0) scale(-1 1)")
def manita(sg, x, y, rot=0):
    """Solo la pata, para agarrar el borde de algo que tapa el brazo."""
    return g(g(elip(0, 0, 20, 18, P, B) + path("M-6 15v-9M6 15v-9", w=4), f"translate({x} {y}) rotate({rot})"), "" if sg > 0 else "translate(340 0) scale(-1 1)")
def cuerpo(a=0): return sentada(a_cola=a, laptop=True) + collar()
def testa(c, dy=0.0, rot=0.0): return g(c, f"translate(0 {dy:.1f}) rotate({rot:.1f} 170 200)")
def baja(c, k=.86): return g(c, f"translate({170 * (1 - k):.1f} {350 * (1 - k):.1f}) scale({k})")      # deja sitio arriba para sombreros y demás
def poli(pts, f, w=5): return el("polygon", points=" ".join(f"{x:.1f},{y:.1f}" for x, y in pts), fill=f, stroke=B, stroke_width=w, stroke_linejoin="round")
def zeta(x, y, t, c="#8fb7ff"): return path(f"M{x-t} {y-t}H{x+t}L{x-t} {y+t}H{x+t}", stroke=c, w=t * .75)
def hueso(x, y, r=0, k=1.0):
    d = "M-34 -9C-44 -30 -68 -16 -56 0C-68 16 -44 30 -34 9H34C44 30 68 16 56 0C68 -16 44 -30 34 -9Z"
    return g(path(d, "#fff6e8"), f"translate({x} {y}) rotate({r}) scale({k})")

# ── trabajando
def libro(i):
    m = [-10, -4, 4, 10, 4, -4][i]
    c = cuerpo(8 * onda(i)) + mano(-1, 256, 300, 262, 236) + mano(1, 256, 300, 262, 236) + testa(cabeza("abierto", "normal", -5, mx=m, my=11), 2)
    c += path("M170 268C142 250 108 250 78 262V338C108 326 142 326 170 344C198 326 232 326 262 338V262C232 250 198 250 170 268Z", MOR)
    c += path("M170 274C146 260 116 258 90 268V326C116 318 146 320 170 334C194 320 224 318 250 326V268C224 258 194 260 170 274Z", "#fffaf0", w=4) + path("M170 274V334", w=4)
    c += path("M104 284Q130 278 154 288M104 300Q130 294 154 304M186 288Q210 278 236 284M186 304Q210 294 236 300", stroke=GR, w=5)
    if i in (3, 4):
        c += path(["M170 274C186 246 206 240 226 246V306C206 298 186 306 170 334Z", "M170 274C160 240 140 230 122 236V296C142 292 160 304 170 334Z"][i - 3], "#fffaf0", w=4)
    return c + manita(-1, 258, 312, 60) + manita(1, 258, 312, 60)
def cafe(i):
    h = [0, 20, 44, 44, 20, 0][i]; bebe = h == 44
    c = cuerpo(10 * onda(i)) + testa(cabeza("feliz" if bebe else "abierto", "normal", 0, my=8, oi=2 * onda(i), od=2 * onda(i)), 0, -2 if bebe else 0)
    y = 282 - h
    t = path(f"M206 {y-14}h16a14 14 0 0 1 0 30h-16", w=9) + path(f"M134 {y-24}H206V{y+16}Q206 {y+30} 190 {y+30}H150Q134 {y+30} 134 {y+16}Z", MOR) + elip(170, y - 24, 36, 8, "#6b3a22", B, 5)
    t += path(f"M175 {y-10}A11 11 0 1 0 175 {y+10}A8 8 0 1 1 175 {y-10}Z", DOR, "none", 0)
    for k, x in enumerate((152, 188)) if not bebe else ():
        v = 5 * onda(i, k * 2); t += path(f"M{x} {y-38}q{8+v:.0f} -9 0 -18t0 -18", stroke=BL, w=6)
    return c + t + mano(-1, 210, y + 8, 238, y + 6) + mano(1, 214, y + 8, 240, y + 6)
def obra(i):
    a = [-38, -20, 0, 0, -14, -30][i]; pega = i in (2, 3); z = 300 if pega else 292      # z: cabeza del clavo
    casco = g(path("M84 66C84 14 124 -8 170 -8C216 -8 256 14 256 66Z", DOR) + path("M150 -6V34M190 -6V34", stroke="#d99a1c", w=8) + path("M66 66H274Q280 80 264 82H76Q60 80 66 66Z", DOR), "translate(0 -22)")
    c = cuerpo(8 * onda(i)) + testa(cabeza("abierto", "lengua", -8, mx=6, my=9) + casco, 3 if pega else 0, 2)
    c += mano(-1, 206, 304) + path("M120 318H322V350H120Z", "#c98b4e") + path("M136 334H200M220 330H300", stroke="#a86c35", w=5) + path(f"M298 {z}V318", stroke=GR, w=9) + path(f"M288 {z}h20", w=8)
    if pega: c += path("M268 292l-14 -10M328 292l14 -10M330 308h14", stroke="#e08a00", w=6)
    # el martillo gira en la mano: al bajar, la cara plana cae justo en el clavo
    m = path("M0 0H70", stroke="#8a5a30", w=14) + path("M56 -26H84V26H56Z", OSC)
    return baja(c + g(m, f"translate(228 {270 if pega else 256}) rotate({a})") + mano(1, 228, 270 if pega else 256, 250, 238), .9)
def lupa(i):
    x = [128, 146, 184, 210, 184, 146][i]; s = (x - 170) / 6
    c = cuerpo(12 * onda(i)) + testa(cabeza("abierto", "normal", -4, mx=s, my=2), 0, s / 3)
    ojo_ = 124 if x < 170 else 216
    l = path(f"M{x+34} {150}L{x+58} {206}", stroke="#8a5a30", w=16) + elip(x, 112, 48, 48, "#e8f6ff", B, 9)
    cerca = abs(x - ojo_) < 12
    l += (elip(x, 112, 40, 40, BL) + elip(x + s / 2, 114, 30, 32, T.AMB) + elip(x + s / 2, 114, 20, 24, "#3a1410") + elip(x - 9, 98, 12, 12, BL) + elip(x + 11, 126, 6, 6, BL)) if cerca else elip(x, 112, 40, 40, L) + path(f"M{x-26} 116C{x-26} 96 {x-12} 92 {x} 92C{x+12} 92 {x+26} 96 {x+26} 116C{x+24} 134 {x+10} 140 {x} 140C{x-10} 140 {x-24} 134 {x-26} 116Z", N) + elip(x - 10, 106, 10, 5, "#b9786a")
    return c + mano(-1, 214, 306) + l + mano(1, x + 60, 214, 270, 240)
# ── terminó
def confeti(i, n=14):
    c = ""
    for k in range(n):
        x = 20 + (k * 83) % 300; y = (k * 47 + i * 58) % 348; c += g(path("M-7 -4H7V4H-7Z", (MOR, DOR, RO, BL, AZ)[k % 5], "none", 0), f"translate({x + 8 * onda(i, k)} {y}) rotate({k * 40 + i * 60})")
    return c
def fiesta(i):
    r = 9 * onda(i); u = [0, 30, 52, 52, 30, 0]
    gorro = path("M126 34L170 -50L214 34Q170 48 126 34Z", MOR) + path("M146 -2L186 24M136 20L156 36M160 -28L200 6", stroke=DOR, w=8) + elip(170, -52, 13, 13, DOR, B, 5)
    c = cuerpo(26 * (-1) ** i) + mano(-1, 262, 246 - u[i], 256, 258) + mano(1, 262, 246 - u[(i + 3) % 6], 256, 258) + testa(cabeza("feliz", "abierta", 0, 8 + r, 8 - r) + gorro, -3 * abs(onda(i)), r)
    return confeti(i) + g(baja(c, .8), f"rotate({r/2:.1f} 170 340)")
def trofeo(i):
    y = [0, -8, -16, -16, -8, 0][i]
    t = path("M112 -86H228C228 -34 208 -14 184 -8V10H206V26H134V10H156V-8C132 -14 112 -34 112 -86Z", DOR) + path("M112 -72H86C86 -40 104 -30 122 -30M228 -72H254C254 -40 236 -30 218 -30", w=8) + path("M130 -74C132 -44 140 -32 150 -26", stroke="#fff3b8", w=8)
    k = 8 + 5 * onda(i); e = lambda x, z: path(f"M{x} {z-k}V{z+k}M{x-k} {z}H{x+k}", stroke=MOR, w=7)
    c = cuerpo(24 * onda(i)) + mano(-1, 238, 284 + y, 262, 246) + mano(1, 238, 284 + y, 262, 246) + testa(cabeza("feliz", "abierta", 0, 8 - y / 2, 8 - y / 2), -8)
    return c + g(t, f"translate({170 * .1:.0f} {306 + y}) scale(.9)") + manita(-1, 226, 288 + y, 20) + manita(1, 226, 288 + y, 20) + e(92, 236 + y) + e(262, 220 + y)
def premio(i):
    r = 5 * onda(i)
    c = cuerpo(30 * (-1) ** i) + testa(cabeza("feliz", "normal", 0, 12 + 8 * onda(i), 12 + 8 * onda(i)) + hueso(170, 196, 0, 1.15), 2 * onda(i), r)
    return c + mano(-1, 206, 292) + mano(1, 206, 292)
def globos(i):
    y = 6 * onda(i); r = 2.5 * onda(i, 1); c = ""
    for k, (x, z, f) in enumerate(((330, 66, RO), (392, 74, AZ), (360, 18, MOR))):
        x += 5 * onda(i, k); c += path(f"M{x:.0f} {z+44}Q{(x+326)/2:.0f} 160 320 206", w=3) + elip(x, z, 36, 42, f, B) + elip(x - 12, z - 16, 7, 11, BL, opacity=.55)
    d = cuerpo(12 * onda(i)) + mano(-1, 262, 262 + 10 * onda(i), 256, 246) + testa(cabeza("feliz", "abierta", 0, 6, 0), 0, -2) + mano(1, 316, 214, 276, 262)
    return baja(g(c + d, f"translate(-38 {y - 2:.1f}) rotate({r:.1f} 200 200)"), .86)
# ── pide permiso
def cartel(i):
    r = 4 * onda(i); y = -4 * abs(onda(i))
    t = path("M98 236H242Q252 236 252 246V326Q252 336 242 336H98Q88 336 88 326V246Q88 236 98 236Z", BL) + path("M150 268Q152 252 170 252Q190 252 190 267Q190 279 170 285V296", stroke=RO, w=12) + elip(170, 316, 7.5, 7.5, RO)
    return cuerpo(18 * onda(i)) + g(mano(-1, 250, 290, 268, 246) + mano(1, 250, 290, 268, 246) + t + manita(-1, 250, 296, 70) + manita(1, 250, 296, 70), f"translate(0 {y:.1f}) rotate({r:.1f} 170 250)") + testa(cabeza("abierto", "normal", 11, 4 * onda(i), 4 * onda(i), my=2), 0, -r / 2)
def campana(i):
    r = 24 * onda(i)
    t = path("M0 -44V-66", stroke="#8a5a30", w=14) + elip(0, 32, 11, 11, OSC, B, 4) + path("M-38 24C-26 12 -30 -44 0 -46C30 -44 26 12 38 24Q42 32 30 32H-30Q-42 32 -38 24Z", DOR) + path("M-16 10C-14 -10 -14 -26 -6 -32", stroke="#fff3b8", w=7)
    o = path("M318 176q14 18 0 40M336 164q24 30 0 64", w=6) if i % 3 else ""
    return g(cuerpo(18 * onda(i)) + testa(cabeza("abierto", "abierta", 9, 6, 6 + 3 * onda(i), mx=4, my=2), 0, -4) + mano(-1, 214, 306) + g(t, f"translate(276 262) rotate({r:.1f} 0 -60)") + mano(1, 274, 196, 268, 236) + o, "translate(-22 0)")
def vidrio(i):
    a, b = [(0, 1), (0, .5), (.5, 0), (1, 0), (.5, 0), (0, .5)][i]; c = cuerpo(22 * onda(i)) + testa(cabeza("abierto", "abierta", 11, 3, 3, my=2), 0, 2 * onda(i))
    for s, h in ((-1, a), (1, b)):
        y = 206 + 34 * h; m = path(f"M210 250Q262 270 270 {y+16}", w=40) + path(f"M210 250Q262 270 270 {y+16}", stroke=P, w=28) + elip(272, y, 29, 28, P, B) + elip(272, y + 7, 12, 9, N) + "".join(elip(272 + q, y - 9 - (4 if not q else 0), 5, 6, N) for q in (-13, 0, 13))
        if not h: m += path(f"M306 {y-26}l12 -12M312 {y}h16M306 {y+26}l12 12", w=6)
        c += g(m, "" if s > 0 else "translate(340 0) scale(-1 1)")
    return c
def asoma(i):
    y = [150, 112, 92, 88, 92, 112][i]; o = [0, 6, 12, 8, 10, 4][i]
    c = g(cuerpo(0) + cabeza("abierto", "normal", 11, o, o, mx=[0, 0, -6, 0, 6, 0][i], my=-2), f"translate(0 {y})")
    c = '<clipPath id="tabla"><path d="M-90 -8H430V320H-90Z"/></clipPath><g clip-path="url(#tabla)">' + c + "</g>"      # debajo de la tabla no se ve
    return c + path("M24 318H316V354H24Z", "#a86c35") + path("M44 338H150M180 334H296", stroke="#8a5a30", w=5) + manita(-1, 268, 312) + manita(1, 268, 312)
# ── falló
def nube(i):
    s = 4 * onda(i)
    c = cuerpo(35) + mano(-1, 206, 308) + mano(1, 206, 308) + testa(cabeza("abierto", "triste", 14, -6, -6, my=9), 8, 3)
    for k in range(7):
        x = 78 + k * 31; y = 4 + (k * 53 + i * 42) % 240
        c += path(f"M{x} {y}l-4 15", stroke="#8fc4ff", w=7)
    c += g(path("M92 -8C54 -8 54 -56 92 -58C98 -96 156 -104 172 -74C196 -96 238 -84 240 -54C278 -54 278 -8 244 -8Z", "#8b93a3") + path("M100 -22H232", stroke="#6d7585", w=8), f"translate({s:.1f} 0)")
    return baja(c, .77)
def curita(i):
    r = 2.5 * onda(i)
    c = cabeza("abierto", "ondulada", 13, -4, -4, my=6) + g(path("M-32 -11H32Q38 -11 38 -5V5Q38 11 32 11H-32Q-38 11 -38 5V-5Q-38 -11 -32 -11Z", "#ffd9b0", w=4) + path("M-9 -10V10M9 -10V10", stroke="#d9a878", w=3), "translate(170 100) rotate(-8) scale(.62)")
    c += path("M196 192L250 214", w=17) + path("M196 192L250 214", stroke=BL, w=9) + path(f"M{222 + 3*(i%3)} {203 + (i%3)}L250 214", stroke=RO, w=6) + elip(252, 215, 9, 9, RO, B, 4)
    c += elip(170, 26, 58, 26, "#7fb8f0", B) + path("M136 20Q170 6 204 20", stroke="#c9e4ff", w=7) + path("M150 4Q170 -14 190 4", "#7fb8f0")
    return baja(cuerpo(35) + mano(-1, 206, 308) + mano(1, 206, 308) + testa(c, 4 + r, r), .94)
def humo(i):
    c = cuerpo(30) + mano(-1, 214, 292) + mano(1, 214, 292) + testa(cabeza("abierto", "triste", 13, -4, -4, my=10), 4, 2 * onda(i))
    c += path("M84 292H256L247 346H93Z", OSC) + path("M76 348H264", w=10) + path("M152 304L188 334M188 304L152 334", stroke=RO, w=9)
    for k in range(3):
        t = ((i + k * 2) % 6) / 6; x = 250 + 16 * math.sin(t * 6 + k) ; c += elip(x + 14, 282 - 170 * t, 12 + 20 * t, 11 + 18 * t, "#aab1bd", "#6d7585", 4)
    if i % 2: c += path("M84 288l-14 -16M100 284l-4 -20M68 300l-20 -6", stroke=DOR, w=6)
    return c
def enredo(i):
    v = 4 * onda(i); c = cuerpo(35) + mano(-1, 200, 300, 250, 280) + mano(1, 200, 300, 250, 280) + testa(cabeza("abierto", "ondulada", 13, -2, 6, mx=5 * onda(i), my=5), 0, v)
    ds = (f"M60 300C90 240 250 {250+v} 282 276C300 292 240 314 150 300C80 288 70 262 130 254", f"M92 338C160 {318-v} 250 330 270 312C292 288 220 270 110 286", f"M74 92C110 {60+v} 220 62 268 96C286 112 276 128 256 124")
    for d in ds: c += path(d, w=16) + path(d, stroke=MOR, w=9)
    return c + g(path("M0 -13H24V13H0Z", BL) + path("M24 -6H38M24 6H38", stroke=GR, w=6), f"translate(256 124) rotate({20 + 3 * v:.0f})") + path("M60 300Q40 320 20 348", w=16) + path("M60 300Q40 320 20 348", stroke=MOR, w=9)
# ── tranquilo
def echada(i, cab, dy=134):
    c = cuadro("calma", i); k = c.index('<g transform="translate(-6 '); r = 3 * onda(i)
    return c[:k] + g(cab, f"translate(-6 {dy - r * .6:.1f}) scale(.94)")
def zs(i):
    return "".join(zeta(258 + 26 * ((i / 6 + k / 3) % 1) + 22 * k * 0, 130 - 110 * ((i / 6 + k / 3) % 1), 6 + 9 * ((i / 6 + k / 3) % 1)) for k in range(3))
def gorrito(i):
    c = cabeza("dormido", "normal", 4, 5, 5) + path("M92 62C96 6 150 -22 214 -8C262 4 292 44 298 92C276 66 254 58 246 62Z", AZ) + path("M84 60Q170 28 256 60V78Q170 46 84 78Z", BL) + elip(298, 100, 15, 15, BL, B, 5) + "".join(elip(x, y, 5, 5, DOR) for x, y in ((140, 22), (184, 8), (226, 30), (262, 48)))
    return g(echada(i, c), "translate(0 0)") + zs(i)
def mariposa(i):
    x, y = 100 + 26 * onda(i), 84 + 16 * onda(2 * i); a = [1, .5, .2, 1, .5, .2][i]
    c = cabeza("abierto", "normal", 3, 6 + 4 * onda(i), 4, mx=-8 + 5 * onda(i), my=-9)
    m = "".join(g(path("M0 0C10 -34 46 -34 40 -6C38 8 14 10 0 0Z", MOR, w=4) + path("M0 0C14 4 34 14 26 28C16 36 2 20 0 0Z", DOR, w=4), f"scale({s * a} 1)") for s in (-1, 1)) + path("M0 -10V16", w=6)
    return echada(i, c) + g(m, f"translate({x + 60:.1f} {y - 6:.1f})")
def pelota(i):
    x = [10, -4, -22, -32, -22, -4][i]
    b = g(elip(0, 0, 27, 27, "#c8e84a", B) + path("M-22 -13Q0 0 -22 13M22 -13Q0 0 22 13", stroke=BL, w=6), f"translate({x + 12} 322) rotate({x * 5})")
    return echada(i, cabeza("abierto", "lengua", 2, 5 + 3 * onda(i), 5, mx=-9, my=9)) + b
def musica(i):
    r = 5 * onda(i)
    a = path("M80 108C76 32 118 6 170 6C222 6 264 32 260 108", w=22) + path("M80 108C76 32 118 6 170 6C222 6 264 32 260 108", stroke=MOR, w=11) + "".join(path(f"M{x-15} 78H{x+15}V146H{x-15}Z", MOR) + path(f"M{x-4} 90V134", stroke=DOR, w=6) for x in (76, 264))
    n = ""
    for k, (x, c_) in enumerate(((26, VE), (302, DOR), (18, MOR))):
        t = (i / 6 + k / 3) % 1; y = 170 - 130 * t; n += g(path("M0 0V-34L20 -40V-8", stroke=c_, w=6) + elip(-6, 2, 9, 7, c_) + elip(14, -6, 9, 7, c_), f"translate({x + 8 * math.sin(6 * t)} {y})")
    return baja(cuerpo(14 * onda(i)) + mano(-1, 206, 306) + mano(1, 206, 306) + testa(cabeza("feliz", "normal", 0, 4 + r, 4 - r) + a, 2 * abs(onda(i)), r) + n, .92)

base = lambda e: (lambda i: cuadro(e, i))
VARIANTES = {
    "trabaja": [("Escribe", base("trabaja")), ("Lee", libro), ("Toma café", cafe), ("Construye", obra), ("Investiga", lupa)],
    "termino": [("Salta", base("termino")), ("Fiesta", fiesta), ("Trofeo", trofeo), ("Premio", premio), ("Globos", globos)],
    "permiso": [("Saluda", base("permiso")), ("Cartel", cartel), ("Campana", campana), ("Toca el vidrio", vidrio), ("Se asoma", asoma)],
    "fallo": [("Mareada", base("fallo")), ("Nube", nube), ("Enferma", curita), ("Echa humo", humo), ("Enredada", enredo)],
    "calma": [("Duerme", base("calma")), ("Gorrito", gorrito), ("Mariposa", mariposa), ("Pelota", pelota), ("Música", musica)],
}
MS = {"Lee": 330, "Toma café": 320, "Construye": 130, "Investiga": 260, "Fiesta": 130, "Trofeo": 150, "Premio": 130, "Globos": 230, "Cartel": 200, "Campana": 120,
      "Toca el vidrio": 150, "Se asoma": 260, "Nube": 170, "Enferma": 300, "Echa humo": 220, "Enredada": 220, "Gorrito": 380, "Mariposa": 170, "Pelota": 260, "Música": 200}     # duración de cada cuadro

def hoja(e):
    """Las variantes 1 a 4 de un estado: una por fila, 6 cuadros de 520 x 390."""
    return '<body style="margin:0;width:3120px;font-size:0;line-height:0">' + "".join(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-90 -30 520 390" width="520" height="390">{f(i)}</svg>' for _, f in VARIANTES[e][1:] for i in range(6))

if __name__ == "__main__":
    if sys.argv[1] == "--hojas":                  # para hacer_sprites.sh
        for e in VARIANTES:
            open(f"{sys.argv[2]}/variantes_{e}.html", "w").write(hoja(e))
        sys.exit()
    F = {"trabaja": "#d6ecfb", "termino": "#35c9b6", "permiso": "#f58a3c", "fallo": "#b92f45", "calma": "#2b5560"}; h = ""
    for i in range(6):
        for e, vs in VARIANTES.items():
            for n, f in vs:
                h += f'<div style="position:relative;float:left;width:260px;height:196px;background:{F[e]}"><svg viewBox="-90 -8 520 368" width="260" height="184">{f(i)}</svg><b style="position:absolute;left:8px;bottom:2px;font:600 13px sans-serif;color:{"#101418" if e in ("trabaja","termino","permiso") else "#fff"}">{n}</b></div>'
    open(sys.argv[1], "w").write('<meta charset="utf-8"><body style="margin:0;width:1300px">' + h)
