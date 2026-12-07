// Prueba mínima de la librería EspTftDisplay.
#include <EspTftDisplay.h>

void setup() {
    tftBegin(TFT_LANDSCAPE);
    tft.setTextSize(3);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(20, 30);
    tft.print("Hola pantalla");

    // Bandas RGB para comprobar que los colores no salen invertidos
    tft.fillRect(20,  100, 90, 60, ST77XX_RED);
    tft.fillRect(115, 100, 90, 60, ST77XX_GREEN);
    tft.fillRect(210, 100, 90, 60, ST77XX_BLUE);

    tft.setTextSize(1);
    tft.setTextColor(tftRGB(180, 180, 200));
    tft.setCursor(20, 200);
    tft.printf("%dx%d  CS=%d DC=%d RST=%d", tft.width(), tft.height(), TFT_CS, TFT_DC, TFT_RST);
}

void loop() {}
