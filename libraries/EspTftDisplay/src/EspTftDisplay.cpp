#include "EspTftDisplay.h"

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);

void tftBegin(uint8_t rotation, uint16_t bg) {
    tft.init(240, 320, SPI_MODE3);   // ST7789V, no ILI9341
    tft.setSPISpeed(TFT_SPI_HZ);
    tft.setRotation(rotation);
    // Este panel ya invierte por hardware; Adafruit manda INVON en init(),
    // así que hay que desactivarlo o todos los colores salen al revés.
    tft.invertDisplay(false);
    tft.fillScreen(bg);
}
