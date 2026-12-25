# TFT Display Project — CLAUDE.md

Proyecto de aprendizaje con pantallas TFT en dos plataformas: Arduino Uno y ESP32.

---

## Estructura del repositorio

```
tft_display/
├── tft_display_uno/        # Terminal Mini-BASIC en Arduino Uno + ILI9341
├── tft_display_esp32s/     # Sketches para ESP32 + ST7789V
├── libraries/EspTftDisplay/ # Librería: pines + init del ST7789V para reusar en sketches ESP32
├── libraries/EspTinyIA/    # Motor de inferencia int8 (GRU char-level), C++ puro, sin malloc
├── ia_training/            # Entrenamiento (PyTorch), export int8, referencia numpy y tests nativos
├── ia_texto_esp32/         # Sketch: mini IA de texto (Quijote) en ESP32 + TFT, con model_weights.h generado
├── tft_diag/               # Herramientas de diagnóstico
├── tft_orientation_probe/  # Probe para detectar rotación correcta
├── serial_tools/           # send_program.py (helper Python para el Uno)
├── semaforo_simple/        # Demo semáforo simple
└── semaforo_matrix_start/  # Demo semáforo con matriz
```

---

## Hardware — dos configuraciones

### Arduino Uno + ILI9341

| Señal   | Pin Arduino |
|---------|-------------|
| TFT CS  | 10          |
| TFT DC  | 9           |
| TFT RST | 8           |
| SD CS   | 4           |
| Touch CS| 5           |
| MOSI    | 11          |
| MISO    | 12          |
| SCK     | 13          |

- **Chip display:** ILI9341 (240×320)
- **Librería:** `Adafruit_ILI9341` + `Adafruit_GFX`
- **SPI:** 1 MHz (`TFT_SPI_HZ`)
- **Rotación por defecto:** landscape (`TFT_ROTATION = 1`)
- **Pin 13 = SCK** — no usar para LED mientras TFT activo

### ESP32 + ST7789V ⚠️

| Señal   | Pin ESP32 |
|---------|-----------|
| TFT CS  | 16        |
| TFT DC  | 17        |
| TFT RST | 21        |
| MOSI    | 23        |
| SCK     | 18        |

- **Chip display:** **ST7789V** (240×320, PCB rojo "2.8'' TFT 240xRGBx320 V1.1")
- **Librería:** `Adafruit ST7735 and ST7789` → `Adafruit_ST7789.h`
- **SPI:** **20 MHz** (cables cortos en protoboard, 3.3V)
- **Voltaje:** 3.3V — NO conectar a 5V

**Forma recomendada:** usar la librería `libraries/EspTftDisplay` → `#include <EspTftDisplay.h>` y `tftBegin(TFT_LANDSCAPE);` (ya hace todo lo de abajo). Compilar con `--library libraries/EspTftDisplay`.

**Inicialización correcta ESP32:**
```cpp
#include <Adafruit_ST7789.h>
Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);

// en setup():
tft.init(240, 320, SPI_MODE3);
tft.setSPISpeed(20000000UL);
tft.setRotation(0);
tft.invertDisplay(false);  // ⚠️ OBLIGATORIO en este panel — ver abajo
```

**Constantes de color:** `ST77XX_BLACK`, `ST77XX_WHITE`, `ST77XX_RED`, etc.

### ⚠️ `invertDisplay(false)` SIEMPRE en este panel ST7789V

La librería `Adafruit_ST7789` envía `INVON` por defecto en `init()`. Este panel ya tiene la inversión aplicada por hardware, así que el `INVON` extra hace que TODOS los colores aparezcan invertidos por bits (ROJO `0xF800` → CYAN, BLANCO → NEGRO, etc.).

**Fix:** llamar `tft.invertDisplay(false)` justo después de `setRotation()` para enviar `INVOFF` y dejar los colores correctos. Sin esto, fotos y primitivos GFX se ven con todos los colores complementarios.

Verificado con sketch `tft_color_cal/`.

### CYD 2.4" de Temu: ESP32-2432S024R ("Cheap Yellow Display")

Placa ya armada (serigrafía `ESP32-024`, CH340C, USB-C). Se compila con `./placa.sh cyd024 <sketch> [--upload]`; `./placa.sh proto ...` es la protoboard de arriba.

