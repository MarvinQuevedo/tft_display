"""Lee las sesiones de Claude Code de esta máquina (solo lectura, solo biblioteca estándar).

    python3 -I sesiones.py                 -> JSON con las sesiones recientes
    python3 -I sesiones.py --chat <id>     -> JSON con los últimos mensajes de una sesión
También se manda por SSH a otras máquinas (python3 -I - < sesiones.py).
"""
import base64, datetime, glob, json, os, re, subprocess, sys, time

RAIZ = os.path.expanduser("~/.claude/projects")
APPS = [os.path.expanduser(p) for p in ("~/.config/Claude", "~/Library/Application Support/Claude")]
DIAS, MAXIMO, COLA = 7, 24, 3_000_000
ID = re.compile(r"[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}")
PREGUNTAS = {"AskUserQuestion", "ExitPlanMode"}
VIDEOS = (".mp4", ".webm", ".mov")
VISIBLES = (".png", ".jpg", ".jpeg", ".webp", ".gif") + VIDEOS
_cache = {}


def _ts(o):
    try:
        return datetime.datetime.fromisoformat(o["timestamp"].replace("Z", "+00:00")).timestamp()
    except (KeyError, ValueError, AttributeError):
        return 0


def _lineas(ruta, cola=COLA):
    tam = os.path.getsize(ruta)
    with open(ruta, "rb") as f:
        f.seek(max(0, tam - cola))
        if tam > cola:
            f.readline()                       # línea cortada
        for l in f:
            try:
                o = json.loads(l)
            except ValueError:
                continue
            if isinstance(o, dict) and not o.get("isSidechain"):
                yield o


def _texto(m):
    c = m.get("content")
    if isinstance(c, str):
        return c
    return "\n".join(b.get("text", "") for b in c or [] if isinstance(b, dict) and b.get("type") == "text")


def _limpio(t):
    """Quita lo que agrega el programa y no escribió la persona, y el Markdown más común."""
    t = re.sub(r"<(system-reminder|artifact-view-context|task-notification|command-\w+|local-command-\w+)\b.*?</\1>", "", t, flags=re.S)
    t = re.sub(r"```.*?```", "[código]", t, flags=re.S)
    t = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", t)
    t = re.sub(r"^\s*\|?[\s:|-]{5,}\|?\s*$", "", t, flags=re.M)
    t = re.sub(r"^\s*\|(.*)\|\s*$", lambda m: " · ".join(c.strip() for c in m[1].split("|")), t, flags=re.M)      # tablas
    t = re.sub(r"[*`#]+", "", t)
    t = re.sub(r"\[Image[^\]]*\]", "", t)
    return re.sub(r"\n\s*\n+", "\n", t).strip()


def _es_prompt(o):
    if o.get("type") != "user" or o.get("isMeta") or o.get("isCompactSummary"):
        return False
    c = (o.get("message") or {}).get("content")
    return isinstance(c, str) or any(isinstance(b, dict) and b.get("type") in ("text", "image") for b in c or [])


def _encolado(o):
    """Lo que la persona escribió mientras Claude trabajaba: no queda como mensaje, sino como adjunto."""
    a = o.get("attachment")
    if o.get("type") != "attachment" or not isinstance(a, dict) or a.get("type") != "queued_command" or a.get("commandMode") != "prompt":
        return ""
    return _limpio(_texto({"content": a.get("prompt")}))


def _pedido(txt):
    return re.sub(r"<([a-z][\w-]*)\b[^>]*>.*?</\1>", "", txt, flags=re.S).strip()       # sin lo que agrega la app


def _preguntas(i):
    r = []
    for q in i.get("questions") or []:
        if isinstance(q, dict):
            r.append(str(q.get("question", "")))
            r += [f"{k}) {o.get('label', '')}" for k, o in enumerate(q.get("options") or [], 1) if isinstance(o, dict)]
    return "\n".join(r)


def _bloques(o):
    c = (o.get("message") or {}).get("content")
    return [b for b in c if isinstance(b, dict)] if isinstance(c, list) else []


def _imagenes(o):
    """Imágenes visibles de un mensaje: las que pegó la persona y los archivos que Claude le mandó. (clave, origen)"""
    r = []
    for b in _bloques(o):
        if b.get("type") == "image" and (b.get("source") or {}).get("type") == "base64":
            r.append(b["source"].get("data") or "")
        elif b.get("type") == "tool_use" and b.get("name", "").endswith("SendUserFile"):
            fs = (b.get("input") or {}).get("files")
            r += ["file:" + f for f in fs if isinstance(f, str) and f.lower().endswith(VISIBLES)] if isinstance(fs, list) else []
    return [(f"{o.get('timestamp')}/{i}{'v' * x.lower().endswith(VIDEOS)}", x) for i, x in enumerate(r)]      # con v: es un video


