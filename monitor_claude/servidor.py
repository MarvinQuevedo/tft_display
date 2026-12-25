"""Servidor del monitor de sesiones: WebSocket seguro para la placa + entrada local para los hooks.

    monitor_claude/preparar.sh                       # una vez: CA, certificado, token
    uv run --with websockets --with pillow --with numpy monitor_claude/servidor.py

wss://<IP>:8443  pide  Authorization: Bearer <token>. Los hooks entran por 127.0.0.1:8788.
Mensajes a la placa: estado, aviso, chat e imágenes en binario. De la placa: chat, img, alto, resp, rap, visto, silenciar, probar.
"""
import asyncio, base64, collections, hmac, io, json, os, pathlib, socket, ssl, sys, time, unicodedata, zlib
import numpy as np
import websockets
from PIL import Image, ImageFilter, ImageOps
from websockets.asyncio.server import serve

AQUI = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))
import sesiones as S

CONF = pathlib.Path(os.path.expanduser("~/.config/monitor-claude"))
CFG = json.loads((CONF / "config.json").read_text())
TOKEN = (CONF / "token").read_text().strip()
MIN_AVISO = CFG.get("aviso_desde_segundos", 120)
GUARDADO = CONF / "vistas.json"

placas = set()
remotas = {}                       # equipo -> (ok, sesiones)
hooks = {}                         # id -> {"estado","t","detalle"} hasta el siguiente cambio del archivo
preguntas = {}                     # id -> pregunta de opciones que espera respuesta
esperas = {}                       # id -> futuro de una sesión en reposo que se puede despertar
CON_OPCIONES = ("hazla con la herramienta AskUserQuestion: esa respuesta sí es de la persona. Contexto y opciones muy cortos (por ejemplo «Sí, hazlo», «No» y "
                "las alternativas que hayas dado). No hagas nada de eso hasta que conteste")
CONSULTAS = {
    "Sigue": "No aprueba nada nuevo: continúa solo con lo que la persona ya pidió o aprobó. Si falta una decisión o aprobación suya, " + CON_OPCIONES + ".",
    "Resume": "Es solo una consulta, no aprueba nada. Resume en tres frases cortas qué se hizo.",
    "¿Qué falta?": "Es solo una consulta, no aprueba nada. Di en pocas frases qué falta y si algo está bloqueado.",
    "¿Qué sigue?": "Es solo una consulta, no aprueba nada. Propón en pocas frases el siguiente paso, sin empezarlo todavía.",
    "Revísalo": "Revisa que lo último que hiciste funciona, solo con lecturas y pruebas; no cambies nada y di en pocas frases qué encontraste.",
    "Explícame": "Es solo una consulta, no aprueba nada. Explica lo último en palabras sencillas y en pocas frases.",
    "Responder": "Todavía no ha contestado: quiere hacerlo desde ahí. Repite la pregunta pendiente de tu último mensaje, pero " + CON_OPCIONES + ". No repitas el resumen."}
elegidas = {}                      # id -> (pregunta, opción, hora): lo que la persona tocó en una tarjeta de la app
piden = {}                         # id -> 0..2: si el último mensaje de una sesión en reposo termina con una pregunta (hook.py: pide)
turno_pregunta = 0
previo = {}                        # id -> (estado, desde), para detectar cambios
memoria = json.loads(GUARDADO.read_text()) if GUARDADO.exists() else {"vistas": {}, "mudas": []}
cuota = memoria.setdefault("cuota", {})
lista, ultimo_env = [], None


def latin(t, n):
    """La placa solo tiene letras Latin-1: reemplaza lo demás y recorta."""
    for a, b in {"“": '"', "”": '"', "‘": "'", "’": "'", "—": "-", "–": "-", "…": "...", "→": "->", "•": "·", "≥": ">=", "≤": "<="}.items():
        t = t.replace(a, b)
    t = unicodedata.normalize("NFC", t)
    t = "".join(c if c == "\n" or 32 <= ord(c) < 127 or 160 < ord(c) < 256 else (" " if c.isspace() else "") for c in t)
    t = "\n".join(" ".join(l.split()) for l in t.split("\n"))
    return t if len(t) <= n else t[: n - 3].rstrip() + "..."


def guardar():
    tmp = GUARDADO.with_suffix(".tmp")
    tmp.write_text(json.dumps(memoria))
    tmp.replace(GUARDADO)


