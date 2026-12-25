#pragma once
/*
 * EspTftDisplay: pantalla TFT en ESP32 con pines e inicialización ya probados.
 *
 * Soporta dos placas; se elige al compilar (./placa.sh pone las banderas):
 *
 *   ./placa.sh proto  sketch   Protoboard con panel ST7789V 2.8" (PCB rojo)
 *                              CS 16, DC 17, RST 21, MOSI 23, SCK 18, VCC 3.3 V
 *                              Motor: Adafruit_ST7789.
 *
 *   ./placa.sh cyd024 sketch   ESP32-2432S024R ("Cheap Yellow Display" 2.4", Temu)
 *                              Panel 320x240 (ILI9342, RGB) en SCK 14, MOSI 13, MISO 12, CS 15, DC 2, BL 27.
 *                              Táctil XPT2046 en el mismo bus (CS 33, IRQ 36).
 *                              Motor: TFT_eSPI (la del fabricante), configurada con
 *                              banderas -D (USER_SETUP_LOADED): no hay que tocar la librería.
 *
 * Uso (idéntico en las dos placas):
 *   #include <EspTftDisplay.h>
 *   void setup() { tftBegin(TFT_LANDSCAPE); tft.print("hola"); }
 *
 * `tft` tiene la API de Adafruit_GFX en las dos placas (fillScreen, drawLine, setCursor,
 * print, printf, color565, drawRGBBitmap, cp437...). Las constantes ST77XX_* existen en ambas.
 */
#include <SPI.h>

// ───────────────────────── CYD 2.4" con TFT_eSPI ─────────────────────────
#if defined(TFT_BOARD_CYD024)
  #if !defined(USER_SETUP_LOADED)
    #error "La CYD necesita las banderas de TFT_eSPI: compila con ./placa.sh cyd024 <sketch>"
  #endif
  #include <TFT_eSPI.h>
  // Para GFXcanvas16 (lienzos en memoria que luego se pintan con drawRGBBitmap)
  #include <Adafruit_GFX.h>
  #define TFT_BOARD_NAME "CYD 2.4 (ESP32-2432S024R)"
  // TFT_CS, TFT_DC, TFT_RST, TFT_BL, TFT_MISO/MOSI/SCLK y TOUCH_CS vienen de las banderas
  #define TFT_SCK TFT_SCLK
  // Resto del hardware de la placa (para usar en los sketches)
  #define CYD_TOUCH_CS   TOUCH_CS  // 33, XPT2046 en el bus de la pantalla
  #define CYD_TOUCH_IRQ  36        // LOW mientras se toca
  #define CYD_LED_R       4        // LED RGB, activo en BAJO
  #define CYD_LED_G      17
  #define CYD_LED_B      16
  #define CYD_LDR        34        // fotoresistencia (analogRead; más bajo = más luz)
  #define CYD_SPEAKER    26        // amplificador LTK8002D
  #define CYD_SD_CS       5        // microSD en VSPI: SCK 18, MOSI 23, MISO 19
  #define CYD_BOOT_BTN    0

  // TFT_eSPI con los nombres de Adafruit que usan nuestros sketches
  class EspTft : public TFT_eSPI {
  public:
      using TFT_eSPI::TFT_eSPI;
      void drawRGBBitmap(int16_t x, int16_t y, const uint16_t *bmp, int16_t w, int16_t h) {
          pushImage(x, y, w, h, bmp);
      }
      void drawRGBBitmap(int16_t x, int16_t y, uint16_t *bmp, int16_t w, int16_t h) {
          pushImage(x, y, w, h, bmp);
      }
      void cp437(bool on = true) { setAttribute(CP437_SWITCH, on); }
  };

  #define ST77XX_BLACK   TFT_BLACK
  #define ST77XX_WHITE   TFT_WHITE
  #define ST77XX_RED     TFT_RED
  #define ST77XX_GREEN   TFT_GREEN
  #define ST77XX_BLUE    TFT_BLUE
  #define ST77XX_CYAN    TFT_CYAN
  #define ST77XX_MAGENTA TFT_MAGENTA
  #define ST77XX_YELLOW  TFT_YELLOW
  #define ST77XX_ORANGE  TFT_ORANGE

  #define TFT_HAS_TOUCH 1

// ───────────────────────── Protoboard ST7789V con Adafruit ─────────────────────────
#else
  #include <Adafruit_GFX.h>
  #include <Adafruit_ST7789.h>
  #define TFT_BOARD_PROTO 1
  #define TFT_BOARD_NAME "PROTO ST7789V 2.8"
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
  typedef Adafruit_ST7789 EspTft;
  #define TFT_HAS_TOUCH 0
#endif

// Rotaciones (usa estos nombres en vez de números: cambian según la placa)
#if defined(TFT_BOARD_CYD024)
  // El panel de la CYD es nativamente horizontal (ILI9342): rot 2 = horizontal con el
  // USB a la derecha, rot 3 = vertical con el USB abajo. La 0 y la 1 salen de cabeza.
  #define TFT_PORTRAIT           3   // 240x320, USB abajo
  #define TFT_LANDSCAPE          2   // 320x240, USB a la derecha
  #define TFT_PORTRAIT_FLIPPED   1   // USB arriba
  #define TFT_LANDSCAPE_FLIPPED  0   // USB a la izquierda
#else
  #define TFT_PORTRAIT           0   // 240x320
  #define TFT_LANDSCAPE          1   // 320x240 (la que usan reloj, clima, cripto)
  #define TFT_PORTRAIT_FLIPPED   2
  #define TFT_LANDSCAPE_FLIPPED  3
#endif

// Instancia global compartida (definida en EspTftDisplay.cpp)
extern EspTft tft;

// Inicializa la pantalla con la secuencia probada para la placa y la deja en negro.
void tftBegin(uint8_t rotation = TFT_LANDSCAPE, uint16_t bg = ST77XX_BLACK);

// Backlight on/off (no hace nada en la placa PROTO)
void tftBacklight(bool on);

// Táctil: true si se está tocando; x,y en coordenadas de pantalla (ya con la rotación).
// En la placa PROTO siempre devuelve false.
bool tftTouch(uint16_t &x, uint16_t &y);
// Lectura de menos de 1 ms para arrastrar; `sostenido` = ya había un dedo en la lectura anterior
bool tftTouchRapido(uint16_t &x, uint16_t &y, bool sostenido);

// Voltajes y curva de color del panel (en la placa PROTO no hacen nada)
void tftPanel(uint8_t n);                    // ajuste de contraste 0..TFT_PANELES-1 (0 = el de TFT_eSPI)
void tftSavePanel(uint8_t n);                // lo aplica y lo guarda para todos los sketches
uint8_t tftPanelActual();
#define TFT_PANELES 4
#define TFT_PANEL_DEFECTO 2                 // "3 de 4" en los menús: el que da los colores correctos en esta CYD

#if defined(TFT_BOARD_CYD024)
// Ajustes guardados en la placa (NVS, namespace "esptft"); tftBegin() los carga solo.
const uint16_t *tftTouchCal();              // calibración del táctil para la rotación actual
void tftSaveTouchCal(const uint16_t cal[5]); // de la rotación actual (tft.calibrateTouch); sirve para todas
void tftSaveInvert(bool on);                // invierte colores y lo guarda
void tftResetSettings();                    // vuelve a la calibración de fábrica
#endif

// Color RGB 8-8-8 -> 565 (atajo de tft.color565)
inline uint16_t tftRGB(uint8_t r, uint8_t g, uint8_t b) { return tft.color565(r, g, b); }
