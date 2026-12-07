#include "ti_fp.h"
#include "ti_math.h"
#include <string.h>

namespace tinyia {

// Constantes en hex-float, identicas a las de tinyia_ref.py
static const float LOG2E  = 0x1.715476p+0f;
static const float LN2_HI = 0x1.62e4p-1f;
static const float LN2_LO = 0x1.7f7d1cp-20f;
static const float C6 = 0x1.6c16c2p-10f;
static const float C5 = 0x1.111112p-7f;
static const float C4 = 0x1.555556p-5f;
static const float C3 = 0x1.555556p-3f;

static inline float ti_floorf(float x) {
    int32_t i = (int32_t)x;           // trunca hacia 0
    float f = (float)i;
    return (f > x) ? f - 1.0f : f;    // |x| < 2^23 aqui
}

float ti_exp(float x) {
    if (x < -87.0f) x = -87.0f;
    if (x > 88.0f) x = 88.0f;
    float n = ti_floorf(x * LOG2E + 0.5f);
    float r = x - n * LN2_HI;
    r = r - n * LN2_LO;
    float p = C6;
    p = p * r + C5;
    p = p * r + C4;
    p = p * r + C3;
    p = p * r + 0.5f;
    p = p * r + 1.0f;
    p = p * r + 1.0f;
    int32_t bits = ((int32_t)n + 127) << 23;
    float s;
    memcpy(&s, &bits, 4);
    return p * s;
}

float ti_sigmoid(float x) { return 1.0f / (1.0f + ti_exp(-x)); }
float ti_tanh(float x) { return 2.0f * ti_sigmoid(2.0f * x) - 1.0f; }

void ti_sigmoid_v(const float* x, float* y, int n) { for (int i = 0; i < n; i++) y[i] = ti_sigmoid(x[i]); }
void ti_tanh_v(const float* x, float* y, int n) { for (int i = 0; i < n; i++) y[i] = ti_tanh(x[i]); }

}