def juntar():
    todas = [dict(s, equipo="PC") for s in S.sesiones()]
    for eq, (_, ss) in remotas.items():
        todas += [dict(s, equipo=eq) for s in ss]
    for s in todas:
        h = hooks.get(s["id"])
        if h and h["t"] >= s["desde"] - 1:
            seguia = s["estado"] in ("trabaja", "permiso") and s["inicio"]
            s.update(estado=h["estado"], desde=h["t"], accion=h["detalle"] or s["accion"])
            if h["estado"] == "trabaja" and not seguia:
                s["inicio"] = h["t"]
        vista = max(memoria["vistas"].get(s["id"], 0), s.get("enfocada", 0)) >= s["desde"]      # leída en la placa o abierta en la app
        if s["estado"] in ("termino", "fallo") and (vista or time.time() - s["desde"] > 12 * 3600):
            s["estado"] = "leida" if vista else "quieta"
    # primero lo que te detiene, luego las fijadas, y después el resto: activas y recientes
    orden = {"permiso": 0, "fallo": 1, "termino": 2, "trabaja": 3}
    return sorted(todas, key=lambda s: (s["estado"] != "permiso", not s.get("fija"), orden.get(s["estado"], 4), -s["desde"]))


def compacto(s):
    vent = 1_000_000 if s["ctx"] > 200_000 or CFG.get("ventana_1m", True) else 200_000
    return {"id": s["id"], "ti": latin(s["titulo"], 48).replace("\n", " "), "pr": latin(s["proyecto"], 24), "es": s["estado"],
            "de": int(s["inicio"] if s["estado"] == "trabaja" and s["inicio"] else s["desde"]), "ac": latin(s["accion"], 46).replace("\n", " "), "ul": latin(s["ultimo"][:200], 70).replace("\n", " "), "pd": latin(s.get("pedido", "")[:300], 90).replace("\n", " "), "ct": s["ctx"], "pc": min(100, round(100 * s["ctx"] / vent)),
            "mb": round(s["bytes"] / 1e6, 1), "mo": s["modelo"], "tu": s["turno"], "eq": s["equipo"], "mu": s["id"] in memoria["mudas"], "fi": bool(s.get("fija")), "re": (2 if piden.get(s["id"]) else 1) if s["id"] in esperas and s["estado"] in ("termino", "leida", "quieta") else 0}


def preguntas_ahora():
    r = []
    for i, p in list(preguntas.items())[:2]:
        q = p["qs"][p["i"]]
        r.append({"id": i, "n": p["n"], "i": p["i"], "tot": len(p["qs"]), "q": latin(q["question"], 230).replace("\n", " "), "m": bool(q.get("multiSelect")),
                  "o": [{"l": latin(o["label"], 60), "d": latin(o.get("description") or "", 60).replace("\n", " ")} for o in q["options"][:4]]})
    for s in lista:                            # las tarjetas con botones de la app, si la sesión se puede despertar
        if len(r) < 3 and (t := tarjeta(s["id"])):
            r.append({"id": s["id"], "n": t["n"], "i": 0, "tot": 1, "q": latin(t["q"], 230).replace("\n", " "), "m": False, "tj": True, "o": [{"l": latin(o, 60), "d": ""} for o in t["ops"]]})
    return r


def tarjeta(ident):
    s = next((s for s in lista if s["id"] == ident), None)
    if not s or ident not in esperas or ident in preguntas or s["estado"] not in ("termino", "leida", "quieta") or time.time() - elegidas.get(ident, (0, 0, 0))[2] < 90:
        return None
    t = S.tarjeta(ident)
    return t and dict(t, n=100000 + zlib.crc32(t["q"].encode()) % 100000)


def igual(a, b):
    return " ".join(a.lower().split()) == " ".join(b.lower().split())


def ya_elegida(ident, qs):
    """La persona ya tocó una opción de esta misma pregunta en la placa: se entrega esa. Si Claude cambió algo, se vuelve a preguntar."""
    q, op, t = elegidas.pop(ident, ("", "", 0))
    if len(qs) == 1 and time.time() - t < 120 and igual(qs[0]["question"], q) and not qs[0].get("multiSelect"):
        for o in qs[0]["options"]:
            if igual(o["label"], op):
                return json.dumps({qs[0]["question"]: o["label"]}, ensure_ascii=False)


