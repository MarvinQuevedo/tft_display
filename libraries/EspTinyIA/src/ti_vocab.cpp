#include "ti_fp.h"
#include "ti_vocab.h"
#include <string.h>

namespace tinyia {

int ti_encode_utf8(const char* s, const char* const* vocab, int V, uint8_t* out, int max) {
    int n = 0;
    while (*s && n < max) {
        int best = -1, bestLen = 0;
        for (int i = 0; i < V; i++) {
            int l = (int)strlen(vocab[i]);
            if (l > bestLen && strncmp(s, vocab[i], l) == 0) { best = i; bestLen = l; }
        }
        if (best >= 0) { out[n++] = (uint8_t)best; s += bestLen; }
        else {
            // salta un caracter UTF-8 completo
            s++;
            while (((uint8_t)*s & 0xC0) == 0x80) s++;
        }
    }
    return n;
}

}
