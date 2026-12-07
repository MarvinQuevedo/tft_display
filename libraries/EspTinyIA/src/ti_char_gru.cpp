#include "ti_fp.h"
#include "ti_char_gru.h"
#include <string.h>

namespace tinyia {

bool TiCharGru::begin(const TiCharGruModel* m) {
    if (!m || m->hidden > TI_MAX_HIDDEN || m->vocab > TI_MAX_VOCAB || m->layers > TI_MAX_LAYERS || m->layers < 1) return false;
    if (m->hidden > 1040 || m->emb_table.cols != 3 * m->hidden) return false;
    m_ = m;
    reset();
    return true;
}

void TiCharGru::reset() {
    memset(h_, 0, sizeof(h_));
    memset(logits_, 0, sizeof(logits_));
}

const float* TiCharGru::step(uint8_t tok) {
    const int H = m_->hidden;
    for (int l = 0; l < m_->layers; l++) {
        ti_quant_unit(h_[l], hq_, H);
        ti_matvec_q8(m_->layer[l].w_hh, hq_, gh_);
        if (l == 0) {
            ti_embedding_q8(m_->emb_table, tok, gi_);
        } else {
            ti_quant_unit(h_[l - 1], hq_, H);
            ti_matvec_q8(m_->layer[l].w_ih, hq_, gi_);
        }
        ti_gru_gates(gi_, gh_, h_[l], H);
    }
    ti_quant_unit(h_[m_->layers - 1], hq_, H);
    ti_matvec_q8(m_->out, hq_, logits_);
    return logits_;
}

void TiCharGru::feed(const uint8_t* toks, int n) {
    for (int i = 0; i < n; i++) step(toks[i]);
}

}
