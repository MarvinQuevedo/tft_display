#include <stdio.h>
#include <math.h>
#include <string.h>
#include "EspTinyIA.h"
using namespace tinyia;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main() {
    double maxrel = 0, maxs = 0, maxt = 0;
    for (int i = 0; i <= 10000; i++) {
        float x = -20.0f + 40.0f * i / 10000.0f;
        double e = exp((double)x);
        maxrel = fmax(maxrel, fabs(ti_exp(x) - e) / e);
        maxs = fmax(maxs, fabs(ti_sigmoid(x) - 1.0 / (1.0 + exp(-(double)x))));
        maxt = fmax(maxt, fabs(ti_tanh(x) - tanh((double)x)));
    }
    printf("exp rel %.3e  sigmoid abs %.3e  tanh abs %.3e\n", maxrel, maxs, maxt);
    CHECK(maxrel < 3e-6, "exp rel %g", maxrel);
    CHECK(maxs < 1e-6, "sigmoid %g", maxs);
    CHECK(maxt < 1e-6, "tanh %g", maxt);
    CHECK(ti_exp(0.0f) == 1.0f, "exp(0)");

    TiRng r; r.seed(2463534242u);
    uint32_t v = r.next();
    CHECK(v == 723471715u, "xorshift %u", v);
    TiRng z; z.seed(0); CHECK(z.s == 0x9E3779B9u, "seed 0");

    float x[5] = {1.0f, -2.0f, 0.5f, 3.0f, 0.0f};
    ti_softmax(x, 5, 1.0f);
    float s = 0; for (float f : x) s += f;
    CHECK(fabsf(s - 1.0f) < 1e-6f, "softmax sum %g", s);

    float a[4] = {1, 2, 3, 4}, g[4] = {1, 1, 2, 0.5f}, y[4];
    ti_rmsnorm(a, g, y, 4, 1e-5f);
    float ms = (1 + 4 + 9 + 16) / 4.0f, inv = 1.0f / sqrtf(ms + 1e-5f);
    for (int i = 0; i < 4; i++) CHECK(fabsf(y[i] - a[i] * inv * g[i]) < 1e-5f, "rmsnorm %d", i);

    // matvec a mano: W = [[1,2,3],[-4,5,-6]], xq = [10,-20,30]
    int8_t W[6] = {1, 2, 3, -4, 5, -6}; float rs[2] = {0.5f, 0.25f}, b[2] = {1.0f, -1.0f};
    int8_t xq[3] = {10, -20, 30}; float out[2];
    TiQMatrix M = {W, rs, b, 2, 3};
    ti_matvec_q8(M, xq, out);   // acc0 = 10-40+90=60 -> 31 ; acc1 = -40-100-180=-320 -> -81
    CHECK(out[0] == 31.0f && out[1] == -81.0f, "matvec %g %g", out[0], out[1]);

    int8_t q[3]; float u[3] = {0.5f, -1.0f, 2.0f};
    ti_quant_unit(u, q, 3);
    CHECK(q[0] == 64 && q[1] == -127 && q[2] == 127, "quant %d %d %d", q[0], q[1], q[2]);

    const char* voc[] = {"\n", " ", "a", "e", "o", "r", "s", "\xc3\xa9", "\xc3\xb1", "\xc2\xbf", "q", "u", "?"};
    uint8_t ids[32];
    int n = ti_encode_utf8("se\xc3\xb1or \xc2\xbfqu\xc3\xa9?", voc, 13, ids, 32);
    const uint8_t expect[] = {6, 3, 8, 4, 5, 1, 9, 10, 11, 7, 12};
    CHECK(n == 11 && memcmp(ids, expect, 11) == 0, "encode n=%d", n);
    n = ti_encode_utf8("a\xe2\x82\xac" "b", voc, 13, ids, 32);   // euro desconocido se salta
    CHECK(n == 1 && ids[0] == 2, "encode skip n=%d", n);

    printf(fails ? "test_ops: %d FALLOS\n" : "test_ops OK\n", fails);
    return fails ? 1 : 0;
}
