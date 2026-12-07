#include "ti_fp.h"
#include "ti_layers.h"
#include "ti_math.h"
#include <math.h>

namespace tinyia {

void ti_embedding_q8(const TiQMatrix& table, int tok, float* out) {
    const int8_t* w = table.w + (size_t)tok * table.cols;
    float s = table.rowscale[tok];
    for (int j = 0; j < table.cols; j++) out[j] = (float)w[j] * s;
}

void ti_gru_gates(const float* gi, const float* gh, float* h, int H) {
    for (int j = 0; j < H; j++) {
        float r = ti_sigmoid(gi[j] + gh[j]);
        float z = ti_sigmoid(gi[H + j] + gh[H + j]);
        float t = r * gh[2 * H + j];
        float u = gi[2 * H + j] + t;
        float n = ti_tanh(u);
        float a = 1.0f - z;
        float b = a * n;
        float c = z * h[j];
        h[j] = b + c;
    }
}

void ti_softmax(float* x, int n, float temp) {
    float inv_t = 1.0f / temp;
    float m = x[0];
    for (int i = 1; i < n; i++) if (x[i] > m) m = x[i];
    float sum = 0.0f;
    for (int i = 0; i < n; i++) { x[i] = ti_exp((x[i] - m) * inv_t); sum = sum + x[i]; }
    float inv = 1.0f / sum;
    for (int i = 0; i < n; i++) x[i] = x[i] * inv;
}

void ti_rmsnorm(const float* x, const float* g, float* y, int n, float eps) {
    float ss = 0.0f;
    for (int i = 0; i < n; i++) { float t = x[i] * x[i]; ss = ss + t; }
    float ms = ss / (float)n;
    float inv = 1.0f / sqrtf(ms + eps);
    for (int i = 0; i < n; i++) { float t = x[i] * inv; y[i] = t * g[i]; }
}

}
