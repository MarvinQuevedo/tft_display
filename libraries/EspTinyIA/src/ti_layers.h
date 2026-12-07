#pragma once
#include <stdint.h>
#include "ti_quant.h"

namespace tinyia {

// out[j] = (float)table.w[tok][j] * table.rowscale[tok]  (table.cols floats)
void ti_embedding_q8(const TiQMatrix& table, int tok, float* out);

// Una celda GRU (orden PyTorch, gates [r,z,n]).
// gi: ya calculado (3H). gh: W_hh*q(h_old)+b_hh (3H). h se actualiza in situ.
void ti_gru_gates(const float* gi, const float* gh, float* h, int H);

void ti_softmax(float* x, int n, float temp);
void ti_rmsnorm(const float* x, const float* g, float* y, int n, float eps);
}
