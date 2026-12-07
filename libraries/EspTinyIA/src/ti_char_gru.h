#pragma once
#include <stdint.h>
#include "EspTinyIA.h"

namespace tinyia {

struct TiGruLayer { TiQMatrix w_ih; TiQMatrix w_hh; };   // capa 0: w_ih no se usa

struct TiCharGruModel {
    const char* name;
    uint16_t vocab, hidden, layers;
    TiQMatrix emb_table;                 // V x 3H, b_ih plegado
    TiGruLayer layer[TI_MAX_LAYERS];
    TiQMatrix out;                       // V x H
};

// Gancho opcional para repartir filas entre nucleos: debe llamar fn(ctx, r0, r1) cubriendo
// [0, rows) exactamente una vez (en el hilo que quiera) y volver cuando todo haya terminado.
typedef void (*TiRowsFn)(void* ctx, int r0, int r1);
typedef void (*TiParallelFn)(TiRowsFn fn, void* ctx, int rows);

class TiCharGru {
public:
    void setParallel(TiParallelFn p) { par_ = p; }
    bool begin(const TiCharGruModel* m);
    void reset();
    const float* step(uint8_t tok);      // devuelve logits (V)
    void feed(const uint8_t* toks, int n);
    const float* logits() const { return logits_; }
    // Copia a RAM las matrices que se leen enteras en cada paso (W_hh, W_ih de capas >=2
    // y la salida), en trozos de TI_CHUNK_ROWS filas para que quepan en una RAM fragmentada,
    // sin pasar de max_bytes. Lo que no cabe se queda en flash. Los pesos en flash pasan
    // por una cache de 32 KB; en RAM se leen mucho mas rapido. Llamar despues de begin().
    // Devuelve los bytes copiados. No cambia ningun resultado (mismos int8).
    size_t cacheWeights(size_t max_bytes);
private:
    enum { TI_NMAT = 2 * TI_MAX_LAYERS + 1, TI_CHUNK_ROWS = 32,
           TI_MAX_CHUNKS = (3 * TI_MAX_HIDDEN + TI_CHUNK_ROWS - 1) / TI_CHUNK_ROWS };
    const int8_t* chunks_[TI_NMAT][TI_MAX_CHUNKS];
    bool chunked_[TI_NMAT] = {};
    TiParallelFn par_ = nullptr;
    void mv(int idx, const TiQMatrix& M, const int8_t* xq, float* y);
    float h_[TI_MAX_LAYERS][TI_MAX_HIDDEN];
    int8_t hq_[TI_MAX_HIDDEN];
    float gi_[3 * TI_MAX_HIDDEN], gh_[3 * TI_MAX_HIDDEN], logits_[TI_MAX_VOCAB];
    const TiCharGruModel* m_ = nullptr;
};
}
