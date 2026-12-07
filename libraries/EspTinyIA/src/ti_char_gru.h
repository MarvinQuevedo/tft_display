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

class TiCharGru {
public:
    bool begin(const TiCharGruModel* m);
    void reset();
    const float* step(uint8_t tok);      // devuelve logits (V)
    void feed(const uint8_t* toks, int n);
    const float* logits() const { return logits_; }
private:
    float h_[TI_MAX_LAYERS][TI_MAX_HIDDEN];
    int8_t hq_[TI_MAX_HIDDEN];
    float gi_[3 * TI_MAX_HIDDEN], gh_[3 * TI_MAX_HIDDEN], logits_[TI_MAX_VOCAB];
    const TiCharGruModel* m_ = nullptr;
};
}
