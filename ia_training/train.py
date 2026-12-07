"""Entrenamiento TBPTT con estado de la char-GRU."""
import argparse, math, os, time
import numpy as np, torch, torch.nn.functional as F
import config as C
from model import CharGRU


def load(path):
    return torch.from_numpy(np.fromfile(path, dtype=np.uint8).astype(np.int64))


def lr_at(step, steps):
    if step < C.WARMUP:
        return C.LR_MAX * (step + 1) / C.WARMUP
    p = (step - C.WARMUP) / max(1, steps - C.WARMUP)
    return C.LR_MIN + 0.5 * (C.LR_MAX - C.LR_MIN) * (1 + math.cos(math.pi * min(1.0, p)))


class Streams:
    def __init__(self, data, B, T, dev):
        L = (len(data) - 1) // B
        self.x = data[:B * L + 1].to(dev)
        self.L, self.B, self.T, self.pos = L, B, T, 0
        self.dev = dev
        self.base = torch.arange(B, device=dev) * L

    def next(self):
        wrap = False
        if self.pos + self.T + 1 > self.L:
            self.pos, wrap = 0, True
        idx = self.base[:, None] + self.pos + torch.arange(self.T + 1, device=self.dev)[None, :]
        w = self.x[idx]
        self.pos += self.T
        return w[:, :-1], w[:, 1:], wrap


@torch.no_grad()
def evaluate(model, val, dev, maxc=200_000):
    model.eval()
    v = val[:maxc + 1].to(dev)
    h, tot, n = None, 0.0, 0
    for i in range(0, len(v) - 1, 1024):
        x = v[i:min(i + 1024, len(v) - 1)][None]
        y = v[i + 1:i + 1 + x.shape[1]][None]
        lg, h = model(x, h)
        tot += F.cross_entropy(lg[0], y[0], reduction="sum").item()
        n += y.shape[1]
    model.train()
    return tot / n


def make_step(model, opt, dev):
    def step(x, y, h, lr):
        for g in opt.param_groups:
            g["lr"] = lr
        lg, h = model(x, h)
        loss = F.cross_entropy(lg.reshape(-1, lg.shape[-1]), y.reshape(-1))
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), C.CLIP)
        opt.step()
        return loss, h.detach()
    return step


def sync(dev):
    if dev == "mps":
        torch.mps.synchronize()


def pick_device(train, args):
    best, bt = "cpu", 1e9
    for d in ["cpu"] + (["mps"] if torch.backends.mps.is_available() else []):
        torch.manual_seed(0)
        m = CharGRU(hidden=args.hidden, layers=args.layers).to(d)
        o = torch.optim.AdamW(m.parameters(), lr=1e-3, weight_decay=0.0)
        st, s = make_step(m, o, d), Streams(train, C.BATCH, C.SEQ_LEN, d)
        h = None
        for i in range(23):
            if i == 3:
                sync(d); t0 = time.time()
            x, y, _ = s.next()
            _, h = st(x, y, h, 1e-3)
        sync(d); dt = (time.time() - t0) / 20
        print("auto-device %s: %.3f s/paso" % (d, dt))
        if dt < bt:
            best, bt = d, dt
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--steps", type=int, default=C.STEPS)
    ap.add_argument("--device", default="auto")
    ap.add_argument("--hidden", type=int, default=C.HIDDEN)
    ap.add_argument("--layers", type=int, default=C.LAYERS)
    ap.add_argument("--out-dir", default=C.CKPT_DIR)
    args = ap.parse_args()
    train, val = load(C.TRAIN_BIN), load(C.VAL_BIN)
    dev = pick_device(train, args) if args.device == "auto" else args.device
    print("device:", dev)
    torch.manual_seed(0)
    model = CharGRU(hidden=args.hidden, layers=args.layers).to(dev)
    print("params:", model.n_params())
    opt = torch.optim.AdamW(model.parameters(), lr=C.LR_MAX, weight_decay=0.0)
    step_fn = make_step(model, opt, dev)
    streams = Streams(train, C.BATCH, C.SEQ_LEN, dev)
    os.makedirs(args.out_dir, exist_ok=True)
    h, best, t0, run = None, 1e9, time.time(), 0.0
    meta = dict(hidden=args.hidden, layers=args.layers, emb=C.EMB, vocab=C.V)
    for step in range(args.steps):
        x, y, wrap = streams.next()
        if wrap:
            h = None
        elif h is not None:
            mask = (torch.rand(C.BATCH, device=dev) >= 0.02).float()[None, :, None]
            h = h * mask
        loss, h = step_fn(x, y, h, lr_at(step, args.steps))
        run = loss.item() if step == 0 else 0.98 * run + 0.02 * loss.item()
        if (step + 1) % 250 == 0 or step + 1 == args.steps:
            vl = evaluate(model, val, dev)
            el = time.time() - t0
            eta = el / (step + 1) * (args.steps - step - 1)
            print("step %d/%d train %.4f val %.4f nats (%.3f bpc) %.2f st/s eta %.0fs"
                  % (step + 1, args.steps, run, vl, vl / math.log(2), (step + 1) / el, eta), flush=True)
            sd = {k: v.detach().cpu() for k, v in model.state_dict().items()}
            torch.save(dict(state=sd, meta=meta, val=vl, step=step + 1), os.path.join(args.out_dir, "last.pt"))
            if vl < best:
                best = vl
                torch.save(dict(state=sd, meta=meta, val=vl, step=step + 1), os.path.join(args.out_dir, "best.pt"))
    print("TOTAL train time: %.1f s device=%s best val=%.4f" % (time.time() - t0, dev, best))


if __name__ == "__main__":
    main()