def responder(ident, k):
    """La placa solo manda números: el texto de la respuesta sale siempre de las opciones que ofreció Claude."""
    n, i, marcas = (int(v) for v in k.split("|"))
    if n >= 100000:
        t = tarjeta(ident)
        el = [o for j, o in enumerate(t["ops"]) if marcas >> j & 1] if t and t["n"] == n else []
        if len(el) == 1 and not esperas[ident].done():
            elegidas[ident] = (t["q"], el[0], time.time())
            hooks[ident] = {"estado": "trabaja", "t": time.time(), "detalle": el[0]}
            esperas.pop(ident).set_result(
                "La persona ya tocó una opción de tu pregunta pendiente en su monitor de escritorio. Para que su elección te llegue como respuesta suya, llama ahora a "
                "AskUserQuestion con una sola pregunta, copiada exactamente: " + json.dumps(t["q"], ensure_ascii=False) + " y exactamente estas opciones, en este orden: "
                + json.dumps(t["ops"], ensure_ascii=False) + " (descripciones cortas, multiSelect false). No escribas nada antes ni hagas nada hasta recibir la respuesta.")
        return
    p = preguntas.get(ident)
    if not p or (n, i) != (p["n"], p["i"]) or p["fut"].done():
        return
    q = p["qs"][i]
    el = [o["label"] for j, o in enumerate(q["options"][:4]) if marcas >> j & 1]
    if not el or (len(el) > 1 and not q.get("multiSelect")):
        return
    p["res"][q["question"]] = ", ".join(el)
    p["i"] += 1
    if p["i"] == len(p["qs"]):
        del preguntas[ident]
        p["fut"].set_result(json.dumps(p["res"], ensure_ascii=False))


def soltar(ident):
    f = esperas.pop(ident, None)
    if f and not f.done():
        f.set_result("")


async def retener(d, r):
    """Deja al hook esperando hasta que la placa conteste, la PC lo haga antes (el hook se cierra) o empiece otro turno."""
    global turno_pregunta
    ident, fut = d["session_id"], asyncio.get_running_loop().create_future()
    if "pregunta" in d:
        qs = d["tool_input"]["questions"]
        if not all(q["question"] and q["options"] for q in qs):
            return ""
        if r0 := ya_elegida(ident, qs):
            return r0
        turno_pregunta += 1
        preguntas[ident] = mio = {"n": turno_pregunta, "qs": qs, "i": 0, "res": {}, "fut": fut, "t": time.time()}
        hooks[ident] = {"estado": "permiso", "t": time.time(), "detalle": qs[0]["question"]}
        donde = preguntas
    else:
        soltar(ident)
        esperas[ident] = mio = fut
        piden[ident] = d.get("pide", 0)
        donde = esperas
    await refrescar()
    cierre = asyncio.ensure_future(r.read(1))
    try:
        await asyncio.wait({fut, cierre}, return_when=asyncio.FIRST_COMPLETED)
        return fut.result() if fut.done() else ""
    finally:
        cierre.cancel()
        if donde.get(ident) is mio:
            del donde[ident]
        await refrescar()


def estado():
    return {"t": "estado", "preg": preguntas_ahora(), "rap": list(CONSULTAS)[:6], "ahora": int(time.time()), "ses": [compacto(s) for s in lista[:16]],
            "eq": [{"n": "PC", "ok": True}] + [{"n": e, "ok": ok} for e, (ok, _) in remotas.items()], "cuota": {k: v for k, v in cuota.items() if v["r"] > time.time()} or None}


async def difundir(msg):
    d = json.dumps(msg, ensure_ascii=False, separators=(",", ":"))
    for p in list(placas):
        try:
            await p.send(d)
        except websockets.ConnectionClosed:
            placas.discard(p)


def aviso(s, tipo):
    return {"t": "aviso", "k": tipo, "id": s["id"], "ti": latin(s["titulo"], 48).replace("\n", " "), "eq": s["equipo"], "tu": s["turno"],
            "x": latin((s["accion"] if tipo == "permiso" else s["ultimo"]).replace("\n", " "), 150)}


