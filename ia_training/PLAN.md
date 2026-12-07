# Plan: mini IA de texto por caracteres (Don Quijote, GRU int8) en ESP32 + TFT

Todos los comandos se ejecutan desde `/Users/marvin/Projects/learn/tft_display` salvo indicación. Rama `main`.

## 0. Decisiones de diseño

### Arquitectura: GRU char-level de 2 capas, H=160
Elegido sobre un transformer diminuto porque:
- El estado es O(1) en RAM (~10 KB). La KV cache de un transformer no cabe en ~270 KB con contexto útil.
- La generación infinita sale natural.
- Es fácil hacerla bit-exacta entre Python, Mac y ESP32.

RMSNorm y softmax se implementan igual como piezas genéricas con test, para el futuro. La atención no entra en esta versión.

**Hiperparámetros** (en `ia_training/config.py`; `--hidden` y `--layers` configurables sin tocar el C++):
- Vocabulario V≈50 (fijo, ver más abajo).
- Embedding E=32, solo en entrenamiento; al exportar se pliega en la capa 1.
- `nn.GRU(32, 160, num_layers=2, batch_first=True, dropout=0.1)` seguido de `Linear(160→V)`.
- TBPTT seq_len=128, batch=128 streams.
- AdamW lr 3e-3, warmup 100 pasos, luego coseno hasta 3e-4; wd 0; clip 1.0; **4000 pasos**.
- Evaluación cada 250 pasos; se guarda el mejor por val loss.
- Alternativa si la calidad no convence: H=192, o 1 capa con H=256.

**Tamaño (V=64, H=160):** ≈271 KB int8 más ≈12 KB de floats, unos 285 KB en flash. Cabe en la partición por defecto (1.3 MB).
- Inferencia: tabla plegada V×3H, L1 W_hh 480×160, L2 W_ih 480×160, L2 W_hh 480×160 y out V×160.

**RAM:** buffers estáticos de unos 10 KB (máximos `TI_MAX_HIDDEN=256`, `TI_MAX_VOCAB=96`, `TI_MAX_LAYERS=3`). Heap libre esperado: ≥200 KB.

**Velocidad esperada:** unos 241k MAC int8 por token. El límite probable es el ancho de banda de la flash: **60–120 tok/s**. Aceptación: ≥30 tok/s.

### Exactitud numérica (crítico)
Objetivo: **logits bit-idénticos** entre la referencia numpy (`tinyia_ref.py`) y el C++ nativo de la Mac, y por tanto tokens idénticos.

1. **Matvec entero exacto**
   - Pesos int8 por fila, simétricos en [-127, 127].
   - La activación de entrada a toda matvec está en [-1, 1] (salida de la GRU). Se cuantiza con escala estática 1/127: `q = clamp((int)floorf(x*127.0f + 0.5f), -127, 127)`.
   - Acumulador int32: `acc = Σ w_q*x_q`.
   - Salida: `y = (float)acc * rowscale[i] + bias[i]`, con `rowscale = s_row/127` precalculado como float32. Dos sentencias, sin FMA.
   - Python: `W_q.astype(np.int32) @ x_q.astype(np.int32)`, luego `.astype(np.float32) * rowscale + bias` en float32.
   - Assert: `cols ≤ 1040`.
2. **Sin libm.** `ti_exp` propia, espejada operación a operación en numpy float32:
   ```
   x = clamp(x, -87, 88)
   n = floorf(x*LOG2E + 0.5f)
   r = x - n*LN2_HI;  r = r - n*LN2_LO
   p = C6; p = p*r + C5; p = p*r + C4; p = p*r + C3; p = p*r + 0.5f; p = p*r + 1.0f; p = p*r + 1.0f
   s = bitcast<float>(((int32)n + 127) << 23)
   return p*s
   ```
   - C6..C3 = 1/720, 1/120, 1/24, 1/6.
   - `ti_sigmoid(x) = 1.0f / (1.0f + ti_exp(-x))`
   - `ti_tanh(x) = 2.0f*ti_sigmoid(2.0f*x) - 1.0f`
   - **Las constantes van como hex-float idénticos** en C++ (`0x1.715476p+0f`) y en Python (`np.float32(float.fromhex(...))`). Se generan con `float(np.float32(v)).hex()`.