def _bytes(origen):
    if not origen.startswith("file:"):
        return base64.b64decode(origen)
    f = origen[5:]
    if f.lower().endswith(VIDEOS):      # de un video, un cuadro del primer segundo
        return subprocess.run(["ffmpeg", "-v", "error", "-ss", "1", "-i", f, "-frames:v", "1", "-f", "image2pipe", "-c:v", "png", "-"],
                              stdin=subprocess.DEVNULL, capture_output=True, timeout=15).stdout
    if os.path.getsize(f) > 40_000_000:
        return b""
    with open(f, "rb") as a:
        return a.read()


def imagenes(ident, claves):
    """{clave: bytes} de las imágenes pedidas; las que ya no existen no salen."""
    if not ID.fullmatch(ident):
        raise ValueError("id inválido")
    falta, r = set(claves), {}
    for ruta in glob.glob(f"{RAIZ}/*/{ident}.jsonl"):
        for o in _lineas(ruta, 16 * COLA):
            for k, x in _imagenes(o) if any(k.startswith(str(o.get("timestamp"))) for k in falta) else []:
                if k in falta:
                    try:
                        r[k] = _bytes(x)
                    except (OSError, ValueError, subprocess.SubprocessError):
                        pass
    return {k: v for k, v in r.items() if v}


def ruta_video(ident, clave):
    if not ID.fullmatch(ident):
        raise ValueError("id inválido")
    for ruta in glob.glob(f"{RAIZ}/*/{ident}.jsonl"):
        for o in _lineas(ruta, 16 * COLA):
            if clave.startswith(str(o.get("timestamp"))):
                for k, x in _imagenes(o):
                    if k == clave and x.startswith("file:") and os.path.isfile(x[5:]):
                        return x[5:]


_tarjetas = {}


def tarjeta(ident):
    """La tarjeta con botones que la app muestra al final de un turno: {q, ops}, o None si ya se contestó."""
    for ruta in glob.glob(f"{RAIZ}/*/{ident}.jsonl"):
        sello = (os.path.getmtime(ruta), os.path.getsize(ruta))
        if _tarjetas.get(ruta, (0,))[0] != sello:
            r = None
            for o in _lineas(ruta, 1 << 20):
                c = (o.get("message") or {}).get("content")
                bs = [b for b in c if isinstance(b, dict)] if isinstance(c, list) else []
                if o.get("type") == "user" and (isinstance(c, str) or any(b.get("type") != "tool_result" for b in bs)):
                    r = None                             # empezó otro turno
                for b in bs:
                    if b.get("type") == "tool_use" and str(b.get("name")).endswith("ccd_turn__wrap_up"):
                        e = b.get("input") or {}
                        ops = [a["label"] for a in e.get("actions") or [] if isinstance(a, dict) and a.get("label")]
                        r = {"q": e["ask"], "ops": ops[:4]} if e.get("ask") and ops else None
            _tarjetas[ruta] = (sello, r)
        return _tarjetas[ruta][1]


def _accion(b):
    """Qué está haciendo, en palabras: la descripción de la herramienta o el archivo que toca."""
    n, i = b.get("name", ""), b.get("input") or {}
    arch = os.path.basename(str(i.get("file_path") or i.get("path") or ""))
    if n in ("Read", "Grep", "Glob"):
        return f"Lee {arch}" if arch else "Busca en los archivos"
    if n in ("Edit", "Write", "NotebookEdit"):
        return f"Edita {arch}"
    if n == "ExitPlanMode":
        return "Tiene un plan para aprobar"
    if n == "AskUserQuestion":
        return _preguntas(i).replace("\n", " ") or "Te hizo una pregunta"
    if n.endswith("wrap_up"):
        return "Resume lo que hizo"
    return str(i.get("description") or "") or "Usa " + n.split("__")[-1].replace("_", " ")


def _modelo(m):
    r = re.match(r"claude-([a-z]+)-(\d+)-(\d{1,2})(?!\d)", m or "")
    return f"{r[1].capitalize()} {r[2]}.{r[3]}" if r else (m or "?")[:14]


