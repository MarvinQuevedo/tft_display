import torch, torch.nn as nn
import config as C


class CharGRU(nn.Module):
    def __init__(self, vocab=C.V, emb=C.EMB, hidden=C.HIDDEN, layers=C.LAYERS, dropout=C.DROPOUT):
        super().__init__()
        self.vocab, self.emb_dim, self.hidden, self.layers = vocab, emb, hidden, layers
        self.emb = nn.Embedding(vocab, emb)
        self.gru = nn.GRU(emb, hidden, num_layers=layers, batch_first=True,
                          dropout=dropout if layers > 1 else 0.0)
        self.out = nn.Linear(hidden, vocab)

    def forward(self, x, h=None):
        y, h = self.gru(self.emb(x), h)
        return self.out(y), h

    def n_params(self):
        return sum(p.numel() for p in self.parameters())
