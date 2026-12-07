#pragma once
/*
 * EspTftDisplay — pantalla ST7789V 2.8" (240x320, PCB rojo) en ESP32.
 *
 * Cableado (fijo, el mismo en todos los proyectos):
 *   TFT CS  -> GPIO 16      MOSI -> GPIO 23
 *   TFT DC  -> GPIO 17      SCK  -> GPIO 18
 *   TFT RST -> GPIO 21      VCC  -> 3.3V (NO 5V)
 *
 * Uso:
 *   #include <EspTftDisplay.h>
 *   void setup() { tftBegin(TFT_LANDSCAPE); tft.print("hola"); }
 *
 * `tft` es un Adafruit_ST7789 normal: todas las funciones de Adafruit_GFX
 * (fillScreen, drawLine, setCursor, print, color565, ...) funcionan igual.
 */
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

// Pines fijos del cableado (si cambias el cableado, cámbialos aquí)
#ifndef TFT_CS
#define TFT_CS  16
#endif
#ifndef TFT_DC
#define TFT_DC  17
#endif
#ifndef TFT_RST
#define TFT_RST 21
#endif

// 20 MHz: con <10 MHz un fillScreen tarda tanto que el watchdog reinicia el ESP32
#ifndef TFT_SPI_HZ
#define TFT_SPI_HZ 20000000UL
#endif

// Rotaciones
#define TFT_PORTRAIT           0   // 240x320
#define TFT_LANDSCAPE          1   // 320x240 (la que usan reloj, clima, cripto)
#define TFT_PORTRAIT_FLIPPED   2
#define TFT_LANDSCAPE_FLIPPED  3

// Instancia global compartida (definida en EspTftDisplay.cpp)
extern Adafruit_ST7789 tft;

// Inicializa la pantalla con la secuencia probada para este panel y la deja en negro.
void tftBegin(uint8_t rotation = TFT_LANDSCAPE, uint16_t bg = ST77XX_BLACK);

// Color RGB 8-8-8 -> 565 (atajo de tft.color565)
inline uint16_t tftRGB(uint8_t r, uint8_t g, uint8_t b) { return tft.color565(r, g, b); }
