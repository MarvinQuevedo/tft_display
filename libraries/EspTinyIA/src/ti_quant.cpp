#include "ti_fp.h"
#include "ti_quant.h"

namespace tinyia {

static inline float ti_floorf_(float x) {
    int32_t i = (int32_t)x;
    float f = (float)i;
    return (f > x) ? f - 1.0f : f;
}

void ti_quant_unit(const float* x, int8_t* q, int n) {
    for (int i = 0; i < n; i++) {
        int32_t v = (int32_t)ti_floorf_(x[i] * 127.0f + 0.5f);
        if (v > 127) v = 127;
        if (v < -127) v = -127;
        q[i] = (int8_t)v;
    }
}

float ti_quant_absmax(const float* x, int8_t* q, int n) {
    float m = 0.0f;
    for (int i = 0; i < n; i++) { float a = x[i] < 0 ? -x[i] : x[i]; if (a > m) m = a; }
    if (m == 0.0f) { for (int i = 0; i < n; i++) q[i] = 0; return 1.0f; }
    float inv = 127.0f / m;
    for (int i = 0; i < n; i++) {
        int32_t v = (int32_t)ti_floorf_(x[i] * inv + 0.5f);
        if (v > 127) v = 127;
        if (v < -127) v = -127;
        q[i] = (int8_t)v;
    }
    return m / 127.0f;
}

void TI_HOT ti_matvec_q8(const TiQMatrix& M, const int8_t* xq, float* y) {
    const int cols = M.cols;
    for (int i = 0; i < M.rows; i++) {
        const int8_t* w = M.w + (size_t)i * cols;
        int32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0;
        int j = 0;
        for (; j + 4 <= cols; j += 4) {
            a0 += (int32_t)w[j]     * xq[j];
            a1 += (int32_t)w[j + 1] * xq[j + 1];
            a2 += (int32_t)w[j + 2] * xq[j + 2];
            a3 += (int32_t)w[j + 3] * xq[j + 3];
        }
        for (; j < cols; j++) a0 += (int32_t)w[j] * xq[j];
        int32_t acc = (a0 + a1) + (a2 + a3);
        float v = (float)acc * M.rowscale[i];
        if (M.bias) v = v + M.bias[i];
        y[i] = v;
    }
}

}