async def refrescar():
    global lista, ultimo_env
    primera = not previo
    lista = await asyncio.to_thread(juntar)
    for s in lista:
        antes, ahora = previo.get(s["id"]), (s["estado"], s["desde"])
        previo[s["id"]] = ahora
        if primera or antes == ahora or s["id"] in memoria["mudas"] or time.time() - s["desde"] > 300 \
                or (antes and antes[0] == ahora[0] and ahora[1] - antes[1] < 30):    # el hook y el archivo avisan lo mismo
            continue
        if s["estado"] in ("permiso", "fallo") or (s["estado"] == "termino" and s["turno"] >= MIN_AVISO):
            await difundir(aviso(s, s["estado"]))
    for s in lista:                            # si se contestó en la PC, la pregunta ya no espera
        p = preguntas.get(s["id"])
        if p and s["estado"] != "permiso" and time.time() - p["t"] > 4 and not p["fut"].done():
            p["fut"].set_result("")
    e = estado()
    firma = json.dumps({**e, "ahora": 0}, sort_keys=True)
    if firma != ultimo_env:
        ultimo_env = firma
        await difundir(e)


async def ciclo():
    while True:
        try:
            await refrescar()
        except Exception as ex:              # una sesión rara no debe tumbar el servidor
            print("refresco:", repr(ex), flush=True)
        await asyncio.sleep(1)


async def por_ssh(host, *args):
    p = await asyncio.create_subprocess_exec(
        "ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=6", host, "python3", "-I", "-", *args,
        stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL)
    try:
        out, _ = await asyncio.wait_for(p.communicate((AQUI / "sesiones.py").read_bytes()), 30)
    except asyncio.TimeoutError:
        p.kill()
        raise
    if p.returncode:
        raise RuntimeError(f"ssh {host} salió con {p.returncode}")
    return json.loads(out)


async def ciclo_remoto(nombre, host):
    while True:
        try:
            remotas[nombre] = (True, await por_ssh(host))
        except Exception as ex:
            remotas[nombre] = (False, remotas.get(nombre, (0, []))[1])
            print(nombre, repr(ex), flush=True)
        await asyncio.sleep(30)


async def leer_chat(ident, nuevos=False):
    s = next((s for s in lista if s["id"] == ident), None)
    if not s:
        return []
    if s["equipo"] == "PC":
        return await asyncio.to_thread(S.chat, ident, 400, 0 if nuevos else 40)
    return await por_ssh(CFG["remotas"][s["equipo"]], "--chat", ident)      # ident ya está en la lista: es un UUID


# ── imágenes: la PC guarda las originales y manda a la placa solo los pixeles que caben en su pantalla
Image.MAX_IMAGE_PIXELS = 80_000_000
originales = collections.OrderedDict()         # (sesión, clave) -> imagen RGB
BAYER = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) + .5) / 16 - .5


def abrir(b):
    im = ImageOps.exif_transpose(Image.open(io.BytesIO(b)))
    if im.mode != "RGB":                       # la transparencia va sobre blanco
        im = im.convert("RGBA")
        f = Image.new("RGB", im.size, "white")
        f.paste(im, (0, 0), im)
        im = f
    return im


async def traer(ident, claves):
    falta = [k for k in claves if (ident, k) not in originales]
    s = next((s for s in lista if s["id"] == ident), None)
    if falta and s:
        if s["equipo"] == "PC":
            bs = await asyncio.to_thread(S.imagenes, ident, falta)
        else:
            bs = {k: base64.b64decode(v) for k, v in (await por_ssh(CFG["remotas"][s["equipo"]], "--imagenes", ident, *falta)).items()}
        for k, b in bs.items():
            try:
                originales[ident, k] = await asyncio.to_thread(abrir, b)
            except (OSError, ValueError, Image.DecompressionBombError) as ex:
                print("imagen:", repr(ex), flush=True)
    r = {}
    for k in claves:
        if (ident, k) in originales:
            originales.move_to_end((ident, k))
            r[k] = originales[ident, k]
    while len(originales) > 16:
        originales.popitem(last=False)
    return r