3. **Python en float32 estricto.** Escalares `np.float32`, arrays `float32`. Nunca `np.sum`/`np.mean`/`np.dot` en float: las reducciones van en bucle secuencial.
4. **Sin contracción FMA.**
   - Mac: `clang++ -ffp-contract=off` más `#pragma clang fp contract(off)` en cada .cpp.
   - ESP32: en cada .cpp
     ```
     #if defined(__GNUC__) && !defined(__clang__)
     #pragma GCC optimize ("fp-contract=off")
     #endif
     ```
     Plan B: `--build-property "compiler.cpp.extra_flags=-ffp-contract=off"`.
5. **GRU con el orden de PyTorch, gates [r, z, n]**, b_hn dentro del producto por r:
   ```
   gh = W_hh·q(h_old) + b_hh                      (3H)
   gi = capa 1: dequant(tabla[tok])  |  capa ≥2: W_ih·q(h_capa_anterior_nuevo) + b_ih
   r = σ(gi_r + gh_r);  z = σ(gi_z + gh_z)
   n = tanh(gi_n + r*gh_n)
   h_new = (1.0f - z)*n + z*h_old
   ```
   En la capa 1: `dequant(tabla[tok])[j] = (float)q[tok][j] * s_tok`. La tabla ya incluye b_ih.
6. **Muestreo determinista**
   - RNG xorshift32 (`x^=x<<13; x^=x>>17; x^=x<<5`). Seed 0 se cambia por 0x9E3779B9. Comprobación: seed 2463534242 → primer valor 723471715.
   - `temp ≤ 0` es greedy: argmax, y en empate gana el índice menor.
   - En otro caso:
     - `inv_t = 1.0f/temp`
     - top-k por logit descendente (empate: índice menor), con selección parcial de k pasadas
     - `m = logit[idx0]`
     - `e_i = ti_exp((logit[idx_i]-m)*inv_t)`
     - `sum` secuencial
     - `u = (float)(rng()>>8) * 0x1p-24f`, `target = u*sum`
     - se devuelve el primer i con `target < acc` acumulado; si no hay, `idx_{k-1}`
   - Una sola llamada al RNG por token.
7. **Hash dorado:** FNV-1a de 32 bits sobre los ids generados (un byte cada uno, sin el prompt). Dos casos desde el prompt `"en un lugar de la mancha"`:
   - greedy, 200 tokens
   - muestreo, 200 tokens, seed 1234, temp 0.8, top-k 10

   El exportador los escribe en `model_weights.h`. El test nativo y el ESP32 los recalculan.

### Dataset y vocabulario
- Fuente: `https://www.gutenberg.org/cache/epub/2000/pg2000.txt` (aprobada por el usuario). Se descarga a `ia_training/data/raw/pg2000.txt` si no existe. Imprimir tamaño y sha256.
- Limpieza:
  - Quitar el BOM.
  - Recortar entre `\*\*\* ?START OF (THE|THIS) PROJECT GUTENBERG` y `...END OF...`, con assert de que ambas existen.
  - Normalizar `\r\n` a `\n` y aplicar NFC.
  - Unir las líneas de cada párrafo con un espacio; los párrafos quedan separados por un `\n` único.
  - Colapsar espacios.
- Todo en **minúsculas**.
- Mapeos:
  - `— – ‐` → `-`
  - `« » " "` → `"`
  - `' '` → `'`
  - `à è ì ò ù` → `á é í ó ú`
  - `ï` → `i`
  - `…` → `...`
  - Dígitos: eliminarlos.
