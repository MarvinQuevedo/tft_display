# EspTftDisplay

Librería mínima para la pantalla **ST7789V 2.8" (240x320, PCB rojo)** conectada al **ESP32** con los mismos pines de siempre.

| Pantalla | ESP32 |
|----------|-------|
| CS       | 16    |
| DC       | 17    |
| RST      | 21    |
| SDA/MOSI | 23    |
| SCL/SCK  | 18    |
| VCC      | 3.3V  |

Ya trae las tres cosas que hacen falta para que este panel funcione bien:
`init(240, 320, SPI_MODE3)`, SPI a 20 MHz e `invertDisplay(false)`.

## Uso

```cpp
#include <EspTftDisplay.h>

void setup() {
    tftBegin(TFT_LANDSCAPE);      // 320x240, fondo negro
    tft.setTextColor(ST77XX_WHITE);
    tft.print("hola");
}
```

`tft` es un `Adafruit_ST7789` normal, así que todo lo de Adafruit GFX funciona igual.

## Compilar con arduino-cli (desde `tft_display/`)

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 --library libraries/EspTftDisplay mi_sketch
```

Compilar y subir en un paso (`upload` solo no acepta `--library`):

```bash
arduino-cli compile --upload --fqbn esp32:esp32:esp32 --port /dev/cu.usbserial-0001 --library libraries/EspTftDisplay mi_sketch
```

Para usarla desde el Arduino IDE o desde cualquier carpeta, enlázala a la carpeta de librerías:

```bash
ln -s "$PWD/libraries/EspTftDisplay" ~/Documents/Arduino/libraries/EspTftDisplay
```
