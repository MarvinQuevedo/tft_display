"""Descarga pg2000.txt, limpia, mapea al vocabulario fijo y genera train/val."""
import collections, hashlib, json, os, re, sys, unicodedata, urllib.request
import numpy as np
import config as C

MAP = {"—": "-", "–": "-", "‐": "-", "‑": "-", "«": '"', "»": '"', "“": '"', "”": '"',
       "‘": "'", "’": "'", "à": "á", "è": "é", "ì": "í", "ò": "ó", "ù": "ú", "ï": "i",
       "…": "..."}


def download():
    if not os.path.exists(C.RAW_PATH):
        os.makedirs(os.path.dirname(C.RAW_PATH), exist_ok=True)
        print("descargando", C.URL)
        req = urllib.request.Request(C.URL, headers={"User-Agent": "tinyia-dataset/0.1"})
        with urllib.request.urlopen(req, timeout=60) as r:
            data = r.read()
        open(C.RAW_PATH, "wb").write(data)
    raw = open(C.RAW_PATH, "rb").read()
    print("raw: %d bytes sha256=%s" % (len(raw), hashlib.sha256(raw).hexdigest()))
    return raw.decode("utf-8")


def clean(txt):
    txt = txt.lstrip("﻿")
    txt = txt.replace("\r\n", "\n").replace("\r", "\n")
    m1 = re.search(r"\*\*\* ?START OF (THE|THIS) PROJECT GUTENBERG[^\n]*\n", txt)
    m2 = re.search(r"\*\*\* ?END OF (THE|THIS) PROJECT GUTENBERG", txt)
    assert m1 and m2, "marcadores de Gutenberg no encontrados"
    txt = txt[m1.end():m2.start()]
    txt = unicodedata.normalize("NFC", txt).lower()
    for k, v in MAP.items():
        txt = txt.replace(k, v)
    txt = re.sub(r"[0-9]", "", txt)
    paras = re.split(r"\n\s*\n", txt)
    out = []
    for p in paras:
        p = re.sub(r"\s+", " ", p).strip()
        if p:
            out.append(p)
    return "\n".join(out) + "\n"


def main():
    txt = clean(download())
    idx = {c: i for i, c in enumerate(C.VOCAB)}
    dropped = collections.Counter(c for c in txt if c not in idx)
    nd = sum(dropped.values())
    print("caracteres tras limpieza:", len(txt), " descartados:", nd,
          "(%.4f%%)" % (100.0 * nd / len(txt)))
    print("descartes:", dict(dropped.most_common(30)))
    assert nd / len(txt) < 0.001, "demasiados descartes"
    ids = np.array([idx[c] for c in txt if c in idx], dtype=np.uint8)
    n_val = int(len(ids) * C.VAL_FRAC)
    train, val = ids[:-n_val], ids[-n_val:]
    os.makedirs(C.DATA_DIR, exist_ok=True)
    train.tofile(C.TRAIN_BIN); val.tofile(C.VAL_BIN)
    json.dump({"vocab": C.VOCAB}, open(C.VOCAB_JSON, "w"), ensure_ascii=False)
    print("V=%d  total=%d  train=%d  val=%d" % (C.V, len(ids), len(train), len(val)))
    print("--- muestra ---")
    print("".join(C.VOCAB[i] for i in ids[20000:20300]))


if __name__ == "__main__":
    main()