- **Vocabulario fijo, en este orden:** `\n`, espacio, `a`–`z`, `á é í ó ú ü ñ`, `. , ; : ¿ ? ¡ ! - " ' ( )`.
  - Lo que quede fuera se elimina y se informa con sus conteos. Assert: descartes < 0.1%.
  - El orden no cambia después de entrenar.
- **Pantalla:** `tft.cp437(true)`. `MODEL_VOCAB_CP437`:
  - á=0xA0, é=0x82, í=0xA1, ó=0xA2, ú=0xA3, ü=0x81, ñ=0xA4, ¿=0xA8, ¡=0xAD
  - ASCII igual
  - `\n`=0x0A
- **Mayúsculas en pantalla:** a–z → A–Z, ñ → Ñ (0xA5), é → É (0x90). á/í/ó/ú → A/I/O/U, porque CP437 no tiene esas mayúsculas con tilde.
- `MODEL_VOCAB_UTF8[V]` (`const char*`) para Serial y la Mac.
- Split: el 95% inicial es train y el 5% final es val. Se guarda en `data/train.bin` y `data/val.bin` (uint8) más `data/vocab.json`.

## 1. Archivos

### `libraries/EspTinyIA/` (C++17 puro, sin Arduino en el núcleo, sin malloc)
- `library.properties`:
  - `name=EspTinyIA`, `version=0.1.0`, `author/maintainer=marvin`
  - `sentence=Motor de inferencia int8 diminuto (GRU char-level) en C++ puro para ESP32 y PC.`
  - `category=Data Processing`, `architectures=*`, `includes=EspTinyIA.h`
- `README.md`: API, formato de pesos, reglas de exactitud y cómo regenerar el modelo.
- `src/EspTinyIA.h`: include paraguas, namespace `tinyia`, versión y máximos `TI_MAX_*` (con `#ifndef`).
- `src/ti_math.h/.cpp`:
  - `ti_exp`, `ti_sigmoid`, `ti_tanh` (escalares y vectoriales).
  - `TI_HOT` = `IRAM_ATTR` si `ESP_PLATFORM` (vía `esp_attr.h`); vacío en otro caso.
  - Pragmas fp-contract aquí y en todos los .cpp.
- `src/ti_quant.h/.cpp`:
  - `struct TiQMatrix { const int8_t* w; const float* rowscale; const float* bias; uint16_t rows, cols; };`
  - `ti_quant_unit(x, q, n)`: escala estática 127.
  - `ti_quant_absmax(...)`: dinámica, para el futuro.
  - `ti_matvec_q8(M, xq, y)`: acumulador int32, desenrollado ×4. Si `bias` es nullptr, la salida es `(float)acc*rowscale`.
- `src/ti_layers.h/.cpp`:
  - `ti_embedding_q8(table, tok, out)`
  - `ti_gru_cell(...)`
  - `ti_softmax(x, n, temp)`
  - `ti_rmsnorm(x, g, y, n, eps)`: suma secuencial y `1.0f/sqrtf`.
- `src/ti_sampler.h/.cpp`: `TiRng {seed, next}`, `ti_argmax`, `ti_sample_topk(logits, n, temp, k, rng)` y `ti_fnv1a(h, b)`.
- `src/ti_vocab.h/.cpp`: `ti_encode_utf8(s, vocab, V, out, max)`. Empareja el carácter multibyte más largo y salta los desconocidos.
- `src/ti_char_gru.h/.cpp`:
  ```cpp
  struct TiGruLayer { TiQMatrix w_ih; TiQMatrix w_hh; };   // capa 0: w_ih no se usa
  struct TiCharGruModel { const char* name; uint16_t vocab, hidden, layers;
                          TiQMatrix emb_table; /* V x 3H, b_ih plegado */
                          TiGruLayer layer[TI_MAX_LAYERS]; TiQMatrix out; };
  class TiCharGru { public:
    bool begin(const TiCharGruModel* m); void reset();
    const float* step(uint8_t tok); void feed(const uint8_t* toks, int n);
    const float* logits() const;
  private: float h_[TI_MAX_LAYERS][TI_MAX_HIDDEN]; int8_t hq_[TI_MAX_HIDDEN];
           float gi_[3*TI_MAX_HIDDEN], gh_[3*TI_MAX_HIDDEN], logits_[TI_MAX_VOCAB]; const TiCharGruModel* m_; };
  ```
  En el ESP32, instanciarla como global/static, nunca en la pila.

