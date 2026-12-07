#pragma once
#include <stdint.h>

namespace tinyia {
// Codifica texto UTF-8 a ids. Empareja el caracter multibyte mas largo y salta los desconocidos.
int ti_encode_utf8(const char* s, const char* const* vocab, int V, uint8_t* out, int max);
}
