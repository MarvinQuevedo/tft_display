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

## Segunda placa: CYD 2.4" (ESP32-2432S024R)

La misma librería funciona con la "Cheap Yellow Display" de 2.4". Se elige al compilar:

```bash
./placa.sh cyd024 mi_sketch --upload    # CYD (por dentro TFT_eSPI, panel 320x240 ILI9342 RGB)
./placa.sh proto  mi_sketch --upload    # protoboard ST7789V (Adafruit), como siempre
```

- Usa `TFT_LANDSCAPE` / `TFT_PORTRAIT` en vez de números: en la CYD son las rotaciones 2 y 3.
- `tftTouch(x, y)` lee el táctil ya calibrado (en la protoboard devuelve `false`).
- La calibración se hace con el sketch `cyd_probe` (comando `calibrar`) y queda guardada en la placa.
- Pines de los demás periféricos: `CYD_LED_R/G/B`, `CYD_LDR`, `CYD_SPEAKER`, `CYD_SD_CS`, `CYD_BOOT_BTN`.
