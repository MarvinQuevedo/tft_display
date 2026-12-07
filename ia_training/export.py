"""Exporta best.pt -> export/model_q.npz + ../ia_texto_esp32/model_weights.h"""
import argparse, math, os, sys, time
import numpy as np, torch
import config as C
from model import CharGRU
from tinyia_ref import RefCharGru, fnv1a, f32


def qrows(w, scale_div):
    """Cuantiza por filas. Devuelve (q int8, rowscale float32)."""
    w = w.astype(np.float32)
    amax = np.abs(w).max(axis=1)
    s = (amax / f32(127.0)).astype(np.float32)
    s[s == 0] = f32(1.0)
    q = np.clip(np.rint(w / s[:, None]), -127, 127).astype(np.int8)
    rs = (s / f32(127.0)).astype(np.float32) if scale_div else s
    return q, rs


def log_softmax_nll(logits, y):
    l = logits.astype(np.float64)
    m = l.max()
    return float(m + np.log(np.exp(l - m).sum()) - l[y])


def carr(name, a, ctype, per=32):
    flat = a.reshape(-1)
    lines = []
    for i in range(0, len(flat), per):
        ch = flat[i:i + per]
        if ctype == "int8_t":
            lines.append("  " + ",".join("%d" % int(v) for v in ch) + ",")
        else:
            lines.append("  " + ",".join(float(np.float32(v)).hex() + "f" for v in ch) + ",")
    return "alignas(4) static const %s %s[%d] = {\n%s\n};\n" % (ctype, name, len(flat), "\n".join(lines))


