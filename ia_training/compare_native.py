"""Compara la referencia numpy con el binario nativo: ids y logits bit-idénticos."""
import os, subprocess, sys, tempfile
import numpy as np
import config as C
from tinyia_ref import RefCharGru

CASES = [
    ("greedy 1000", dict(mode="greedy", n=1000, seed=0, temp=0.0, topk=10)),
    ("sample seed 1234", dict(mode="sample", n=1000, seed=1234, temp=0.8, topk=10)),
    ("sample seed 42", dict(mode="sample", n=1000, seed=42, temp=0.8, topk=10)),
    ("sample seed 7", dict(mode="sample", n=1000, seed=7, temp=0.8, topk=10)),
    ("sample temp 1.0 k=V", dict(mode="sample", n=1000, seed=99, temp=1.0, topk=C.V)),
]


def main():
    ref = RefCharGru(C.MODEL_NPZ)
    bad = 0
    for name, c in CASES:
        ids, logs = ref.generate(C.GOLDEN_PROMPT, c["n"], c["mode"], c["seed"], c["temp"], c["topk"], want_logits=True)
        rl = np.stack(logs).astype("<f4")
        with tempfile.NamedTemporaryFile(suffix=".bin") as f:
            out = subprocess.run([C.NATIVE_BIN, "--mode", c["mode"], "--n", str(c["n"]), "--seed", str(c["seed"]),
                                  "--temp", str(c["temp"]), "--topk", str(c["topk"]), "--ids",
                                  "--dump-logits", f.name, "--prompt", C.GOLDEN_PROMPT],
                                 capture_output=True, text=True, check=True).stdout
            nl = np.fromfile(f.name, dtype="<f4").reshape(-1, C.V)
        nids = [int(t) for t in out.split()]
        same_ids = sum(1 for a, b in zip(ids, nids) if a == b)
        lok = nl.shape == rl.shape and np.array_equal(nl, rl)
        maxd = float(np.abs(nl - rl).max()) if nl.shape == rl.shape else float("nan")
        print("%-22s ids %d/%d  logits max|d|=%s  %s" % (name, same_ids, c["n"], maxd, "OK" if lok and ids == nids else "DIFF"))
        if not (lok and ids == nids):
            bad += 1
            if nl.shape == rl.shape:
                dif = np.argwhere((nl != rl).any(axis=1))
                print("   primer paso distinto:", int(dif[0][0]) if len(dif) else None)
            for i, (a, b) in enumerate(zip(ids, nids)):
                if a != b:
                    print("   primer id distinto en paso", i, a, b); break
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
