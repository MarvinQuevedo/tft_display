#include "ti_fp.h"
#include "ti_char_gru.h"
#include <string.h>
#include <stdlib.h>
#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

namespace tinyia {

bool TiCharGru::begin(const TiCharGruModel* m) {
    if (!m || m->hidden > TI_MAX_HIDDEN || m->vocab > TI_MAX_VOCAB || m->layers > TI_MAX_LAYERS || m->layers < 1) return false;
    if (m->hidden > 1040 || m->emb_table.cols != 3 * m->hidden) return false;
    m_ = m;
    reset();
    return true;
}

static int8_t* ti_alloc8(size_t n) {
#if defined(ESP_PLATFORM)
    return (int8_t*)heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
    return (int8_t*)malloc(n);
#endif
}

// indice de matriz: 2*l = W_hh de la capa l, 2*l+1 = W_ih de la capa l, 2*TI_MAX_LAYERS = salida
size_t TiCharGru::cacheWeights(size_t max_bytes) {
    if (!m_) return 0;
    int order[TI_NMAT]; const TiQMatrix* mats[TI_NMAT]; int n = 0;
    for (int l = 0; l < m_->layers; l++) {
        order[n] = 2 * l; mats[n++] = &m_->layer[l].w_hh;
        if (l > 0) { order[n] = 2 * l + 1; mats[n++] = &m_->layer[l].w_ih; }
    }
    order[n] = 2 * TI_MAX_LAYERS; mats[n++] = &m_->out;
    size_t used = 0;
    for (int i = 0; i < n; i++) {
        const TiQMatrix& M = *mats[i];
        int nch = (M.rows + TI_CHUNK_ROWS - 1) / TI_CHUNK_ROWS;
        if (!M.w || nch > TI_MAX_CHUNKS) continue;
        bool any = false;
        for (int k = 0; k < nch; k++) {
            int rows = M.rows - k * TI_CHUNK_ROWS; if (rows > TI_CHUNK_ROWS) rows = TI_CHUNK_ROWS;
            size_t sz = (size_t)rows * M.cols;
            const int8_t* src = M.w + (size_t)k * TI_CHUNK_ROWS * M.cols;
            int8_t* p = (used + sz <= max_bytes) ? ti_alloc8(sz) : nullptr;
            if (p) { memcpy(p, src, sz); used += sz; any = true; chunks_[order[i]][k] = p; }
            else chunks_[order[i]][k] = src;   // este trozo se queda en flash
        }
        chunked_[order[i]] = any;
    }
    return used;
}

struct TiMvCtx { const TiQMatrix* M; const int8_t* const* chunks; int chunk_rows; const int8_t* xq; float* y; };

static void ti_mv_rows(void* p, int r0, int r1) {
    const TiMvCtx* c = (const TiMvCtx*)p;
    ti_matvec_q8_range(*c->M, c->chunks, c->chunk_rows, c->xq, c->y, r0, r1);
}

void TiCharGru::mv(int idx, const TiQMatrix& M, const int8_t* xq, float* y) {
    if (par_) {
        TiMvCtx c = { &M, chunked_[idx] ? chunks_[idx] : nullptr, TI_CHUNK_ROWS, xq, y };
        par_(ti_mv_rows, &c, M.rows);
    } else if (chunked_[idx]) ti_matvec_q8_chunked(M, chunks_[idx], TI_CHUNK_ROWS, xq, y);
    else ti_matvec_q8(M, xq, y);
}

void TiCharGru::reset() {
    memset(h_, 0, sizeof(h_));
    memset(logits_, 0, sizeof(logits_));
}

const float* TiCharGru::step(uint8_t tok) {
    const int H = m_->hidden;
    for (int l = 0; l < m_->layers; l++) {
        ti_quant_unit(h_[l], hq_, H);
        mv(2 * l, m_->layer[l].w_hh, hq_, gh_);
        if (l == 0) {
            ti_embedding_q8(m_->emb_table, tok, gi_);
        } else {
            ti_quant_unit(h_[l - 1], hq_, H);
            mv(2 * l + 1, m_->layer[l].w_ih, hq_, gi_);
        }
        ti_gru_gates(gi_, gh_, h_[l], H);
    }
    ti_quant_unit(h_[m_->layers - 1], hq_, H);
    mv(2 * TI_MAX_LAYERS, m_->out, hq_, logits_);
    return logits_;
}

void TiCharGru::feed(const uint8_t* toks, int n) {
    for (int i = 0; i < n; i++) step(toks[i]);
}

}