### `ia_training/`
- `.python-version` con 3.12.
- `requirements.txt` con `torch`, `numpy` y `pyserial`.
- `README.md` con el pipeline.
- `config.py`: rutas, URL, vocabulario, hiperparámetros, prompt y parámetros dorados, y la tabla CP437.
- `prepare_data.py`: descarga, limpieza, informe y split. Imprime V, tamaños y una muestra de 300 caracteres.
- `model.py`: `CharGRU`. `forward(x, h)` devuelve `(logits, h)`.
- `train.py`:
  - TBPTT con estado: B=128 streams contiguos; ventanas de 129 caracteres; `h.detach()`.
  - Reset de h al dar la vuelta, más reset aleatorio de cada stream con p=0.02.
  - `--device auto|cpu|mps`: auto mide 20 pasos en cada uno y elige el más rápido.
  - Evaluación cada 250 pasos en val (hasta 200k caracteres, con estado). Log en nats/char y bits/char, pasos/s y ETA.
  - `checkpoints/best.pt` y `checkpoints/last.pt`; `torch.manual_seed(0)`.
- `sample.py`: generación con el modelo float. Argumentos `--prompt --n --temp --topk --seed`.
- `tinyia_ref.py`: referencia numpy que espeja EspTinyIA exactamente.
  - `RefCharGru(npz, quant=True|False)`.
  - CLI `--mode greedy|sample --prompt --n --seed --temp --topk --dump-logits f.bin --ids`.
- `export.py`:
  1. Paridad torch↔ref-float en 300 pasos: max|Δ| < 1e-4.
  2. Plegado: `table[v] = W_ih_l0 @ emb[v] + b_ih_l0`.
  3. Cuantización por fila: `s=max|w|/127` (si es 0, 1.0), `q=clip(rint(w/s))`. `rowscale=s/127` para las matvec y `rowscale=s` para la tabla.
  4. Guarda `export/model_q.npz`.
  5. Loss en val (50k caracteres): float contra int8. Imprime el Δ.
  6. Calcula los hashes dorados.
  7. Escribe `../ia_texto_esp32/model_weights.h`:
     - Macros `MODEL_NAME`, `MODEL_VOCAB/HIDDEN/LAYERS/PARAMS/BYTES`, `MODEL_VAL_LOSS_F/Q`, `MODEL_GOLDEN_*`.
     - `MODEL_VOCAB_UTF8` y `MODEL_VOCAB_CP437`.
     - `alignas(4) static const int8_t mw_*[]` con 32 por línea; floats en hex-float.
     - `static const tinyia::TiCharGruModel MODEL`.
  8. Imprime el resumen.
- `compare_native.py`:
  - Casos: greedy 1000 tokens; muestreo 1000 tokens con seeds 1234, 42 y 7 (temp 0.8, k 10); y temp 1.0 con k=V.
  - Compara ids y logits (float32 LE `[n][V]`) con `np.array_equal`.
  - Imprime el primer paso donde difieren. Exit 1 si hay diferencias.
