"""Generación con el modelo float (torch)."""
import argparse, torch
import config as C
from model import CharGRU


def load_model(path):
    ck = torch.load(path, map_location="cpu")
    m = CharGRU(hidden=ck["meta"]["hidden"], layers=ck["meta"]["layers"])
    m.load_state_dict(ck["state"])
    return m.eval(), ck


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ckpt", default=C.CKPT_DIR + "/best.pt")
    ap.add_argument("--prompt", default=C.GOLDEN_PROMPT)
    ap.add_argument("--n", type=int, default=400)
    ap.add_argument("--temp", type=float, default=0.8)
    ap.add_argument("--topk", type=int, default=10)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    m, _ = load_model(a.ckpt)
    torch.manual_seed(a.seed)
    idx = {c: i for i, c in enumerate(C.VOCAB)}
    ids = [idx[c] for c in a.prompt if c in idx]
    out = list(a.prompt)
    with torch.no_grad():
        lg, h = m(torch.tensor([ids]))
        lg = lg[0, -1]
        for _ in range(a.n):
            if a.temp <= 0:
                t = int(lg.argmax())
            else:
                v, ix = torch.topk(lg / a.temp, a.topk)
                t = int(ix[torch.multinomial(torch.softmax(v, -1), 1)])
            out.append(C.VOCAB[t])
            lg, h = m(torch.tensor([[t]]), h)
            lg = lg[0, -1]
    print("".join(out))


if __name__ == "__main__":
    main()
