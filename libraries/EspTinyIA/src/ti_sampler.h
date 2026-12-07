#pragma once
#include <stdint.h>

namespace tinyia {

struct TiRng {
    uint32_t s;
    void seed(uint32_t v) { s = v ? v : 0x9E3779B9u; }
    uint32_t next() { uint32_t x = s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; s = x; return x; }
};

int ti_argmax(const float* logits, int n);
// temp<=0 -> argmax. Una sola llamada a rng.next() por token. k<=64.
int ti_sample_topk(const float* logits, int n, float temp, int k, TiRng& rng);
inline uint32_t ti_fnv1a(uint32_t h, uint8_t b) { h ^= b; h *= 16777619u; return h; }
#define TI_FNV_INIT 2166136261u
}
