#pragma once
#include <stdint.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define TI_HOT IRAM_ATTR
#else
#define TI_HOT
#endif

namespace tinyia {
float ti_exp(float x);
float ti_sigmoid(float x);
float ti_tanh(float x);
void  ti_sigmoid_v(const float* x, float* y, int n);
void  ti_tanh_v(const float* x, float* y, int n);
}
