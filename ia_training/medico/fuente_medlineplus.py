#!/usr/bin/env python3
"""MedlinePlus (NLM, dominio público): temas de salud en español -> glosario JSONL.

Uso: python -I fuente_medlineplus.py <mplus_topics.xml> <salida.jsonl>
"""
import html, json, re, sys
import xml.etree.ElementTree as ET

def limpiar(h):
    h = re.sub(r"<li[^>]*>", "\n- ", h)
    h = re.sub(r"</p>|<br\s*/?>|</ul>|</ol>", "\n", h)
    t = html.unescape(re.sub(r"<[^>]+>", "", h))
    lineas = [re.sub(r"[ \t]+", " ", l).strip() for l in t.split("\n")]
    lineas = [l for l in lineas if l and not re.match(r"^(NIH|CDC|FDA|NLM|AHRQ|HHS|Centros|Institutos?|Instituto)\b.*:", l)]
    return "\n".join(lineas)

def main(src, out):
    n = 0
    with open(out, "w") as f:
        for _, el in ET.iterparse(src):
            if el.tag != "health-topic":
                continue
            if el.get("language") == "Spanish":
                fs = el.findtext("full-summary") or ""
                d = limpiar(fs)
                if d:
                    alias = [a.text.strip() for a in el.findall("also-called") if a.text]
                    alias += [a.text.strip() for a in el.findall("see-reference") if a.text]
                    f.write(json.dumps({"termino": el.get("title"), "alias": alias, "def": d,
                                        "fuente": "MedlinePlus", "url": el.get("url")}, ensure_ascii=False) + "\n")
                    n += 1
            el.clear()
    print(f"MedlinePlus: {n} temas en español")

if __name__ == "__main__":
    main(*sys.argv[1:3])