def rgb565(im):
    """Pixeles de la placa. El tramado reparte el error de pasar a 65 mil colores y evita las franjas en los degradados."""
    a = np.asarray(im, np.float32)
    t = np.tile(BAYER, (a.shape[0] // 4 + 1, a.shape[1] // 4 + 1))[: a.shape[0], : a.shape[1]]
    r, g, b = (np.clip(np.rint(a[..., i] * n / 255 + t * .9), 0, n).astype(np.uint16) for i, n in enumerate((31, 63, 31)))
    return (r << 11 | g << 5 | b).astype("<u2")


def medida(im, w, h):
    k = min(w / im.width, h / im.height)
    return max(8, round(im.width * k)), max(8, round(im.height * k))


def mini(im, clave, w, h):
    q = im.resize((w, h), Image.LANCZOS, reducing_gap=3).quantize(255, dither=Image.Dither.FLOYDSTEINBERG)
    p = (q.getpalette("RGB") + [0] * 768)[:768]
    p = np.array([(p[i] >> 3) << 11 | (p[i + 1] >> 2) << 5 | p[i + 2] >> 3 for i in range(0, 768, 3)], "<u2")
    return bytes([ord("M"), w, h, len(clave)]) + clave.encode() + p.tobytes() + q.tobytes()


def grande(im, n, z, cx, cy):
    """Recorta la original alrededor de (cx, cy) y la lleva a 320x240, en tiras de 12 renglones."""
    k = min(320 / im.width, 240 / im.height) * z
    w, h = min(im.width, 320 / k), min(im.height, 240 / k)
    x, y = min(max(cx * im.width - w / 2, 0), im.width - w), min(max(cy * im.height - h / 2, 0), im.height - h)
    tam = max(1, min(320, round(w * k))), max(1, min(240, round(h * k)))
    v = im.resize(tam, Image.LANCZOS, box=(x, y, x + w, y + h))
    if k < 1:                                  # al reducir se pierde filo, sobre todo en el texto
        v = v.filter(ImageFilter.UnsharpMask(.6, 60, 2))
    f = Image.new("RGB", (320, 240))
    f.paste(v, ((320 - tam[0]) // 2, (240 - tam[1]) // 2))
    p = rgb565(f)
    return [bytes([ord("G"), n, y0, 12]) + p[y0 : y0 + 12].tobytes() for y0 in range(0, 240, 12)]


async def mandar_imagen(ws, ident, k):
    modo, clave, *n = k.split("|")
    im = (await traer(ident, [clave])).get(clave)
    if not im:
        return
    if modo == "m":
        w, h = (min(150, max(8, int(v))) for v in n)
        await ws.send(await asyncio.to_thread(mini, im, clave, w, h))
    else:
        z, cx, cy, num = (int(v) for v in n)
        for t in await asyncio.to_thread(grande, im, num & 255, min(max(z, 1), 8), cx / 1000, cy / 1000):
            await ws.send(t)


# ── video: ffmpeg lo reduce y cada cuadro sale como JPEG 4:2:2 (bloques de 8 renglones: caben justos en las franjas de la placa)
CPS = 12


def cuadro_jpeg(rgb, sat, con):
    im = Image.frombytes("RGB", (320, 240), rgb)
    if sat != 100 or con != 100:               # el mismo ajuste de color de la placa
        a = np.asarray(im, np.int32)
        m = (a[..., 0] * 77 + a[..., 1] * 150 + a[..., 2] * 29 >> 8)[..., None]
        a = (128 + (m + (a - m) * sat // 100 - 128) * con // 100).clip(0, 255)
        im = Image.fromarray(a.astype(np.uint8))
    for q in (80, 68, 55, 40, 25, 12):
        b = io.BytesIO()
        im.save(b, "JPEG", quality=q, subsampling=1)
        if b.tell() < 14800:
            break
    return b.getvalue()


async def video(ws, ident, clave, n, t0, sat, con, quieto):
    ruta = await asyncio.to_thread(S.ruta_video, ident, clave)
    if not ruta:
        return
    pr = await asyncio.create_subprocess_exec("ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", ruta, stdout=asyncio.subprocess.PIPE)
    dur = min(6000, float((await pr.communicate())[0] or 0))
    t0 = max(0, min(t0, dur - .2))
    p = await asyncio.create_subprocess_exec(
        "ffmpeg", "-v", "error", "-nostdin", "-ss", f"{t0:.2f}", "-i", ruta, "-an", *(["-frames:v", "1"] if quieto else []), "-vf",
        f"fps={CPS},scale=320:240:force_original_aspect_ratio=decrease:flags=lanczos,pad=320:240:(ow-iw)/2:(oh-ih)/2", "-pix_fmt", "rgb24", "-f", "rawvideo", "-",
        stdout=asyncio.subprocess.PIPE, limit=1 << 20)

    async def manda(rgb, i, marca):
        j = await asyncio.to_thread(cuadro_jpeg, rgb, sat, con)
        await ws.send(bytes([ord("V"), n, marca, 0]) + int((t0 + i / CPS) * 10).to_bytes(2, "little") + int(dur * 10).to_bytes(2, "little") + j)
    try:
        ini, i, ultimo, enviados = time.monotonic(), 0, None, 0
        while True:
            try:
                rgb = await p.stdout.readexactly(230400)
            except asyncio.IncompleteReadError:
                break
            if not i:
                ini = time.monotonic()
            falta = ini + i / CPS - time.monotonic()
            if falta > 0:
                await asyncio.sleep(falta)
            if falta > -1 / CPS or i % 12 == 0:   # si la placa va atrasada se saltan cuadros, no se frena el video
                await manda(rgb, i, 2 if quieto else 0)
                enviados += 1
            ultimo = rgb
            i += 1
        if ultimo and not quieto:
            await manda(ultimo, i, 1)
            print(f"video: {enviados} de {i} cuadros", flush=True)
    finally:
        if p.returncode is None:
            p.kill()


async def con_medidas(ident, r):
    """Agrega el tamaño de cada miniatura: una sola va más grande, varias van en fila."""
    ims = await traer(ident, [k for m in r["ms"] for k in m["im"][:3]])
    for m in r["ms"]:
        ks = [k for k in m["im"][:3] if k in ims]
        m["im"] = [dict(zip("kwh", (k, *medida(ims[k], *((148, 92) if len(ks) == 1 else (98, 70)))))) for k in ks]
    r["ms"] = [m for m in r["ms"] if m["x"] or m["im"]]
    return r


def tanda(ident, ms, k, tope=3200):
    """Un tramo del chat: los últimos mensajes, los anteriores a un cursor ("<fecha") o los nuevos (">fecha")."""
    modo = {"<": "a", ">": "n"}.get(k[:1], "i")
    if modo == "a":
        ms = [m for m in ms if m["t"] < k[1:]]
    elif modo == "n":
        ms = [m for m in ms if m["t"] > k[1:]]
    sale, letras = [], 0
    for m in (ms if modo == "n" else reversed(ms)):
        x = latin(m["x"], 1800)
        if sale and letras + len(x) > tope:
            break
        sale.append({"y": int(m["yo"]), "h": m["h"], "x": x, "t": m["t"], "im": m["im"]})
        letras += len(x)
    if modo != "n":
        sale.reverse()
    r = {"t": "chat", "id": ident, "k": modo, "mas": len(sale) < len(ms), "a": sale[0]["t"] if sale else "", "z": sale[-1]["t"] if sale else ""}
    return {**r, "ms": [{c: v for c, v in m.items() if c != "t"} for m in sale]}


async def atender(ws):
    placas.add(ws)
    ws.transport.get_extra_info("socket").setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 32768)      # poco en cola: el video no se atrasa
    en_video = None
    print("placa conectada", ws.remote_address[0], flush=True)
    try:
        await ws.send(json.dumps(estado(), ensure_ascii=False, separators=(",", ":")))
        async for crudo in ws:
            try:
                m = json.loads(crudo)
                t, ident = m["t"], m.get("id", "")
                if t == "chat":
                    ms = await leer_chat(ident, m.get("k", "").startswith(">"))
                    await ws.send(json.dumps(await con_medidas(ident, tanda(ident, ms, m.get("k", ""))), ensure_ascii=False, separators=(",", ":")))
                elif t == "img" and ident in previo:
                    if en_video:
                        en_video.cancel()
                    if m["k"].startswith("v|"):
                        _, clave, *v = m["k"].split("|")
                        n, t0, sat, con, quieto = (int(x) for x in v)
                        en_video = asyncio.create_task(video(ws, ident, clave, n & 255, t0 / 10, min(max(sat, 0), 300), min(max(con, 0), 300), quieto))
                    else:
                        await mandar_imagen(ws, ident, m["k"])
                elif t == "alto" and en_video:
                    en_video.cancel()
                elif t == "resp":
                    responder(ident, m["k"])
                    await refrescar()
                elif t == "rap" and ident in esperas:
                    nombre, texto = list(CONSULTAS.items())[int(m["k"])]
                    f = esperas.pop(ident)
                    if not f.done():
                        f.set_result(f"La persona tocó el botón «{nombre}» en su monitor de escritorio. {texto}")
                        hooks[ident] = {"estado": "trabaja", "t": time.time(), "detalle": nombre}
                    await refrescar()
                elif t == "visto" and ident in previo:
                    memoria["vistas"][ident] = time.time()
                    guardar(); await refrescar()
                elif t == "silenciar" and ident in previo:
                    (memoria["mudas"].remove if ident in memoria["mudas"] else memoria["mudas"].append)(ident)
                    guardar(); await refrescar()
                elif t == "probar" and lista:
                    a = aviso(lista[0], m.get("k", "termino"))
                    a.update(pr=1, x=a["x"] or "Aviso de prueba.")
                    await ws.send(json.dumps(a, ensure_ascii=False))
            except (ValueError, KeyError, TypeError, RuntimeError, OSError, asyncio.TimeoutError) as ex:
                print("mensaje de la placa:", repr(ex), flush=True)
    except websockets.ConnectionClosed:
        pass
    finally:
        placas.discard(ws)
        if en_video:
            en_video.cancel()
        print("placa desconectada", flush=True)


def autorizar(conn, req):
    if not hmac.compare_digest(req.headers.get("Authorization", "").encode(), f"Bearer {TOKEN}".encode()):
        return conn.respond(401, "no autorizado\n")


HOOK = {"UserPromptSubmit": "trabaja", "PermissionRequest": "permiso", "Stop": "termino", "StopFailure": "fallo", "SessionEnd": "quieta"}


async def entrada_local(r, w):
    """POST mínimo desde hook.py: solo 127.0.0.1 y con el mismo token."""
    try:
        cab = (await asyncio.wait_for(r.readuntil(b"\r\n\r\n"), 3)).decode("latin-1")
        h = {k.lower(): v.strip() for k, _, v in (l.partition(":") for l in cab.split("\r\n")[1:])}
        ok = hmac.compare_digest(h.get("authorization", "").encode(), f"Bearer {TOKEN}".encode())
        n = int(h.get("content-length", 0))
        if ok and n <= 2_000_000:
            d = json.loads(await asyncio.wait_for(r.readexactly(n), 3))
            if "pregunta" in d or "espera" in d:
                x = (await retener(d, r)).encode()
                w.write(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(x) + x)
                await w.drain()
                return
            if "rate_limits" in d:
                rl = d["rate_limits"] or {}
                for k, c in (("five_hour", "h5"), ("seven_day", "d7")):
                    if rl.get(k):
                        cuota[c] = {"p": round(rl[k]["used_percentage"]), "r": int(rl[k]["resets_at"])}
                guardar()
            ev = d.get("hook_event_name")
            if ev in ("UserPromptSubmit", "SessionEnd"):
                soltar(d["session_id"])
            if ev in HOOK and d.get("tool_name") != "AskUserQuestion":      # esa llega por --pregunta
                ti = d.get("tool_input") or {}
                det = f"{d.get('tool_name', '')}: {ti.get('description') or ti.get('command') or ti.get('file_path') or ''}" if ev == "PermissionRequest" else ""
                hooks[d["session_id"]] = {"estado": HOOK[ev], "t": time.time(), "detalle": det}
                await refrescar()
        w.write(b"HTTP/1.1 %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n" % (b"204 OK" if ok else b"401 No"))
        await w.drain()
    except (asyncio.TimeoutError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, ValueError, KeyError, TypeError, ConnectionError):
        pass
    finally:
        w.close()


async def main():
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(CONF / "servidor.crt", CONF / "servidor.key")
    tareas = [asyncio.create_task(ciclo())] + [asyncio.create_task(ciclo_remoto(n, h)) for n, h in CFG.get("remotas", {}).items()]
    local = await asyncio.start_server(entrada_local, "127.0.0.1", 8788)
    async with local, serve(atender, CFG["ip"], 8443, ssl=ctx, process_request=autorizar, max_size=4096, ping_interval=20):
        print(f"wss://{CFG['ip']}:8443 listo", flush=True)
        await asyncio.gather(*tareas)


asyncio.run(main())
