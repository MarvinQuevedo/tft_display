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