| Periférico | Pines |
|------------|-------|
| Pantalla 320×240 nativa (ILI9342, **RGB**) | SCK 14, MOSI 13, MISO 12, CS 15, DC 2, RST = EN, backlight 27 (alto = encendido) |
| Táctil XPT2046 (resistivo) | mismo bus que la pantalla, CS 33, IRQ 36 |
| LED RGB (activo en BAJO) | R 4, **G 17, B 16** |
| LDR | 34 (más bajo = más luz) |
| Bocina (LTK8002D) | 26 |
| microSD | SCK 18, MOSI 23, MISO 19, CS 5 |
| Conectores | CN1: 3V3/IO21/IO22/GND (I2C) · P3: IO21/IO22/IO35/GND |

- **Motor:** en la CYD `EspTftDisplay` usa **TFT_eSPI** configurada con banderas `-D...` desde `placa.sh` (`USER_SETUP_LOADED`): no se edita nada dentro de la librería. La protoboard sigue con Adafruit_ST7789. `EspTft` agrega `drawRGBBitmap` y `cp437` para que los sketches no cambien; incluye `Adafruit_GFX.h` para `GFXcanvas16`.
- **⚠️ El panel es nativamente HORIZONTAL y RGB:** hay que usar `ILI9342_DRIVER` (320×240) y `TFT_RGB_ORDER=TFT_RGB`. El `User_Setup.h` del demo publicado dice `ILI9341_DRIVER` 240×320 BGR, pero es de otro lote: con eso la imagen sale recortada a 240×240, girada y con rojo/azul cambiados. Comprobado con `cyd_probe` → `barrido` (prueba los 8 valores de MADCTL): `0x80` = horizontal derecho.
- **Rotaciones en la CYD:** `TFT_LANDSCAPE` = 2 (USB a la derecha), `TFT_PORTRAIT` = 3 (USB abajo); 0 y 1 son las mismas de cabeza. Usar siempre los nombres, no los números.
- **Táctil:** `tftTouch(x, y)` devuelve coordenadas de pantalla. TFT_eSPI **no** adapta la calibración al rotar: la librería guarda una calibración referida a la rotación 0 y calcula la de cada rotación (cada giro de 90° intercambia ejes e invierte uno). Se calibra con `cyd_probe` → `calibrar` (5 cruces, mínimos cuadrados; error ~2-4 px) y queda en NVS (`esptft/cal0`), compartida por todos los sketches. La de fábrica no sirve para este panel. Calibración medida en rot 2: `{179, 3505, 242, 3638, 0}`.
- **No se puede leer el ID** del controlador por SPI (0xD3 da 000000): normal en esta placa, no significa que falle.
- **microSD:** debe estar en **FAT32** (las de 64 GB vienen en exFAT y no montan). `cyd_formatear_sd` la diagnostica y formatea desde la placa. Como TFT_eSPI ocupa el periférico SPI3, la SD va en **SPI2** (`SPI2_HOST`).
- **Firmware de fábrica** (demo LVGL): respaldado en `firmware_fabrica/cyd024_fabrica_4MB.bin` (no se commitea por `*.bin`). Restaurar: `uvx esptool --port /dev/ttyUSB0 write-flash 0 firmware_fabrica/cyd024_fabrica_4MB.bin`.
- **Control por serie:** `uvx --from pyserial python -I serial_tools/placa_cmd.py --reset info sensores` manda comandos y espera el `OK`. `cyd_probe` acepta `ayuda`, `sensores`, `wifi`, `tactil`, `rot`, `vista`, `calibrar`, `barrido`, `madctl XX`, `led`, `beep`.
- **Linux:** el puerto es `/dev/ttyUSB0` (grupo `uucp`); `arduino-cli` en `~/.local/bin`.

- **Colores pálidos:** `tftPanel(0..3)` cambia la configuración de voltajes y gamma del panel y `tftSavePanel(n)` la guarda en NVS (`esptft/panel`) para todos los sketches.

### Monitor de sesiones de Claude (CYD)

`monitor_claude/` (servidor en la PC, ver su README) + `monitor_claude_esp32/` (UI táctil) + `mascota_vizsla/` (Tsuki, la vizsla del collar morado, en SVG). Se compila con `./placa.sh cyd024 monitor_claude_esp32 --upload`: trae su propio `partitions.csv` (casi 4 MB para el programa, sin zona de archivos), no hace falta `PartitionScheme`.

