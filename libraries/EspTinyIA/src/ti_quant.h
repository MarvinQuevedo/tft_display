#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ti_math.h"

namespace tinyia {

struct TiQMatrix {
    const int8_t* w;         // rows x cols, fila a fila
    const float*  rowscale;  // rows (s_row/127 para matvec; s_row para tablas)
    const float*  bias;      // rows o nullptr
    uint16_t rows, cols;
};

// Cuantiza x in [-1,1] con escala estatica 1/127: floor(x*127+0.5) en [-127,127]
void ti_quant_unit(const float* x, int8_t* q, int n);
// Cuantizacion dinamica por absmax; devuelve la escala (x ~= q*scale). Para el futuro.
float ti_quant_absmax(const float* x, int8_t* q, int n);
// y[i] = (float)(sum w*xq) * rowscale[i] + bias[i]. cols <= 1040 (acumulador exacto en float).
void ti_matvec_q8(const TiQMatrix& M, const int8_t* xq, float* y);
// Igual que ti_matvec_q8, pero las filas estan en trozos de chunk_rows filas:
// chunks[k] apunta a las filas [k*chunk_rows, (k+1)*chunk_rows). Mismo resultado exacto.
// Calcula solo las filas [r0, r1). chunks == nullptr: filas contiguas en M.w.
// Sirve para repartir una matvec entre nucleos: cada fila da el mismo resultado exacto.
void ti_matvec_q8_range(const TiQMatrix& M, const int8_t* const* chunks, int chunk_rows,
                        const int8_t* xq, float* y, int r0, int r1);
void ti_matvec_q8_chunked(const TiQMatrix& M, const int8_t* const* chunks, int chunk_rows,
                          const int8_t* xq, float* y);
}
