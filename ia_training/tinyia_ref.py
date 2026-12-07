"""Referencia numpy que espeja EspTinyIA operación a operación (float32 estricto).

Reglas: escalares np.float32, sin np.sum/np.mean/np.dot en float (salvo el modo
float no exacto, usado solo para paridad con torch), sin FMA, sin libm.
"""
import argparse, sys
import numpy as np

f32 = np.float32
i32 = np.int32


def hexf(s):
    return f32(float.fromhex(s))


LOG2E = hexf("0x1.715476p+0")
LN2_HI = hexf("0x1.62e4p-1")
LN2_LO = hexf("0x1.7f7d1cp-20")
C6 = hexf("0x1.6c16c2p-10")
C5 = hexf("0x1.111112p-7")
C4 = hexf("0x1.555556p-5")
C3 = hexf("0x1.555556p-3")
HALF, ONE, TWO = f32(0.5), f32(1.0), f32(2.0)
F127 = f32(127.0)
TWO_M24 = f32(2.0 ** -24)


def ti_exp(x):
    x = np.asarray(x, dtype=f32)
    x = np.minimum(np.maximum(x, f32(-87.0)), f32(88.0)).astype(f32)
    n = np.floor((x * LOG2E).astype(f32) + HALF).astype(f32)
    r = (x - (n * LN2_HI).astype(f32)).astype(f32)
    r = (r - (n * LN2_LO).astype(f32)).astype(f32)
    p = np.full_like(r, C6)
    for c in (C5, C4, C3, HALF, ONE, ONE):
        p = ((p * r).astype(f32) + c).astype(f32)
    s = ((n.astype(i32) + i32(127)) << i32(23)).astype(i32).view(f32)
    return (p * s).astype(f32)


def ti_sigmoid(x):
    x = np.asarray(x, dtype=f32)
    return (ONE / (ONE + ti_exp(-x)).astype(f32)).astype(f32)


def ti_tanh(x):
    x = np.asarray(x, dtype=f32)
    return ((TWO * ti_sigmoid((TWO * x).astype(f32))).astype(f32) - ONE).astype(f32)


def quant_unit(x):
    q = np.floor((x * F127).astype(f32) + HALF).astype(i32)
    return np.clip(q, -127, 127).astype(i32)


class QMat:
    def __init__(self, w, rs, b=None):
        self.w = np.asarray(w, dtype=np.int8)
        self.rs = np.asarray(rs, dtype=f32)
        self.b = None if b is None else np.asarray(b, dtype=f32)
        assert self.w.shape[1] <= 1040

    def matvec(self, xq):
        acc = (self.w.astype(i32) @ xq.astype(i32)).astype(i32)
        y = (acc.astype(f32) * self.rs).astype(f32)
        if self.b is not None:
            y = (y + self.b).astype(f32)
        return y


class RngXs:
    def __init__(self, seed):
        self.s = int(seed) & 0xFFFFFFFF or 0x9E3779B9

    def next(self):
        x = self.s
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.s = x
        return x


def fnv1a(ids):
    h = 2166136261
    for b in ids:
        h = ((h ^ int(b)) * 16777619) & 0xFFFFFFFF
    return h


def sample_topk(logits, temp, k, rng):
    n = len(logits)
    if temp <= 0:
        return int(np.argmax(logits))
    k = max(1, min(k, n, 64))
    inv_t = ONE / f32(temp)
    order = np.argsort(-logits, kind="stable")[:k]
    m = logits[order[0]]
    ssum = f32(0.0)
    e = []
    for i in order:
        d = f32(logits[i] - m)
        ei = ti_exp(f32(d * inv_t))[()]
        e.append(ei)
        ssum = f32(ssum + ei)
    u = f32(f32(rng.next() >> 8) * TWO_M24)
    target = f32(u * ssum)
    acc = f32(0.0)
    for j, i in enumerate(order):
        acc = f32(acc + e[j])
        if target < acc:
            return int(i)
    return int(order[-1])