- `serial_log.py`: `--port --baud 115200 --seconds 60`. Guarda en `runs/esp32_<fecha>.log` y puede resetear con DTR/RTS.
- `native_test/Makefile`: `-std=c++17 -O2 -Wall -Wextra -ffp-contract=off -I../../libraries/EspTinyIA/src -I../../ia_texto_esp32`. Targets `build/tinyia_native`, `build/test_ops`, `test` y `clean`.
- `native_test/main.cpp`: la CLI equivalente, más `--selftest`, que compara los hashes con las macros, imprime `selftest greedy OK/FAIL`, `sample OK/FAIL` y tok/s.
- `native_test/test_ops.cpp`:
  - `ti_exp` frente a `std::exp` en [-20, 20] con 10k puntos: error relativo < 3e-6.
  - sigmoid y tanh: error absoluto < 1e-6.
  - `ti_exp(0)==1`.
  - xorshift: 723471715.
  - softmax suma 1 ± 1e-6.
  - rmsnorm: 1e-5.
  - matvec en un caso pequeño a mano.
  - `ti_encode_utf8("señor ¿qué?")`.

### `ia_texto_esp32/`
- `ia_texto_esp32.ino` (ver la fase 4).
- `model_weights.h` (generado; sí se commitea).

### Otros
- `.gitignore`: añadir `ia_training/.venv/`, `ia_training/data/`, `ia_training/checkpoints/`, `ia_training/export/`, `ia_training/runs/`, `__pycache__/` y `*.pt`.
- `CLAUDE.md`: añadir las nuevas carpetas al árbol y una sección "Mini IA (char-GRU)" con los comandos y la regla de fp-contract.

## 2. Fases

### Fase 0: entorno
```bash
cd ia_training
~/.local/bin/uv venv --python 3.12 .venv
~/.local/bin/uv pip install --python .venv/bin/python -r requirements.txt
.venv/bin/python -c "import torch,numpy,serial;print(torch.__version__,numpy.__version__,torch.backends.mps.is_available())"
```

### Fase 1: datos y entrenamiento
```bash
.venv/bin/python prepare_data.py
.venv/bin/python train.py --steps 4000 --device auto
.venv/bin/python sample.py --prompt "en un lugar de la mancha" --n 400 --temp 0.8 --topk 10 --seed 1
```
Hecho cuando:
- Hay ≈2.0–2.2M caracteres, V entre 45 y 64 y descartes < 0.1%.
- El entrenamiento tarda menos de 15 min.
- La **val loss es ≤ 1.65 nats/char**.
- Las muestras tienen palabras españolas reales en su mayoría.

Si no: 6000 pasos o `--hidden 192`.

### Fase 2: export
```bash
.venv/bin/python export.py
```
Hecho cuando:
- La paridad da < 1e-4.
- El **Δ de loss int8−float es ≤ 0.05**.
- Se genera `model_weights.h` con los hashes.

### Fase 3: prueba nativa en la Mac
```bash
make -C ia_training/native_test
./ia_training/native_test/build/test_ops
./ia_training/native_test/build/tinyia_native --selftest
cd ia_training && .venv/bin/python compare_native.py
```
Hecho cuando:
- `test_ops` termina con exit 0.
- El selftest da OK en ambos casos.
- `compare_native` da **ids 1000/1000 y logits con max|Δ| = 0.0** en los 5 casos.

Si hay diferencias, revisar en este orden:
1. constantes que no son hex
2. promoción a float64
3. `np.sum`
4. FMA
5. orden de las operaciones en `h_new`

### Fase 4: ESP32
`ia_texto_esp32.ino`:
- Incluye `<EspTftDisplay.h>`, `<EspTinyIA.h>` y `"model_weights.h"`. **Sin WiFi.h.**
- Globales: `static tinyia::TiCharGru gru; static tinyia::TiRng rng;`.
- **Arranque:** mini-consola con el estilo de `tft_clock_esp32.ino` (`conPrompt`, `conKV`, `conKVf`, `conStatus`, `CON_LEFT=6`, `CON_LINE_H=9`). Banner `[ esp32 // tiny-ia : quijote ]` con una línea en y=14.
  - `> model.load()`: name, arch, vocab, params, KB y status.
  - `> mem.info()`: FreeHeap, MinFreeHeap, largest block, sketch size/free y CPU MHz.
  - `> selftest()`: hashes greedy y sample OK/FAIL, más tok/s puros medidos con `micros()`; `yield()` cada 32 tokens.
  - `> generate()`
  - Todo se repite por Serial.