- **Probar sin subir:** `monitor_claude_pc/correr.sh` compila el mismo `.ino` para Linux (SDL2). `serial_tools/pantalla.py` manda órdenes y captura la pantalla de la placa, de la PC (`--pc`) o de ambas (`--ambas`, con % de diferencia).
- Las funciones de dibujo corren una vez por franja: usar `tc` (hora del cuadro), nunca `millis()`, o la animación sale partida.
- **Versión final:** `FINAL=1 ./placa.sh cyd024 monitor_claude_esp32 --upload` compila con `DEPURAR=0`: sin mensajes, órdenes ni capturas por USB (`pantalla.py` no funciona con ella). Los mensajes nuevos van con `traza(...)`, no con `Serial.printf`.
- **RAM en la CYD:** `ESP.getFreeHeap()` cuenta memoria que no sirve para datos; medir con `heap_caps_get_free_size(MALLOC_CAP_8BIT)` (`ramLibre()`).
- **El táctil y la pantalla comparten SPI:** no leer el táctil hasta que todas las franjas hayan salido, o la placa se reinicia.
- `libraries/EspLienzo`: dibujo por franjas de 24 renglones con suavizado; el núcleo 1 dibuja, el 0 envía, y las franjas iguales no se reenvían. No guarda la pantalla completa en RAM.
- La red va en su tarea del núcleo 0; la UI trabaja con una copia de los datos protegida con mutex.
- Estados, duraciones y órdenes de prueba (`E x n`, `K n`): `monitor_claude/README.md`. Las 5 animaciones por estado están en `mascota_vizsla/variantes.py`.
- `tsuki.h` y `letras.h` son generados (`mascota_vizsla/hacer_sprites.sh`). Certificados y token viven en `~/.config/monitor-claude/`, nunca en el repo.

---

## Errores críticos conocidos

### ❌ Usar Adafruit_ILI9341 con la pantalla del ESP32
El display del ESP32 es **ST7789V**, no ILI9341. La secuencia de inicialización es incompatible: solo se escribe parcialmente el GRAM y el resto de la pantalla muestra ruido/píxeles de estados anteriores.

**Fix:** usar `Adafruit_ST7789` con `tft.init(240, 320, SPI_MODE3)`.

### ❌ SPI lento en ESP32 setup() → Watchdog reset
Si el SPI es ≤ 1 MHz, un `fillScreen` de 320×240 tarda ~2.5 s. Cuatro `fillScreen` (para limpiar las 4 rotaciones) = ~10 s → el task watchdog del ESP32 (5 s por defecto) resetea el MCU a mitad del borrado, dejando el GRAM parcialmente escrito.

**Fix:** usar mínimo **10 MHz**, idealmente 20 MHz para cables cortos.

### ❌ Pin 13 como LED en el Uno
Pin 13 es SCK del SPI. Úsarlo como LED mientras el TFT está activo corrompe la comunicación.

---

## Compilar y subir

### Arduino Uno
```bash
arduino-cli compile -b arduino:avr:uno tft_display_uno
arduino-cli upload -b arduino:avr:uno -p /dev/cu.usbmodemXXXX tft_display_uno
```

### ESP32
```bash
arduino-cli compile --fqbn esp32:esp32:esp32 tft_display_esp32s
arduino-cli upload --fqbn esp32:esp32:esp32 --port /dev/cu.usbserial-0001 tft_display_esp32s
```

El puerto USB del ESP32 detectado en este equipo: `/dev/cu.usbserial-0001`

---

## Sketch de calibración (ESP32)

`tft_display_esp32s/tft_display_esp32s.ino` actualmente contiene un sketch de calibración que:
- Limpia todo el GRAM en las 4 rotaciones al arrancar
- Cicla ROT0→ROT1→ROT2→ROT3 cada 4 segundos
- Muestra borde doble blanco, marcadores de esquina, bandas RGB, número de rotación y dimensiones
- Imprime por Serial: `ROT=X  WxH`

Útil para verificar que toda la pantalla se escribe correctamente antes de portar el terminal.

---

## Terminal Mini-BASIC (Arduino Uno)

Sketch principal: `tft_display_uno/tft_display_uno.ino`

- **Baud:** 115200
- **Texto tamaño 1**, 8 px por línea
- Historial de 3 líneas al llenar pantalla
- Mini-BASIC: `print()`, `sum()`, `mul()`, `sub()`, `div()`, `concat()`, variables `V0–V7` / `A–H`, strings `S0$–S1$`
- GPIO: `out()`, `in()`, `high()`, `low()`
- VM bytecode: `bc()`, `bcsave`, `bclist`, `run`, `load`, `autorun`
- EEPROM: hasta 31 programas, layout v2 con autorun

**Límites críticos Uno:**
- Flash: ~99% usado (`32184 / 32256 bytes`) — cualquier adición puede romper el link
- RAM global: `1184 / 2048 bytes`
- Añadir features: preferir deduplicación y strings cortos en PROGMEM

---

## Librerías requeridas

