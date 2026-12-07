#!/usr/bin/env python3
"""Wikipedia en español (CC BY-SA): introducción de artículos de categorías médicas -> JSONL.

Uso: python -I fuente_wikipedia.py <salida.jsonl> [profundidad=2]
"""
import json, re, sys, time, urllib.parse, urllib.request

API = "https://es.wikipedia.org/w/api.php"
UA = {"User-Agent": "tinyia-glosario/0.1 (proyecto educativo ESP32)"}
RAICES = ["Enfermedades", "Anatomía humana", "Fármacos", "Enfermería", "Síntomas", "Signos clínicos",
          "Procedimientos médicos", "Pruebas diagnósticas", "Infecciones", "Trastornos mentales",
          "Primeros auxilios", "Términos médicos", "Fisiología humana", "Lesiones", "Vacunas",
          "Hormonas", "Analgésicos", "Antibióticos", "Cáncer", "Signos vitales"]

# categorías que traen biografías, historia, obras, etc. (no conceptos médicos)
EXCLUIR = re.compile(r"(?i)fallecid|personas|médicos de|enfermer[oa]s de|por país|por continente|historia|películas|"
                     r"libros|obras|revistas|organizaciones|empresas|hospitales|premios|personajes|en la ficción|"
                     r"cultura|arte|música|epidemias en|pandemia de|sobrevivientes|víctimas|wikiproyecto|plantillas|"
                     r"universidades|escuelas|sociedades|años|siglo|marcas|esbozos|controversias|legislación|religión")

def get(**p):
    p.update(format="json", formatversion=2)
    for intento in range(5):
        try:
            with urllib.request.urlopen(urllib.request.Request(API + "?" + urllib.parse.urlencode(p), headers=UA), timeout=30) as r:
                return json.load(r)
        except Exception as e:
            time.sleep(2 + 3 * intento)
    return {}

def miembros(cat):
    pags, subs, cont = [], [], {}
    while True:
        d = get(action="query", list="categorymembers", cmtitle="Categoría:" + cat, cmlimit=500,
                cmtype="page|subcat", **cont)
        for m in d.get("query", {}).get("categorymembers", []):
            (pags if m["ns"] == 0 else subs if m["ns"] == 14 else []).append(m["title"].split(":", 1)[-1] if m["ns"] == 14 else m["title"])
        if "continue" not in d:
            return pags, subs
        cont = {"cmcontinue": d["continue"]["cmcontinue"]}
        time.sleep(0.1)

def main(out, prof=2):
    vistos_cat, titulos = set(), []
    nivel = list(RAICES)
    for p in range(int(prof) + 1):
        sig = []
        for c in nivel:
            if c in vistos_cat or EXCLUIR.search(c):
                continue
            vistos_cat.add(c)
            pags, subs = miembros(c)
            titulos += pags; sig += subs
            time.sleep(0.05)
        print(f"nivel {p}: {len(vistos_cat)} categorías, {len(set(titulos))} artículos", flush=True)
        nivel = sig
    titulos = sorted(set(t for t in titulos if not t.startswith(("Anexo:", "Lista"))))
    n = 0
    with open(out, "w") as f:
        for i in range(0, len(titulos), 20):
            lote = titulos[i:i + 20]
            d = get(action="query", prop="extracts", exintro=1, explaintext=1, exlimit=20, redirects=1,
                    titles="|".join(lote))
            for pg in d.get("query", {}).get("pages", []):
                ex = (pg.get("extract") or "").strip()
                if len(ex) >= 60:
                    f.write(json.dumps({"termino": pg["title"], "alias": [], "def": ex, "fuente": "Wikipedia",
                                        "url": "https://es.wikipedia.org/wiki/" + pg["title"].replace(" ", "_")},
                                       ensure_ascii=False) + "\n")
                    n += 1
            if i % 1000 == 0:
                print(f"extractos {i}/{len(titulos)} -> {n}", flush=True)
            time.sleep(0.1)
    print(f"Wikipedia: {n} artículos")

if __name__ == "__main__":
    main(*sys.argv[1:])
