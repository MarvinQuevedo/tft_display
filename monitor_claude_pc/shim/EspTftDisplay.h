#pragma once
#define TFT_PANEL_DEFECTO 2
#include <Arduino.h>
#define TFT_LANDSCAPE 2
#define TFT_BL 27
#define TFT_PANELES 4
#define CYD_LED_R 4
#define CYD_LED_G 17
#define CYD_LED_B 16
#define CYD_LDR 34
#define CYD_SPEAKER 26
struct PantallaPC {
    uint16_t px[320 * 240]; std::mutex m; std::atomic<bool> cambio{true};
    void drawRGBBitmap(int x, int y, const uint16_t* b, int w, int h) { std::lock_guard<std::mutex> g(m); for (int j = 0; j < h; j++) memcpy(px + (y + j) * 320 + x, b + j * w, w * 2); cambio = true; }
};
inline PantallaPC tft;
inline std::atomic<int> raton{-1};                   // y * 320 + x con el botón apretado
inline void tftBegin(int) {}
inline bool tftTouchRapido(uint16_t& x, uint16_t& y, bool) { int r = raton; if (r < 0) return false; x = r % 320; y = r / 320; return true; }
inline int panelPC = 0;
inline void tftPanel(int n) { panelPC = n; }
inline void tftSavePanel(int n) { panelPC = n; }
inline int tftPanelActual() { return panelPC; }