- `tft.cp437(true)` justo después de `tftBegin(TFT_LANDSCAPE)`.
- **Layout:**
  - Barra de estado en y=0..13: modelo, tok/s, heap, T y k. Línea en y=15.
  - Cuerpo desde y=20 con `TXT_SIZE=2`: `COLS=(320-12)/12=25` y `ROWS=(240-20)/18=12`, todo derivado de constantes.
- **Buffer:** `lines[ROWS][COLS]` (CP437) más `colr` (generado/prompt). Scroll por software, redibujando con `setTextColor(fg,bg)`.
- **Máquina de escribir:**
  - Lookahead de palabra: `nextWord()` genera hasta un espacio, `\n` o COLS caracteres.
  - Salto de línea si la palabra no cabe; se omite el espacio al inicio de línea.
  - Retardo de `30 + rng()%25` ms por letra; +220 ms tras `.?!` y +100 ms tras `,;:`.
  - Cursor `_` parpadeante.
- **Mayúsculas:**
  - Flag `capNext` al inicio del párrafo y tras `.?!`; se mantiene a través de espacio, `¿`, `¡`, `"` y `-`.
  - Opcional: capitalizar los nombres propios `quijote, sancho, dulcinea, mancha, rocinante, panza, toboso`.
- **Por párrafo:**
  - `gru.reset()`.
  - Prompt al azar de `{"en un lugar de la mancha","dijo don quijote","respondió sancho","señor caballero","la sin par dulcinea","en esto llegaron"}`, tecleado a 15 ms por carácter en color de prompt y pasado por `feed`.
  - Generar con `TEMP=0.8` y `TOPK=10` hasta `\n` con ≥80 caracteres generados, o hasta 600.
  - Al terminar: línea en blanco y pausa de 2.5 s.
  - Semilla `esp_random()`, impresa por Serial.
- **Métricas:** `micros()` solo de step+sample. Por Serial:
  ```
  [gen] chars=%d infer_us=%lu tok/s=%.1f heap=%u minheap=%u
  ```
  Además, el texto en UTF-8.

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 --library libraries/EspTftDisplay --library libraries/EspTinyIA ia_texto_esp32
arduino-cli compile --upload --port /dev/cu.usbserial-0001 --fqbn esp32:esp32:esp32 --library libraries/EspTftDisplay --library libraries/EspTinyIA ia_texto_esp32
ia_training/.venv/bin/python ia_training/serial_log.py --port /dev/cu.usbserial-0001 --seconds 60
```
Hecho cuando:
- Compila sin warnings de la librería, con un sketch < 1.3 MB.
- Serial muestra `selftest greedy OK` y `sample OK`.
- El heap libre es ≥200 KB y estable.
- La inferencia es **≥30 tok/s**.
- Se ve bien: ñ y tildes, mayúsculas, scroll limpio y sin resets durante 5 minutos.

## 3. Riesgos
1. PyTorch con Python 3.14: usar el venv con 3.12.
2. `nn.GRU` en MPS puede ser lento: `--device auto`.
3. Pérdida de bit-exactitud (FMA, libm, `np.sum`, literales decimales, float64): seguir las reglas del punto 0 y el build-property como plan B.
4. Ancho de banda de flash: copiar W_hh a DRAM, `TI_HOT`, o `#pragma GCC optimize("O2")` en `ti_quant.cpp`.
5. Header de ~1.2 MB: compila más lento; usar 32 valores por línea.
6. Sin `cp437(true)` los glifos salen desplazados. No hay Á/Í/Ó/Ú en CP437.
7. Deriva del estado: reset en cada párrafo.
8. Stack y watchdog: objetos globales y `yield()`.
9. Calidad modesta, esperable en un modelo de unos 260k parámetros.
10. Marcadores de Gutenberg distintos: regex tolerante y assert.