def analizar(ruta, cola=COLA):
    s = {"id": os.path.basename(ruta)[:-6], "titulo": "", "proyecto": "", "estado": "quieta", "desde": 0, "inicio": 0,
         "ctx": 0, "bytes": os.path.getsize(ruta), "modelo": "?", "origen": "", "turno": 0, "accion": "", "ultimo": "", "pedido": ""}
    propio = auto = pedido = ""
    pend = {}
    for o in _lineas(ruta, cola):
        t, ty, m = _ts(o), o.get("type"), o.get("message")
        s["proyecto"] = os.path.basename(o["cwd"]) if o.get("cwd") else s["proyecto"]
        s["origen"] = o.get("entrypoint") or s["origen"]
        if ty == "custom-title":
            propio = o.get("customTitle") or propio
        elif ty == "ai-title":
            auto = o.get("aiTitle") or auto
        elif ty == "system" and o.get("subtype") == "turn_duration":
            s["turno"] = o.get("durationMs", 0) // 1000
        elif ty == "system" and o.get("subtype") == "compact_boundary":
            s["ctx"] = 0
        pedido = _pedido(_encolado(o)) or pedido
        if not isinstance(m, dict):
            continue
        if ty == "user":
            for b in m.get("content") if isinstance(m.get("content"), list) else []:
                if isinstance(b, dict) and b.get("type") == "tool_result":
                    pend.pop(b.get("tool_use_id"), None)
            if _es_prompt(o):
                txt = _limpio(_texto(m))
                if "[Request interrupted" in txt:
                    s.update(estado="quieta", desde=t, accion="Interrumpida")
                    pend.clear()
                    continue
                if not re.match(r"\[SYSTEM NOTIFICATION|Stop hook|Caveat:", txt):
                    pedido = _pedido(txt) or pedido
                if s["estado"] != "trabaja":
                    s["inicio"] = t
                s.update(estado="trabaja", desde=t, accion="Pensando")
            elif s["estado"] != "quieta":
                s.update(estado="trabaja", desde=t)
        elif ty == "assistant":
            if o.get("isApiErrorMessage"):
                s.update(estado="fallo", desde=t, accion="Error de la API", ultimo=_limpio(_texto(m)))
                continue
            if m.get("model") == "<synthetic>":
                continue
            u = m.get("usage") or {}
            s["ctx"] = sum(u.get(k) or 0 for k in ("input_tokens", "cache_read_input_tokens",
                                                    "cache_creation_input_tokens", "output_tokens")) or s["ctx"]
            s["modelo"] = _modelo(m.get("model"))
            s["ultimo"] = _limpio(_texto(m)) or s["ultimo"]
            for b in m.get("content") or []:
                if isinstance(b, dict) and b.get("type") == "tool_use":
                    pend[b.get("id")] = b.get("name", "")
                    s["accion"] = _accion(b)
            if m.get("stop_reason") in ("end_turn", "stop_sequence", "max_tokens"):
                if s["inicio"] and t > s["inicio"]:
                    s["turno"] = int(t - s["inicio"])
                s.update(estado="termino", desde=t)
                pend.clear()
            else:
                s.update(estado="trabaja", desde=t)
    if s["estado"] == "trabaja" and PREGUNTAS & set(pend.values()):
        s["estado"] = "permiso"                # accion ya trae la pregunta
    s["pedido"] = pedido
    s["titulo"] = propio or auto or pedido.replace("\n", " ")[:60] or s["proyecto"]
    return s


def _json(ruta):
    """JSON con caché por fecha: las fichas de la app se miran cada segundo."""
    try:
        m = os.path.getmtime(ruta)
        c = _cache.get(ruta)
        if not c or c[0] != m:
            with open(ruta) as f:
                c = _cache[ruta] = (m, json.load(f))
        return c[1] if isinstance(c[1], dict) else {}
    except (OSError, ValueError):
        return {}


def _app():
    """Fichas de la app de escritorio (título, fijada, archivada) por id de sesión."""
    ds = (_json(f) for r in APPS for f in glob.glob(r + "/claude-code-sessions/*/*/local_*.json"))
    return {d["cliSessionId"]: d for d in ds if d.get("cliSessionId")}


def _abiertas():
    """Sesiones con un proceso vivo; si hay dos, la que se movió de último."""
    v = {}
    for f in glob.glob(os.path.expanduser("~/.claude/sessions/*.json")):
        d = _json(f)
        try:
            os.kill(int(d["pid"]), 0)
        except (KeyError, ValueError, OSError):
            continue
        if d.get("updatedAt", 0) >= v.get(d.get("sessionId"), {}).get("updatedAt", 0):
            v[d.get("sessionId")] = d
    return v