| Librería | Para |
|----------|------|
| `Adafruit_ILI9341` | Arduino Uno + ILI9341 |
| `Adafruit_ST7735 and ST7789` | ESP32 + ST7789V |
| `Adafruit_GFX` | Ambas plataformas |
| `Adafruit_BusIO` | Dependencia de Adafruit |

---

## Mini IA (char-GRU)

GRU char-level de 2 capas (H=160, ~257k params) entrenada con el Quijote (Gutenberg pg2000), cuantizada a int8 y ejecutada en el ESP32 con `libraries/EspTinyIA`. Detalle en `ia_training/README.md` y `ia_training/PLAN.md`.

```bash
cd ia_training   # venv local: ~/.local/bin/uv venv --python 3.12 .venv && uv pip install --python .venv/bin/python -r requirements.txt
.venv/bin/python prepare_data.py && .venv/bin/python train.py --steps 4000 --device auto
.venv/bin/python export.py                                   # genera ../ia_texto_esp32/model_weights.h
make -C native_test && ./native_test/build/test_ops && ./native_test/build/tinyia_native --selftest
.venv/bin/python compare_native.py                           # logits bit-identicos numpy vs C++
cd .. && arduino-cli compile --upload --port /dev/cu.usbserial-0001 --fqbn esp32:esp32:esp32 \
    --library libraries/EspTftDisplay --library libraries/EspTinyIA ia_texto_esp32   # `upload` solo no acepta --library
ia_training/.venv/bin/python ia_training/serial_log.py --port /dev/cu.usbserial-0001 --seconds 60
```

**Regla fp-contract (crítica):** los resultados deben ser bit-idénticos entre numpy, Mac y ESP32, así que NO puede haber contracción FMA. Mac: `-ffp-contract=off`. ESP32 (Xtensa tiene `madd.s`): cada .cpp incluye `ti_fp.h` (`#pragma GCC optimize ("fp-contract=off")`); plan B: `--build-property "compiler.cpp.extra_flags=-ffp-contract=off"`. Sin libm (`ti_exp` propia), constantes en hex-float y Python en float32 estricto. El sketch usa `tft.cp437(true)` (ñ y tildes en CP437). `model_weights.h` es generado: no editar a mano.

## Glosario médico (sin IA generativa)

`glosario_medico_esp32/`: diccionario médico/enfermería offline. Busca la palabra (normalizada sin tildes, con plural/singular, prefijo, "contiene" y Levenshtein ≤2) y muestra el texto real de la fuente: no genera texto. Fuentes abiertas: MedlinePlus en español (dominio público NLM), Wikcionario y Wikipedia (CC BY-SA 4.0). Nada de libros con copyright (p. ej. Mosby): el repo es público. Texto en CP437, bloques de ~8 KB comprimidos con deflate crudo y descomprimidos con `tinfl` de la ROM (`#include "miniz.h"`, `tinfl_decompressor` estático: ~11 KB, no cabe en la pila del loop). Necesita `PartitionScheme=huge_app`.

```bash
cd ia_training
python3 -I medico/fuente_medlineplus.py data/medico/raw/mplus_topics_*.xml data/medico/medlineplus.jsonl
python3 -I medico/fuente_wikcionario.py data/medico/raw/eswiktionary.xml.bz2 data/medico/wikcionario.jsonl
python3 -I medico/fuente_wikipedia.py data/medico/wikipedia.jsonl 2
python3 -I medico/empaquetar.py ../glosario_medico_esp32/glosario_datos.h data/medico/glosario.bin data/medico/{wikcionario,medlineplus,wikipedia}.jsonl
python3 medico/consulta.py fiebre hipertencion     # misma búsqueda, en el Mac
medico/subir_glosario.sh                            # compila + sube (huge_app)
.venv/bin/python medico/terminal_placa.py           # preguntar por serie; o web http://<IP de la barra>/
```

`glosario_datos.h` es generado y no se commitea. Si existe `glosario_medico_esp32/secrets.h` (copia de la del reloj, ignorada) arranca la web.

---

## Troubleshooting rápido

| Síntoma | Causa probable |
|---------|----------------|
| Pantalla en blanco | Alimentación, backlight, pines CS/DC/RST incorrectos |
| Solo parte de pantalla (ruido en resto) | Librería incorrecta (ILI9341 vs ST7789V) o SPI muy lento (watchdog ESP32) |
| Texto/imagen espejada o girada | Rotación incorrecta — probar ROT 0–3 |
| Ruido persistente entre rotaciones | SPI < 10 MHz en ESP32 → watchdog reset parcial |
| `save failed/full` en Uno | EEPROM llena; usar `eperase` |
| Link error Uno "text section exceeds" | Flash lleno; reducir features o strings |
