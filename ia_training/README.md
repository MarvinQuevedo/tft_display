# ia_training: mini IA de texto (char-GRU int8, Don Quijote)

Pipeline completo para entrenar una GRU de 2 capas (H=160) sobre Don Quijote (Gutenberg pg2000),
exportarla a int8 y ejecutarla bit-exacta en la Mac y en el ESP32.

```bash
cd ia_training
~/.local/bin/uv venv --python 3.12 .venv && ~/.local/bin/uv pip install --python .venv/bin/python -r requirements.txt
.venv/bin/python prepare_data.py                 # descarga, limpia, train/val
.venv/bin/python train.py --steps 4000 --device auto
.venv/bin/python sample.py --prompt "en un lugar de la mancha" --n 400
.venv/bin/python export.py                       # export/model_q.npz + ../ia_texto_esp32/model_weights.h
make -C native_test && ./native_test/build/test_ops && ./native_test/build/tinyia_native --selftest
.venv/bin/python compare_native.py               # logits bit-identicos numpy vs C++
```

ESP32 (desde la raiz del repo):
```bash
arduino-cli compile --upload --port /dev/cu.usbserial-0001 --fqbn esp32:esp32:esp32 \
  --library libraries/EspTftDisplay --library libraries/EspTinyIA ia_texto_esp32
ia_training/.venv/bin/python ia_training/serial_log.py --port /dev/cu.usbserial-0001 --seconds 60
```

Reglas de exactitud (ver `PLAN.md` seccion 0): matvec int8 con acumulador int32, `ti_exp` propia
(sin libm), constantes en hex-float, float32 estricto en Python, sin FMA (`-ffp-contract=off`).
Los hashes dorados se escriben en `model_weights.h` y los recalculan el test nativo y el ESP32.

## Subir a la placa y ver la velocidad en vivo

```bash
ia_training/upload_esp32.sh                       # compila y sube ia_texto_esp32
cd ia_training && .venv/bin/python speed_monitor.py   # velocidad en vivo (no reinicia la placa)
```

`upload_esp32.sh` crea `/tmp/esp32_upload.lock` mientras sube; `speed_monitor.py` suelta el
puerto mientras ese archivo existe y se reconecta solo después.

Controles en la placa:
- **BOOT corto**: siguiente frase de la lista (corta el párrafo actual).
- **BOOT largo** (>0.7 s): alterna impresión directa / efecto máquina de escribir.

Por Serial (115200): `1`..`16` elige frase, `r` al azar, `p <texto>` frase propia,
`t` alterna el efecto, `l` lista las frases.

### Optimizaciones del motor (medidas en la placa, GRU 2x160)

| Paso | letras/s |
|---|---|
| Base (`-Os`, pesos en flash) | 42.6 |
| `-O2` en EspTinyIA | 47.7 |
| + pesos en RAM (`cacheWeights`, trozos de 32 filas) | 72.7 |
| + matvec repartida entre los 2 núcleos (`setParallel`) | 124.6 |

Todas mantienen el resultado bit-exacto (el selftest del arranque compara los hashes).
