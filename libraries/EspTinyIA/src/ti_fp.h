#pragma once
// Desactiva la contraccion FMA: imprescindible para resultados bit-exactos.
// Incluir al principio de cada .cpp.
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize ("fp-contract=off")
#endif
