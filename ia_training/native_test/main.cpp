// CLI nativa de EspTinyIA para comparar con la referencia numpy.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <chrono>
#include <vector>
#include "model_weights.h"

using namespace tinyia;
static TiCharGru gru;

struct Gen { std::vector<uint8_t> ids; std::vector<float> logits; uint32_t hash; };

static Gen generate(const char* prompt, int n, bool sample, uint32_t seed, float temp, int topk, bool keepLogits) {
    Gen g; g.hash = TI_FNV_INIT;
    uint8_t p[512];
    int np = ti_encode_utf8(prompt, MODEL_VOCAB_UTF8, MODEL_VOCAB, p, 512);
    gru.reset();
    gru.feed(p, np);
    TiRng rng; rng.seed(seed);
    for (int i = 0; i < n; i++) {
        const float* lg = gru.logits();
        if (keepLogits) g.logits.insert(g.logits.end(), lg, lg + MODEL_VOCAB);
        int t = sample ? ti_sample_topk(lg, MODEL_VOCAB, temp, topk, rng) : ti_argmax(lg, MODEL_VOCAB);
        g.ids.push_back((uint8_t)t);
        g.hash = ti_fnv1a(g.hash, (uint8_t)t);
        if (i < n - 1) gru.step((uint8_t)t);
    }
    return g;
}

static double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int main(int argc, char** argv) {
    if (!gru.begin(&MODEL)) { fprintf(stderr, "begin() fallo\n"); return 2; }
    bool selftest = false, sample = false, showIds = false;
    const char* prompt = MODEL_GOLDEN_PROMPT; const char* dump = nullptr;
    int n = 200, topk = 10; uint32_t seed = 1234; float temp = 0.8f;
    for (int i = 1; i < argc; i++) {
        auto is = [&](const char* s) { return !strcmp(argv[i], s); };
        if (is("--selftest")) selftest = true;
        else if (is("--mode")) sample = !strcmp(argv[++i], "sample");
        else if (is("--prompt")) prompt = argv[++i];
        else if (is("--n")) n = atoi(argv[++i]);
        else if (is("--seed")) seed = (uint32_t)strtoul(argv[++i], 0, 10);
        else if (is("--temp")) temp = strtof(argv[++i], 0);
        else if (is("--topk")) topk = atoi(argv[++i]);
        else if (is("--dump-logits")) dump = argv[++i];
        else if (is("--ids")) showIds = true;
    }
    if (selftest) {
        double t0 = now();
        Gen a = generate(MODEL_GOLDEN_PROMPT, MODEL_GOLDEN_N, false, 0, 0, 0, false);
        Gen b = generate(MODEL_GOLDEN_PROMPT, MODEL_GOLDEN_N, true, MODEL_GOLDEN_SEED, MODEL_GOLDEN_TEMP, MODEL_GOLDEN_TOPK, false);
        double dt = now() - t0;
        bool ga = a.hash == MODEL_GOLDEN_GREEDY_HASH, gb = b.hash == MODEL_GOLDEN_SAMPLE_HASH;
        printf("selftest greedy %s (0x%08x)\n", ga ? "OK" : "FAIL", a.hash);
        printf("selftest sample %s (0x%08x)\n", gb ? "OK" : "FAIL", b.hash);
        printf("tok/s %.0f\n", 2.0 * MODEL_GOLDEN_N / dt);
        return (ga && gb) ? 0 : 1;
    }
    Gen g = generate(prompt, n, sample, seed, temp, topk, dump != nullptr);
    if (dump) { FILE* f = fopen(dump, "wb"); fwrite(g.logits.data(), 4, g.logits.size(), f); fclose(f); }
    if (showIds) { for (size_t i = 0; i < g.ids.size(); i++) printf("%d%c", g.ids[i], i + 1 < g.ids.size() ? ' ' : '\n'); }
    else { printf("%s", prompt); for (uint8_t t : g.ids) printf("%s", MODEL_VOCAB_UTF8[t]); printf("\n"); }
    fprintf(stderr, "fnv1a=%u\n", g.hash);
    return 0;
}
