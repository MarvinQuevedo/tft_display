"""Reenvía al servidor del monitor lo que Claude Code entrega por stdin (hooks y línea de estado).
Nunca estorba: si el servidor no está, termina en silencio.
  --linea     imprime además la línea de estado
  --pregunta  espera a que la placa conteste una pregunta de opciones (la PC también la muestra: gana quien responda antes)
  --espera    al terminar un turno, espera un botón de consulta de la placa y con él despierta la sesión"""
import http.client, json, os, re, sys, time

crudo = sys.stdin.buffer.read()
try:
    d = json.loads(crudo)
except ValueError:
    sys.exit(0)
def pide(t):
    """¿El mensaje termina pidiendo algo? 2 = una decisión o aprobación, 1 = otra pregunta. El texto no sale de aquí."""
    fin = str(t or "")[-700:].lower()
    if re.search(r"¿\s*(lo|la|los|las|te|me|quieres|quer[eé]s|prefieres|cu[aá]l|apruebas|autorizas|confirmas|procedo|sigo|contin[uú]o|empiezo|hago|puedo|debo|instalo|activo|subo|guardo|borro|agrego|dejo|est[aá]s de acuerdo)\b[^?]*\?", fin) \
            or re.search(r"\b(si me dices|dime (si|cu[aá]l|qu[eé]|«)|conf[ií]rma|av[ií]same si|necesito tu (ok|aprobaci[oó]n|permiso)|shall i|should i|do you want|would you like)\b", fin):
        return 2
    return 1 if "?" in fin else 0


def pedir(d, seg):
    token = open(os.path.expanduser("~/.config/monitor-claude/token")).read().strip()
    h = http.client.HTTPConnection("127.0.0.1", 8788, timeout=seg)
    h.request("POST", "/", json.dumps(d), {"Authorization": "Bearer " + token})
    return h.getresponse().read()


if "--pregunta" in sys.argv or "--espera" in sys.argv:
    modo = "pregunta" if "--pregunta" in sys.argv else "espera"
    r, fin = None, time.time() + 43000
    while r is None:                             # si el servidor se reinicia, la espera se retoma sola
        try:
            r = pedir({modo: 1, "session_id": d.get("session_id"), "tool_input": d.get("tool_input") if modo == "pregunta" else None, "pide": pide(d.get("last_assistant_message"))}, 43000)
        except (OSError, http.client.HTTPException):
            if os.getppid() == 1 or time.time() > fin:
                sys.exit(0)
            time.sleep(3)
    if r and modo == "pregunta":
        ent = dict(d["tool_input"], answers=json.loads(r))
        print(json.dumps({"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": "allow", "updatedInput": ent}}}))
    elif r:
        print(r.decode(), file=sys.stderr)
        sys.exit(2)
    sys.exit(0)
if "--linea" in sys.argv:
    c = (d.get("context_window") or {}).get("used_percentage")
    r = d.get("rate_limits") or {}
    partes = [(d.get("model") or {}).get("display_name", "Claude")]
    if c is not None:
        partes.append(f"contexto {c:.0f}%")
    for k, n in (("five_hour", "5 h"), ("seven_day", "semana")):
        if (r.get(k) or {}).get("used_percentage") is not None:
            partes.append(f"{n} {r[k]['used_percentage']:.0f}%")
    print(" · ".join(partes), flush=True)
    d = {"rate_limits": r}
    if not r:
        sys.exit(0)
else:
    # Solo lo necesario: ni el prompt ni la respuesta salen por aquí
    ti = d.get("tool_input") if isinstance(d.get("tool_input"), dict) else {}
    d = {"hook_event_name": d.get("hook_event_name"), "session_id": d.get("session_id"), "tool_name": d.get("tool_name"),
         "tool_input": {k: str(ti[k])[:300] for k in ("description", "command", "file_path") if ti.get(k)}}
try:
    pedir(d, 1)
except OSError:
    pass
except http.client.HTTPException:
    pass