def cstr(s):
    o = ""
    for ch in s:
        if ch == "\n": o += "\\n"
        elif ch == '"': o += '\\"'
        elif ch == "\\": o += "\\\\"
        elif ord(ch) < 128: o += ch
        else:
            o += "".join("\\%03o" % b for b in ch.encode("utf-8"))
    return '"' + o + '"'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ckpt", default=C.CKPT_DIR + "/best.pt")
    ap.add_argument("--out-dir", default=C.EXPORT_DIR)
    ap.add_argument("--header", default=C.WEIGHTS_H)
    ap.add_argument("--name", default="quijote-gru")
    ap.add_argument("--val-chars", type=int, default=50000)
    a = ap.parse_args()
    ck = torch.load(a.ckpt, map_location="cpu")
    meta = ck["meta"]
    m = CharGRU(hidden=meta["hidden"], layers=meta["layers"]).eval()
    m.load_state_dict(ck["state"])
    H, L, V = meta["hidden"], meta["layers"], meta["vocab"]
    sd = {k: v.detach().double().numpy() for k, v in m.state_dict().items()}
    g = lambda k: sd[k].astype(np.float32)

    # plegado de embedding en capa 1 (en float64 y luego a float32)
    table = (sd["emb.weight"] @ sd["gru.weight_ih_l0"].T + sd["gru.bias_ih_l0"]).astype(np.float32)
    d = dict(V=V, H=H, L=L, vocab=np.array(C.VOCAB))
    d["f_table"] = table
    for l in range(L):
        d["f_whh%d" % l], d["f_bhh%d" % l] = g("gru.weight_hh_l%d" % l), g("gru.bias_hh_l%d" % l)
        if l:
            d["f_wih%d" % l], d["f_bih%d" % l] = g("gru.weight_ih_l%d" % l), g("gru.bias_ih_l%d" % l)
    d["f_out"], d["f_outb"] = g("out.weight"), g("out.bias")

    # 1. paridad torch <-> ref float
    val = np.fromfile(C.VAL_BIN, dtype=np.uint8)
    seq = val[:300]
    with torch.no_grad():
        tl, _ = m(torch.from_numpy(seq.astype(np.int64))[None])
    tl = tl[0].numpy()
    rf = RefCharGru(d, quant=False)
    rl = np.stack([rf.step(int(t)).copy() for t in seq])
    par = float(np.abs(tl - rl).max())
    print("paridad torch vs ref-float (300 pasos): max|d| = %.3e" % par)
    assert par < 1e-4, "paridad fallida"

    # 3. cuantizacion
    d["emb_q"], d["emb_s"] = qrows(table, False)
    for l in range(L):
        d["whh_q%d" % l], d["whh_rs%d" % l] = qrows(g("gru.weight_hh_l%d" % l), True)
        d["bhh%d" % l] = g("gru.bias_hh_l%d" % l)
        if l:
            d["wih_q%d" % l], d["wih_rs%d" % l] = qrows(g("gru.weight_ih_l%d" % l), True)
            d["bih%d" % l] = g("gru.bias_ih_l%d" % l)
    d["out_q"], d["out_rs"] = qrows(g("out.weight"), True)
    d["out_b"] = g("out.bias")
    os.makedirs(a.out_dir, exist_ok=True)
    npz = os.path.join(a.out_dir, "model_q.npz")
    np.savez(npz, **d)
    print("guardado", npz)

    # 5. loss float vs int8 en val
    n = a.val_chars
    with torch.no_grad():
        lg, _ = m(torch.from_numpy(val[:n].astype(np.int64))[None])
    lg = lg[0].numpy()
    lf = float(np.mean([log_softmax_nll(lg[i], int(val[i + 1])) for i in range(n - 1)]))
    rq = RefCharGru(npz, quant=True)
    t0 = time.time()
    tot = 0.0
    for i in range(n - 1):
        tot += log_softmax_nll(rq.step(int(val[i])), int(val[i + 1]))
    lq = tot / (n - 1)
    print("val loss (%d chars) float=%.4f int8=%.4f delta=%+.4f  (%.0fs)" % (n, lf, lq, lq - lf, time.time() - t0))
    assert lq - lf <= 0.05, "degradacion int8 excesiva"

    # 6. hashes dorados
    gid, _ = rq.generate(C.GOLDEN_PROMPT, C.GOLDEN_N, "greedy")
    sid, _ = rq.generate(C.GOLDEN_PROMPT, C.GOLDEN_N, "sample", **C.GOLDEN_SAMPLE)
    hg, hs = fnv1a(gid), fnv1a(sid)
    print("hash greedy 0x%08x  sample 0x%08x" % (hg, hs))
    print("greedy:", C.GOLDEN_PROMPT + "".join(C.VOCAB[i] for i in gid)[:200].replace("\n", "/"))

    # 7. header
    arrays, nbytes, nw = [], 0, 0
    def add(name, arr, ctype):
        nonlocal nbytes, nw
        arrays.append(carr(name, arr, ctype))
        nbytes += arr.size * (1 if ctype == "int8_t" else 4)
        if ctype == "int8_t": nw += arr.size
    add("mw_emb_q", d["emb_q"], "int8_t"); add("mw_emb_s", d["emb_s"], "float")
    for l in range(L):
        add("mw_whh_q%d" % l, d["whh_q%d" % l], "int8_t"); add("mw_whh_rs%d" % l, d["whh_rs%d" % l], "float")
        add("mw_bhh%d" % l, d["bhh%d" % l], "float")
        if l:
            add("mw_wih_q%d" % l, d["wih_q%d" % l], "int8_t"); add("mw_wih_rs%d" % l, d["wih_rs%d" % l], "float")
            add("mw_bih%d" % l, d["bih%d" % l], "float")
    add("mw_out_q", d["out_q"], "int8_t"); add("mw_out_rs", d["out_rs"], "float"); add("mw_out_b", d["out_b"], "float")
    nf = (nbytes - nw) // 4

    def qm(w, rs, b, rows, cols):
        return "{%s, %s, %s, %d, %d}" % (w, rs, b, rows, cols)
    z = "{nullptr, nullptr, nullptr, 0, 0}"
    layers = []
    for l in range(L):
        wih = z if l == 0 else qm("mw_wih_q%d" % l, "mw_wih_rs%d" % l, "mw_bih%d" % l, 3 * H, H)
        layers.append("    { %s,\n      %s }" % (wih, qm("mw_whh_q%d" % l, "mw_whh_rs%d" % l, "mw_bhh%d" % l, 3 * H, H)))
    utf8 = ",\n".join("  " + cstr(c) for c in C.VOCAB)
    cp = ", ".join("0x%02X" % C.cp437_of(c) for c in C.VOCAB)
    cpu = ", ".join("0x%02X" % C.cp437_upper_of(c) for c in C.VOCAB)
    hdr = """// Generado por ia_training/export.py -- NO editar a mano.
#pragma once
#include <stdint.h>
#include <EspTinyIA.h>

#define MODEL_NAME   "%s"
#define MODEL_VOCAB  %d
#define MODEL_HIDDEN %d
#define MODEL_LAYERS %d
#define MODEL_PARAMS %d      // pesos int8 desplegados
#define MODEL_BYTES  %d      // int8 + floats (rowscale, bias)
#define MODEL_VAL_LOSS_F %.4ff
#define MODEL_VAL_LOSS_Q %.4ff

#define MODEL_GOLDEN_PROMPT "%s"
#define MODEL_GOLDEN_N %d
#define MODEL_GOLDEN_GREEDY_HASH 0x%08xu
#define MODEL_GOLDEN_SAMPLE_HASH 0x%08xu
#define MODEL_GOLDEN_SEED %du
#define MODEL_GOLDEN_TEMP %sf
#define MODEL_GOLDEN_TOPK %d

static const char* const MODEL_VOCAB_UTF8[MODEL_VOCAB] = {
%s
};
// Codificacion CP437 (tft.cp437(true)), minusculas y mayusculas de pantalla
static const uint8_t MODEL_VOCAB_CP437[MODEL_VOCAB] = { %s };
static const uint8_t MODEL_VOCAB_CP437_UPPER[MODEL_VOCAB] = { %s };

%s
static const tinyia::TiCharGruModel MODEL = {
  MODEL_NAME, MODEL_VOCAB, MODEL_HIDDEN, MODEL_LAYERS,
  %s,
  {
%s
  },
  %s
};
""" % (a.name, V, H, L, nw, nbytes, lf, lq, C.GOLDEN_PROMPT, C.GOLDEN_N, hg, hs,
       C.GOLDEN_SAMPLE["seed"], repr(C.GOLDEN_SAMPLE["temp"]), C.GOLDEN_SAMPLE["topk"],
       utf8, cp, cpu, "".join(arrays),
       qm("mw_emb_q", "mw_emb_s", "nullptr", V, 3 * H), ",\n".join(layers),
       qm("mw_out_q", "mw_out_rs", "mw_out_b", V, H))
    os.makedirs(os.path.dirname(os.path.abspath(a.header)), exist_ok=True)
    open(a.header, "w").write(hdr)
    print("=== resumen === V=%d H=%d L=%d  params(float,train)=%d  pesos int8=%d  floats=%d  bytes=%d  header=%d B"
          % (V, H, L, m.n_params(), nw, nf, nbytes, os.path.getsize(a.header)))


if __name__ == "__main__":
    main()
