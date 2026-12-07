"""Configuración compartida del pipeline de la mini IA (char-GRU, Don Quijote)."""
import os

ROOT = os.path.dirname(os.path.abspath(__file__))
DATA_DIR = os.path.join(ROOT, "data")
RAW_PATH = os.path.join(DATA_DIR, "raw", "pg2000.txt")
TRAIN_BIN = os.path.join(DATA_DIR, "train.bin")
VAL_BIN = os.path.join(DATA_DIR, "val.bin")
VOCAB_JSON = os.path.join(DATA_DIR, "vocab.json")
CKPT_DIR = os.path.join(ROOT, "checkpoints")
EXPORT_DIR = os.path.join(ROOT, "export")
RUNS_DIR = os.path.join(ROOT, "runs")
MODEL_NPZ = os.path.join(EXPORT_DIR, "model_q.npz")
ESP_DIR = os.path.join(ROOT, "..", "ia_texto_esp32")
WEIGHTS_H = os.path.join(ESP_DIR, "model_weights.h")
NATIVE_BIN = os.path.join(ROOT, "native_test", "build", "tinyia_native")

URL = "https://www.gutenberg.org/cache/epub/2000/pg2000.txt"

# Vocabulario fijo (el orden no cambia después de entrenar)
VOCAB = (["\n", " "] + [chr(c) for c in range(ord("a"), ord("z") + 1)]
         + list("áéíóúüñ") + list(".,;:¿?¡!-\"'()"))
V = len(VOCAB)

# Hiperparámetros
EMB = 32
HIDDEN = 160
LAYERS = 2
DROPOUT = 0.1
SEQ_LEN = 128
BATCH = 128
LR_MAX = 3e-3
LR_MIN = 3e-4
WARMUP = 100
STEPS = 4000
CLIP = 1.0
EVAL_EVERY = 250
VAL_FRAC = 0.05

# Prompt y parámetros dorados
GOLDEN_PROMPT = "en un lugar de la mancha"
GOLDEN_N = 200
GOLDEN_SAMPLE = dict(seed=1234, temp=0.8, topk=10)

# CP437 para el TFT (tft.cp437(true))
CP437 = {"á": 0xA0, "é": 0x82, "í": 0xA1, "ó": 0xA2, "ú": 0xA3, "ü": 0x81,
         "ñ": 0xA4, "¿": 0xA8, "¡": 0xAD}
# Mayúsculas en pantalla (CP437 no tiene Á Í Ó Ú)
CP437_UPPER = {"ñ": 0xA5, "é": 0x90, "á": ord("A"), "í": ord("I"),
               "ó": ord("O"), "ú": ord("U"), "ü": 0x9A}


def cp437_of(ch):
    if ch in CP437:
        return CP437[ch]
    return ord(ch)  # ASCII y \n=0x0A


def cp437_upper_of(ch):
    if ch in CP437_UPPER:
        return CP437_UPPER[ch]
    if "a" <= ch <= "z":
        return ord(ch.upper())
    return cp437_of(ch)
