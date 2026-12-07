#include "ti_fp.h"
#include "ti_sampler.h"
#include "ti_math.h"

namespace tinyia {

int ti_argmax(const float* logits, int n) {
    int b = 0;
    for (int i = 1; i < n; i++) if (logits[i] > logits[b]) b = i;
    return b;
}

int ti_sample_topk(const float* logits, int n, float temp, int k, TiRng& rng) {
    if (temp <= 0.0f) return ti_argmax(logits, n);
    if (k > n) k = n;
    if (k > 64) k = 64;
    if (k < 1) k = 1;
    float inv_t = 1.0f / temp;
    int idx[64];
    bool used[96] = {false};
    for (int p = 0; p < k; p++) {
        int b = -1;
        for (int i = 0; i < n; i++) {
            if (used[i]) continue;
            if (b < 0 || logits[i] > logits[b]) b = i;
        }
        used[b] = true;
        idx[p] = b;
    }
    float m = logits[idx[0]];
    float e[64];
    float sum = 0.0f;
    for (int i = 0; i < k; i++) {
        float d = logits[idx[i]] - m;
        e[i] = ti_exp(d * inv_t);
        sum = sum + e[i];
    }
    float u = (float)(rng.next() >> 8) * 0x1p-24f;
    float target = u * sum;
    float acc = 0.0f;
    for (int i = 0; i < k; i++) {
        acc = acc + e[i];
        if (target < acc) return idx[i];
    }
    return idx[k - 1];
}

}
