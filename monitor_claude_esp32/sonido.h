// Sonidos grabados (sonidos_datos.h) por el DAC: GPIO 26 -> amplificador -> bocina.
// La memoria del DMA solo se ocupa mientras suena.
#pragma once
#include <math.h>
#include "sonidos_datos.h"
static const int CUANTOS = sizeof PAQUETES / sizeof *PAQUETES;
static volatile uint8_t nivelSon = 0;               // volumen de este instante, 0..255: el LED late con él
struct Sinte {
    const int8_t* p = nullptr; int total = 0, i = 0; float vol = 0, resto = 0, env = 0;
    bool empezar(char k, int paq, int volumen) {    // volumen 1..3
        static const float V[4] = {0, .16f, .42f, 1}; if (volumen < 1) return false;
        if (k == 'w') k = 'e'; if (k == 'q') k = 'd';
        const char* q = strchr("tpfec", k); const Clip& c = k == 'd' ? COMUNES[0] : k == 'k' ? COMUNES[1] : PAQUETES[paq % CUANTOS].c[q ? q - "tpfec" : 0];
        p = SONIDOS + c.o; total = c.n; i = 0; resto = env = 0; vol = V[volumen > 3 ? 3 : volumen] * (k == 'k' ? .5f : 1); return true;
    }
    int muestra() {                                  // -127..127
        float x = p[i++], a = fabsf(x); env += (a - env) * (a > env ? .02f : .0008f);
        float s = x * vol + resto; int o = lroundf(s); o = o > 127 ? 127 : o < -127 ? -127 : o; resto = s - o; return o;
    }
};
#if __has_include(<driver/dac_continuous.h>)
#include <driver/dac_continuous.h>
struct Pedido { char k; uint8_t tono, vol; };
static QueueHandle_t colaSon = nullptr;
static void tareaSonido(void*) {
    static Sinte z; static uint8_t b[512]; Pedido p;
    while (true) {
        xQueueReceive(colaSon, &p, portMAX_DELAY);
        if (!z.empezar(p.k, p.tono, p.vol)) continue;
        dac_continuous_handle_t h = nullptr; dac_continuous_config_t c = {};
        c.chan_mask = DAC_CHANNEL_MASK_CH1; c.desc_num = 4; c.buf_size = 1024; c.freq_hz = TASA; c.clk_src = DAC_DIGI_CLK_SRC_DEFAULT; c.chan_mode = DAC_CHANNEL_MODE_SIMUL;
        esp_err_t e = dac_continuous_new_channels(&c, &h);
        if (e == ESP_OK) e = dac_continuous_enable(h);
        // sube y baja despacio desde 0 V para que la bocina no haga "pop"
        const int R = 1600, T = z.total + 2 * R; uint32_t t0 = millis(); Pedido otro;
        for (int i = 0; e == ESP_OK && i < T;) {
            nivelSon = z.env > 127 ? 255 : z.env * 2; size_t n = 0; for (; n < sizeof b && i < T; n++, i++) b[n] = i < R ? 128 * i / R : i < R + z.total ? 128 + z.muestra() : 128 * (T - i) / R;
            e = dac_continuous_write(h, b, n, nullptr, 1000);
            if (i < R + z.total && xQueuePeek(colaSon, &otro, 0)) i = R + z.total;      // hay uno más nuevo
        }
        if (e == ESP_OK) delay(130);                 // lo que queda en el DMA
        nivelSon = 0;
        if (h) { dac_continuous_disable(h); dac_continuous_del_channels(h); }
        if (p.k != 'k' || e != ESP_OK) Serial.printf("[sonido] %c %u ms, %s\n", p.k, (unsigned)(millis() - t0), esp_err_to_name(e));
    }
}
static void sonidoBegin() { colaSon = xQueueCreate(3, sizeof(Pedido)); xTaskCreatePinnedToCore(tareaSonido, "sonido", 3072, nullptr, 2, nullptr, 0); }
static void tocarSon(char k, int tono, int vol) { Pedido p = {k, (uint8_t)tono, (uint8_t)vol}; if (vol && colaSon) xQueueSend(colaSon, &p, 0); }
#else
// en la PC: el mismo sintetizador por los parlantes
#include <SDL2/SDL.h>
static SDL_AudioDeviceID parlante = 0;
static void sonidoBegin() {
    SDL_AudioSpec q = {}; q.freq = TASA; q.format = AUDIO_S8; q.channels = 1; q.samples = 512;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) && (parlante = SDL_OpenAudioDevice(nullptr, 0, &q, nullptr, 0))) SDL_PauseAudioDevice(parlante, 0);
    else Serial.printf("[sonido] sin audio: %s\n", SDL_GetError());
}
static void tocarSon(char k, int tono, int vol) {
    static Sinte z; if (!parlante || !z.empezar(k, tono, vol)) return;
    std::vector<int8_t> b(z.total); for (auto& x : b) x = z.muestra();
    SDL_ClearQueuedAudio(parlante); SDL_QueueAudio(parlante, b.data(), b.size());
    if (k != 'k') Serial.printf("[sonido] %c %d ms\n", k, z.total * 1000 / TASA);
}
#endif
