"""Agrega (o quita, con --quitar) los hooks del monitor en ~/.claude/settings.json, con copia antes."""
import json, os, pathlib, shutil, sys, time

p = pathlib.Path(os.path.expanduser("~/.claude/settings.json"))
hook = pathlib.Path(__file__).resolve().parent / "hook.py"
cmd = f"python3 -I {hook}"
d = json.loads(p.read_text()) if p.exists() else {}
if p.exists():
    copia = p.with_name(f"settings.json.antes-monitor-{time.strftime('%Y%m%d-%H%M%S')}")
    shutil.copy2(p, copia)
    print("copia:", copia)
hs = d.setdefault("hooks", {})
for ev in ("UserPromptSubmit", "PermissionRequest", "Stop", "StopFailure", "SessionEnd"):
    hs[ev] = [g for g in hs.get(ev, []) if not any(str(hook) in h.get("command", "") for h in g.get("hooks", []))]
    if "--quitar" not in sys.argv:
        hs[ev].append({"hooks": [{"type": "command", "command": cmd, "async": True, "timeout": 5}]})
        if ev == "PermissionRequest":          # solo las preguntas de opciones; los permisos se siguen dando en la PC
            hs[ev].append({"matcher": "AskUserQuestion", "hooks": [{"type": "command", "command": cmd + " --pregunta", "timeout": 3600}]})
        if ev == "Stop":
            hs[ev].append({"hooks": [{"type": "command", "command": cmd + " --espera", "asyncRewake": True, "timeout": 43200}]})
    if not hs[ev]:
        del hs[ev]
if not hs:
    del d["hooks"]
mia = str(hook) in (d.get("statusLine") or {}).get("command", "")
if "--quitar" in sys.argv:
    if mia:
        del d["statusLine"]
elif mia or "statusLine" not in d:
    d["statusLine"] = {"type": "command", "command": cmd + " --linea"}
else:
    print("ya tienes una línea de estado propia: no la toco (sin cuota en la placa)")
t = p.with_name("settings.json.nuevo")
t.write_text(json.dumps(d, indent=2, ensure_ascii=False) + "\n")
t.replace(p)
print("hooks:", list(d.get("hooks", {})), "| línea de estado:", "statusLine" in d)