class RefCharGru:
    """quant=True: espejo exacto de EspTinyIA. quant=False: float (paridad con torch)."""

    def __init__(self, npz, quant=True):
        d = np.load(npz) if isinstance(npz, str) else npz
        self.quant = quant
        self.V, self.H, self.L = int(d["V"]), int(d["H"]), int(d["L"])
        self.vocab = [str(c) for c in d["vocab"]]
        if quant:
            self.emb_q, self.emb_s = d["emb_q"], d["emb_s"].astype(f32)
            self.whh = [QMat(d["whh_q%d" % l], d["whh_rs%d" % l], d["bhh%d" % l]) for l in range(self.L)]
            self.wih = [None] + [QMat(d["wih_q%d" % l], d["wih_rs%d" % l], d["bih%d" % l]) for l in range(1, self.L)]
            self.out = QMat(d["out_q"], d["out_rs"], d["out_b"])
        else:
            self.table = d["f_table"].astype(f32)
            self.fwhh = [d["f_whh%d" % l].astype(f32) for l in range(self.L)]
            self.fbhh = [d["f_bhh%d" % l].astype(f32) for l in range(self.L)]
            self.fwih = [None] + [d["f_wih%d" % l].astype(f32) for l in range(1, self.L)]
            self.fbih = [None] + [d["f_bih%d" % l].astype(f32) for l in range(1, self.L)]
            self.fout, self.fob = d["f_out"].astype(f32), d["f_outb"].astype(f32)
        self.reset()

    def reset(self):
        self.h = [np.zeros(self.H, dtype=f32) for _ in range(self.L)]
        self.lg = np.zeros(self.V, dtype=f32)

    def _mv(self, W, b, x):
        return ((W @ x).astype(f32) + b).astype(f32)

    def step(self, tok):
        H = self.H
        for l in range(self.L):
            if self.quant:
                gh = self.whh[l].matvec(quant_unit(self.h[l]))
                if l == 0:
                    gi = (self.emb_q[tok].astype(f32) * self.emb_s[tok]).astype(f32)
                else:
                    gi = self.wih[l].matvec(quant_unit(self.h[l - 1]))
            else:
                gh = self._mv(self.fwhh[l], self.fbhh[l], self.h[l])
                gi = self.table[tok] if l == 0 else self._mv(self.fwih[l], self.fbih[l], self.h[l - 1])
            r = ti_sigmoid((gi[:H] + gh[:H]).astype(f32))
            z = ti_sigmoid((gi[H:2 * H] + gh[H:2 * H]).astype(f32))
            t = (r * gh[2 * H:]).astype(f32)
            n = ti_tanh((gi[2 * H:] + t).astype(f32))
            a = (ONE - z).astype(f32)
            b = (a * n).astype(f32)
            c = (z * self.h[l]).astype(f32)
            self.h[l] = (b + c).astype(f32)
        if self.quant:
            self.lg = self.out.matvec(quant_unit(self.h[-1]))
        else:
            self.lg = self._mv(self.fout, self.fob, self.h[-1])
        return self.lg

    def feed(self, ids):
        for t in ids:
            self.step(t)

    def encode(self, s):
        idx = {c: i for i, c in enumerate(self.vocab)}
        return [idx[c] for c in s if c in idx]

    def generate(self, prompt, n, mode="greedy", seed=1234, temp=0.8, topk=10, want_logits=False):
        self.reset()
        self.feed(self.encode(prompt))
        rng = RngXs(seed)
        ids, logs = [], []
        for i in range(n):
            lg = self.lg.copy()
            if want_logits:
                logs.append(lg)
            t = sample_topk(lg, 0.0 if mode == "greedy" else temp, topk, rng)
            ids.append(t)
            if i < n - 1:
                self.step(t)
        return ids, logs


def main():
    import config as C
    ap = argparse.ArgumentParser()
    ap.add_argument("--npz", default=C.MODEL_NPZ)
    ap.add_argument("--mode", default="greedy")
    ap.add_argument("--prompt", default=C.GOLDEN_PROMPT)
    ap.add_argument("--n", type=int, default=200)
    ap.add_argument("--seed", type=int, default=1234)
    ap.add_argument("--temp", type=float, default=0.8)
    ap.add_argument("--topk", type=int, default=10)
    ap.add_argument("--dump-logits")
    ap.add_argument("--ids", action="store_true")
    a = ap.parse_args()
    m = RefCharGru(a.npz)
    ids, logs = m.generate(a.prompt, a.n, a.mode, a.seed, a.temp, a.topk, want_logits=bool(a.dump_logits))
    if a.dump_logits:
        np.stack(logs).astype("<f4").tofile(a.dump_logits)
    if a.ids:
        print(" ".join(map(str, ids)))
    else:
        print(a.prompt + "".join(m.vocab[i] for i in ids))
    print("fnv1a=%u" % fnv1a(ids), file=sys.stderr)


if __name__ == "__main__":
    main()
