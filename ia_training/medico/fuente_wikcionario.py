#!/usr/bin/env python3
"""Wikcionario (CC BY-SA): acepciones en español marcadas como medicina/anatomía/... -> JSONL.

Uso: python -I fuente_wikcionario.py <eswiktionary.xml.bz2> <salida.jsonl>
"""
import bz2, json, re, sys
import xml.etree.ElementTree as ET

TEMAS = {"medicina", "anatomía", "enfermedades", "farmacología", "fisiología", "patología",
         "cirugía", "enfermería", "odontología", "ginecología", "obstetricia", "cardiología",
         "neurología", "dermatología", "oftalmología", "pediatría", "psiquiatría", "oncología",
         "traumatología", "urología", "nefrología", "medicamentos", "síntomas", "virología",
         "bacteriología", "inmunología", "hematología", "epidemiología", "toxicología"}

def wikilimpio(t):
    t = re.sub(r"\{\{plm\|([^}|]*)\}\}", lambda m: m.group(1)[:1].upper() + m.group(1)[1:], t)
    t = re.sub(r"\{\{(?:l|l\+|impropia|plural|sustantivo de verbo|adjetivo de verbo)\|(?:es\|)?([^}|]*)[^}]*\}\}", r"\1", t)
    t = re.sub(r"\{\{[^{}]*\}\}", "", t)
    t = re.sub(r"\[\[(?:[^\]|]*\|)?([^\]]*)\]\]", r"\1", t)
    t = re.sub(r"<ref[^>]*/>|<ref[^>]*>.*?</ref>|<[^>]+>|'''?", "", t)
    return re.sub(r"\s+", " ", t).strip(" ;")

def acepciones(texto):
    m = re.search(r"==\s*\{\{lengua\|es\}\}\s*==(.*?)(?=\n==\s*\{\{lengua\||\Z)", texto, re.S)
    if not m:
        return []
    out = []
    for linea in m.group(1).split("\n"):
        if not linea.startswith(";"):
            continue
        csem = re.findall(r"\{\{csem\|([^}]*)\}\}", linea)
        temas = {x.strip() for c in csem for x in c.split("|") if "=" not in x}
        if not temas & TEMAS:
            continue
        d = linea.split(":", 1)[1] if ":" in linea else ""
        d = wikilimpio(d)
        if len(d) >= 15:
            out.append(d[0].upper() + d[1:])
    return out

def main(src, out):
    n = 0
    ns = "{http://www.mediawiki.org/xml/export-0.11/}"
    with bz2.open(src) as fh, open(out, "w") as f:
        for _, el in ET.iterparse(fh):
            if not el.tag.endswith("}page"):
                continue
            tit = el.find(f"{ns}title")
            txt = el.find(f"{ns}revision/{ns}text")
            if tit is not None and txt is not None and txt.text and ":" not in tit.text:
                acs = acepciones(txt.text)
                if acs:
                    d = "\n".join(f"{i+1}. {a}" for i, a in enumerate(acs)) if len(acs) > 1 else acs[0]
                    f.write(json.dumps({"termino": tit.text, "alias": [], "def": d, "fuente": "Wikcionario",
                                        "url": "https://es.wiktionary.org/wiki/" + tit.text.replace(" ", "_")},
                                       ensure_ascii=False) + "\n")
                    n += 1
            el.clear()
    print(f"Wikcionario: {n} términos médicos")

if __name__ == "__main__":
    main(*sys.argv[1:3])
