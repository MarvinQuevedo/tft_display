#pragma once
// Desactiva la contraccion FMA: imprescindible para resultados bit-exactos.
// Incluir al principio de cada .cpp.
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
// El core de Arduino compila con -Os; el motor va mucho mejor con -O2.
#pragma GCC optimize ("O2", "fp-contract=off")
#endif