def _completar(s, a, v):
    """Junta lo que sabe la app; None si no es una sesión que la persona siga (automática, archivada o cerrada)."""
    fija = bool(a.get("isStarred"))
    if a.get("isArchived") or not (fija or v or a or (s["origen"] == "cli" and time.time() - s["desde"] < 86400)):
        return None
    s = dict(s, fija=fija, abierta=bool(v), enfocada=(a.get("lastFocusedAt") or 0) / 1000, titulo=a.get("title") or v.get("name") or s["titulo"])
    st, t = v.get("status"), v.get("updatedAt", 0) / 1000
    if st == "waiting" and s["estado"] != "permiso":
        s.update(estado="permiso", desde=t, accion=str(v.get("waitingFor") or s["accion"]))
    elif s["estado"] == "trabaja" and (not v or (st == "idle" and t > s["desde"] + 3)):
        s["estado"] = "quieta"                 # se interrumpió o se cerró a medias
    return s


def sesiones():
    limite, out = time.time() - DIAS * 86400, []
    app, vivas = _app(), _abiertas()
    rutas = []
    for r in glob.glob(RAIZ + "/*/*.jsonl"):
        try:
            m = os.path.getmtime(r)
        except OSError:
            continue
        i = os.path.basename(r)[:-6]
        if ID.fullmatch(i) and (m > limite or i in vivas or app.get(i, {}).get("isStarred")):
            rutas.append((i in app or i in vivas, m, r))
    for _, m, r in sorted(rutas, reverse=True)[:MAXIMO * 2]:
        c = _cache.get(r)
        if not c or c[0] != m:
            s = analizar(r)
            if not (s["pedido"] and s["inicio"]) and s["bytes"] > COLA:      # turno muy largo: empezó más atrás de lo que se lee
                a = c[1] if c else analizar(r, 8 * COLA)
                s["pedido"], s["inicio"] = s["pedido"] or a["pedido"], s["inicio"] or a["inicio"]
            c = _cache[r] = (m, s)
        s = c[1]
        if s["estado"] == "trabaja" and time.time() - m > 1800 and vivas.get(s["id"], {}).get("status") != "busy":
            s = dict(s, estado="quieta")       # sin escribir en 30 min: se cerró a medias
        s = _completar(s, app.get(s["id"], {}), vivas.get(s["id"], {})) if s["desde"] else None
        if s:
            out.append(s)
    return sorted(out, key=lambda s: (not s["fija"], -s["desde"]))[:MAXIMO]


def chat(ident, n=400, minimo=40):
    """Los últimos mensajes de texto. Hay sesiones de cientos de MB: se lee solo el final, y más si trae pocos."""
    for cola in (COLA, 4 * COLA, 16 * COLA):
        msgs = _chat(ident, n, cola)
        if len(msgs) >= minimo:
            break
    return msgs


def _chat(ident, n, cola):
    if not ID.fullmatch(ident):
        raise ValueError("id inválido")
    rutas = glob.glob(f"{RAIZ}/*/{ident}.jsonl")
    msgs = []
    for o in _lineas(rutas[0], cola) if rutas else []:
        m, x = o.get("message"), _encolado(o)
        if x:
            msgs.append({"yo": True, "x": x, "t": o.get("timestamp") or "", "h": int(_ts(o)), "im": []})
        if not isinstance(m, dict) or o.get("type") not in ("user", "assistant"):
            continue
        yo = _es_prompt(o)
        if o["type"] == "user" and not yo:
            continue
        t = _limpio(_texto(m))
        for b in _bloques(o):
            if b.get("type") == "tool_use" and b.get("name") in PREGUNTAS:
                i = b.get("input") or {}
                t += "\n" + (_preguntas(i) or _limpio(str(i.get("plan") or "")))
        t, im = t.strip(), [k for k, _ in _imagenes(o)]
        if t or im:
            msgs.append({"yo": yo, "x": t, "t": o.get("timestamp") or "", "h": int(_ts(o)), "im": im})
    return msgs[-n:]


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["--imagenes"]:
        print(json.dumps({k: base64.b64encode(v).decode() for k, v in imagenes(a[1], a[2:]).items()}))
        sys.exit()
    print(json.dumps(chat(a[1]) if a[:1] == ["--chat"] else sesiones(), ensure_ascii=False))
