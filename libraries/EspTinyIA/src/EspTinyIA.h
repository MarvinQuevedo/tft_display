#pragma once
/*
 * EspTinyIA — inferencia int8 diminuta (GRU char-level), C++17 puro, sin malloc.
 * Funciona igual en ESP32 (Arduino) y en PC (clang++ -ffp-contract=off).
 */
#include <stdint.h>
#include <stddef.h>

#define TINYIA_VERSION "0.1.0"

#ifndef TI_MAX_HIDDEN
#define TI_MAX_HIDDEN 256
#endif
#ifndef TI_MAX_VOCAB
#define TI_MAX_VOCAB 96
#endif
#ifndef TI_MAX_LAYERS
#define TI_MAX_LAYERS 3
#endif

#include "ti_math.h"
#include "ti_quant.h"
#include "ti_layers.h"
#include "ti_sampler.h"
#include "ti_vocab.h"
#include "ti_char_gru.h"
