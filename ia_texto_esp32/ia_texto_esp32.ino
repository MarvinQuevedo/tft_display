/*
 * Mini IA de texto en ESP32 + ST7789V (240x320, landscape).
 *
 * GRU char-level (2 capas, int8) entrenada con el Quijote; la inferencia corre
 * entera en el ESP32 (libraries/EspTinyIA). El texto sale en pantalla como una
 * maquina de escribir. Sin WiFi.
 *
 * Arranque: mini-consola (model.load / mem.info / selftest) y luego generacion infinita.
 * Regenerar pesos: ver ia_training/README.md  (model_weights.h es generado).
 *
 * Compilar:
 *   arduino-cli compile --fqbn esp32:esp32:esp32 --library libraries/EspTftDisplay \
 *       --library libraries/EspTinyIA ia_texto_esp32
 */
#include <EspTftDisplay.h>   // pantalla ST7789V + pines
#include <EspTinyIA.h>
#include <esp_random.h>
#include "model_weights.h"

// ---- Parametros de generacion ----
static const float    TEMP        = 0.8f;
static const int      TOPK        = 10;
static const int      MIN_CHARS   = 80;     // generar hasta '\n' con >= MIN_CHARS caracteres
static const int      MAX_CHARS   = 600;
static const char* const PROMPTS[] = {
    "en un lugar de la mancha", "dijo don quijote", "respondi\xc3\xb3 sancho",
    "se\xc3\xb1or caballero", "la sin par dulcinea", "en esto llegaron" };
static const char* const NAMES[] = { "quijote", "sancho", "dulcinea", "mancha", "rocinante", "panza", "toboso" };

// ---- Motor (global: nunca en la pila) ----
static tinyia::TiCharGru gru;
static tinyia::TiRng     rng;

// ---- Colores ----
static uint16_t COL_BG, COL_TEXT, COL_PROMPT_TXT, COL_DIM, COL_TITLE, COL_PROMPT, COL_CMD,
                COL_LABEL, COL_VAL, COL_OK, COL_ERR, COL_BAR, COL_CURSOR;

// ---- Layout ----
static const int16_t SCR_W = 320, SCR_H = 240;
static const int16_t CON_LEFT = 6, CON_LINE_H = 9;
static const int16_t BAR_H = 14;
static const int16_t TXT_SIZE = 2;
static const int16_t CHAR_W = 6 * TXT_SIZE, LINE_H = 9 * TXT_SIZE;   // 12 x 18
static const int16_t BODY_X = CON_LEFT, BODY_Y = 20;
static const int16_t COLS = (SCR_W - 2 * CON_LEFT) / CHAR_W;         // 25
static const int16_t ROWS = (SCR_H - BODY_Y) / LINE_H;               // 12

static uint8_t lines[ROWS][COLS];   // CP437, 0 = vacio
static bool    isPrompt[ROWS][COLS];
static int16_t curRow = 0, curCol = 0;
static bool    capNext = true;
static bool    cursorOn = false;

// ---- Estado de metricas ----
static float    lastToks = 0;
static uint32_t inferUs = 0;

// ==================== Mini-consola de arranque ====================
static int16_t conY = 0;

static void conPrompt(const char* cmd) {
    tft.setTextSize(1);
    tft.setTextColor(COL_PROMPT); tft.setCursor(CON_LEFT, conY); tft.print("> ");
    tft.setTextColor(COL_CMD);    tft.print(cmd);
    conY += CON_LINE_H;
    Serial.printf("> %s\n", cmd);
    delay(120);
}
static void conKV(const char* label, const char* value, uint16_t valCol = 0) {
    tft.setTextSize(1); tft.setTextColor(COL_LABEL);
    tft.setCursor(CON_LEFT + 12, conY);
    char buf[16]; snprintf(buf, sizeof(buf), "%-9s: ", label);
    tft.print(buf);
    tft.setTextColor(valCol ? valCol : COL_VAL); tft.print(value);
    conY += CON_LINE_H;
    Serial.printf("  %s%s\n", buf, value);
    delay(40);
}
static void conKVf(const char* label, const char* fmt, ...) {
    char vbuf[48]; va_list ap; va_start(ap, fmt); vsnprintf(vbuf, sizeof(vbuf), fmt, ap); va_end(ap);
    conKV(label, vbuf);
}
static void conStatus(bool ok) {
    tft.setTextSize(1); tft.setTextColor(COL_LABEL);
    tft.setCursor(CON_LEFT + 12, conY); tft.print("status   : ");
    tft.setTextColor(ok ? COL_OK : COL_ERR); tft.print(ok ? "OK" : "FAIL");
    conY += CON_LINE_H + 4;
    Serial.printf("  status   : %s\n", ok ? "OK" : "FAIL");
    delay(180);
}

// ==================== Golden / selftest ====================
static uint32_t runGolden(bool sample, uint32_t* usOut) {
    uint8_t p[64];
    int np = tinyia::ti_encode_utf8(MODEL_GOLDEN_PROMPT, MODEL_VOCAB_UTF8, MODEL_VOCAB, p, 64);
    gru.reset();
    gru.feed(p, np);
    tinyia::TiRng r; r.seed(MODEL_GOLDEN_SEED);
    uint32_t h = TI_FNV_INIT;
    uint32_t t0 = micros();
    for (int i = 0; i < MODEL_GOLDEN_N; i++) {
        const float* lg = gru.logits();
        int t = sample ? tinyia::ti_sample_topk(lg, MODEL_VOCAB, MODEL_GOLDEN_TEMP, MODEL_GOLDEN_TOPK, r)
                       : tinyia::ti_argmax(lg, MODEL_VOCAB);
        h = tinyia::ti_fnv1a(h, (uint8_t)t);
        if (i < MODEL_GOLDEN_N - 1) gru.step((uint8_t)t);
        if ((i & 31) == 31) yield();
    }
    *usOut = micros() - t0;
    return h;
}

// ==================== Pantalla de texto ====================
static void cellXY(int r, int c, int16_t& x, int16_t& y) { x = BODY_X + c * CHAR_W; y = BODY_Y + r * LINE_H; }

static void drawCell(int r, int c) {
    uint8_t ch = lines[r][c];
    if (!ch) return;
    int16_t x, y; cellXY(r, c, x, y);
    uint16_t col = isPrompt[r][c] ? COL_PROMPT_TXT : COL_TEXT;
    tft.drawChar(x, y, ch, col, col, TXT_SIZE);   // fg==bg: no pinta fondo
}

static void cursorDraw(bool on) {
    if (curCol >= COLS) { cursorOn = false; return; }
    int16_t x, y; cellXY(curRow, curCol, x, y);
    tft.fillRect(x, y, CHAR_W, LINE_H, COL_BG);
    if (on) tft.drawChar(x, y, '_', COL_CURSOR, COL_CURSOR, TXT_SIZE);
    cursorOn = on;
}

// espera ms parpadeando el cursor
static void waitMs(uint32_t ms) {
    uint32_t t0 = millis();
    while (millis() - t0 < ms) {
        bool on = (((millis() - t0) / 250) & 1) == 0;
        if (on != cursorOn) cursorDraw(on);
        delay(10);
    }
}

static void redrawBody() {
    tft.fillRect(0, BODY_Y, SCR_W, SCR_H - BODY_Y, COL_BG);
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) drawCell(r, c);
}

static void clearBody() {
    memset(lines, 0, sizeof(lines)); memset(isPrompt, 0, sizeof(isPrompt));
    curRow = curCol = 0; capNext = true;
    tft.fillRect(0, BODY_Y, SCR_W, SCR_H - BODY_Y, COL_BG);
}

static void newLine() {
    if (cursorOn) cursorDraw(false);
    curCol = 0;
    if (curRow < ROWS - 1) { curRow++; return; }
    memmove(lines[0], lines[1], sizeof(lines) - sizeof(lines[0]));
    memmove(isPrompt[0], isPrompt[1], sizeof(isPrompt) - sizeof(isPrompt[0]));
    memset(lines[ROWS - 1], 0, COLS); memset(isPrompt[ROWS - 1], 0, COLS);
    redrawBody();
}

static void drawBar() {
    tft.fillRect(0, 0, SCR_W, BAR_H, COL_BG);
    char b[64];
    if (lastToks > 0) snprintf(b, sizeof(b), "%s  %.0f tok/s  heap %uK  T%.1f k%d", MODEL_NAME, lastToks,
                               (unsigned)(ESP.getFreeHeap() / 1024), TEMP, TOPK);
    else snprintf(b, sizeof(b), "%s  heap %uK  T%.1f k%d", MODEL_NAME, (unsigned)(ESP.getFreeHeap() / 1024), TEMP, TOPK);
    tft.setTextSize(1); tft.setTextColor(COL_BAR);
    tft.setCursor(CON_LEFT, 3); tft.print(b);
    tft.drawFastHLine(0, 15, SCR_W, COL_DIM);
}

static inline bool isLetterId(uint8_t id) {
    const char* u = MODEL_VOCAB_UTF8[id];
    unsigned char c = (unsigned char)u[0];
    return (c >= 'a' && c <= 'z') || c >= 0xC3;   // a-z y vocales acentuadas/u/n
}
static inline bool endsSentence(uint8_t id) {
    char c = MODEL_VOCAB_UTF8[id][0];
    return c == '.' || c == '?' || c == '!';
}
static inline bool pauseShort(uint8_t id) {
    char c = MODEL_VOCAB_UTF8[id][0];
    return c == ',' || c == ';' || c == ':';
}

static void putId(uint8_t id, bool prompt) {
    if (curCol >= COLS) newLine();
    bool letter = isLetterId(id);
    uint8_t ch = (capNext && letter) ? MODEL_VOCAB_CP437_UPPER[id] : MODEL_VOCAB_CP437[id];
    if (letter) capNext = false;
    else if (endsSentence(id)) capNext = true;
    lines[curRow][curCol] = ch;
    isPrompt[curRow][curCol] = prompt;
    if (cursorOn) cursorDraw(false);
    drawCell(curRow, curCol);
    curCol++;
}

// Capitaliza nombres propios al inicio de la palabra
static void capitalizeNames(uint8_t* w, int n, bool& forceCap) {
    char s[2 * COLS + 1]; int k = 0;
    for (int i = 0; i < n && isLetterId(w[i]) && k < 2 * COLS - 2; i++) {
        const char* u = MODEL_VOCAB_UTF8[w[i]];
        while (*u) s[k++] = *u++;
    }
    s[k] = 0;
    forceCap = false;
    for (const char* nm : NAMES) if (!strcmp(s, nm)) { forceCap = true; break; }
}

// Emite una palabra (ids) con salto de linea si no cabe y retardo de maquina de escribir.
static void emitWord(uint8_t* w, int n, bool prompt) {
    if (n == 0) return;
    if (curCol + n > COLS && curCol > 0) newLine();
    bool fc; capitalizeNames(w, n, fc);
    if (fc) capNext = true;
    for (int i = 0; i < n; i++) {
        putId(w[i], prompt);
        if (prompt) waitMs(15);
        else {
            uint32_t d = 30 + (esp_random() % 25);
            if (endsSentence(w[i])) d += 220; else if (pauseShort(w[i])) d += 100;
            waitMs(d);
        }
    }
}

static void emitSpace(bool prompt) {
    if (curCol == 0 || curCol >= COLS) return;   // sin espacio al inicio de linea
    putId(1, prompt);
    waitMs(prompt ? 15 : 30);
}

// ==================== Generacion ====================
static char    txt[MAX_CHARS * 2 + 64];
static int     txtLen = 0;
static int     genChars = 0;

static void txtAppend(uint8_t id) {
    const char* u = MODEL_VOCAB_UTF8[id];
    while (*u && txtLen < (int)sizeof(txt) - 1) txt[txtLen++] = *u++;
    txt[txtLen] = 0;
}

// Genera un token (medido) y lo devuelve
static uint8_t genToken() {
    uint32_t t0 = micros();
    int t = tinyia::ti_sample_topk(gru.logits(), MODEL_VOCAB, TEMP, TOPK, rng);
    gru.step((uint8_t)t);
    inferUs += micros() - t0;
    genChars++;
    txtAppend((uint8_t)t);
    return (uint8_t)t;
}

static void generateParagraph() {
    uint32_t seed = esp_random();
    rng.seed(seed);
    gru.reset();
    clearBody();
    txtLen = 0; txt[0] = 0; genChars = 0; inferUs = 0;
    const char* prompt = PROMPTS[esp_random() % (sizeof(PROMPTS) / sizeof(PROMPTS[0]))];
    Serial.printf("[par] seed=%u prompt=\"%s\"\n", (unsigned)seed, prompt);

    // prompt: teclearlo y alimentarlo al modelo
    uint8_t pids[64];
    int np = tinyia::ti_encode_utf8(prompt, MODEL_VOCAB_UTF8, MODEL_VOCAB, pids, 64);
    gru.feed(pids, np);
    uint8_t w[COLS + 1]; int wn = 0;
    for (int i = 0; i < np; i++) {
        if (pids[i] == 1) { emitWord(w, wn, true); wn = 0; emitSpace(true); }
        else if (wn < COLS) w[wn++] = pids[i];
    }
    emitWord(w, wn, true); wn = 0;

    // generacion palabra a palabra (lookahead hasta espacio, salto de linea o COLS letras)
    bool done = false;
    while (!done) {
        wn = 0;
        int delim = -1;
        while (wn < COLS) {
            uint8_t t = genToken();
            if (t == 0 || t == 1) { delim = t; break; }
            w[wn++] = t;
            if (genChars >= MAX_CHARS) { done = true; break; }
        }
        emitWord(w, wn, false);
        if (delim == 1) emitSpace(false);
        else if (delim == 0) {
            if (genChars >= MIN_CHARS) done = true;
            else { newLine(); capNext = true; waitMs(100); }
        }
        if (genChars >= MAX_CHARS) done = true;
        if ((genChars & 63) == 0) drawBar();
    }
    if (cursorOn) cursorDraw(false);

    lastToks = inferUs ? genChars * 1e6f / (float)inferUs : 0;
    Serial.printf("[gen] chars=%d infer_us=%lu tok/s=%.1f heap=%u minheap=%u\n", genChars, (unsigned long)inferUs,
                  lastToks, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
    Serial.println(txt);
    drawBar();
    newLine(); newLine();   // linea en blanco
    waitMs(2500);
}

// ==================== setup / loop ====================
void setup() {
    Serial.begin(115200);
    delay(50);
    tftBegin(TFT_LANDSCAPE);
    tft.cp437(true);
    tft.setTextWrap(false);

    COL_BG         = ST77XX_BLACK;
    COL_TEXT       = tft.color565(230, 230, 210);
    COL_PROMPT_TXT = tft.color565(110, 220, 255);
    COL_DIM        = tft.color565(120, 120, 130);
    COL_TITLE      = tft.color565(120, 220, 255);
    COL_PROMPT     = tft.color565( 60, 230,  90);
    COL_CMD        = tft.color565(220, 220, 255);
    COL_LABEL      = tft.color565(110, 110, 130);
    COL_VAL        = tft.color565(220, 220, 200);
    COL_OK         = tft.color565( 60, 230,  90);
    COL_ERR        = tft.color565(255,  90,  90);
    COL_BAR        = tft.color565(150, 200, 150);
    COL_CURSOR     = tft.color565(255, 220,  60);

    tft.setTextSize(1); tft.setTextColor(COL_TITLE);
    tft.setCursor(CON_LEFT, 4); tft.print("[ esp32 // tiny-ia : quijote ]");
    tft.drawFastHLine(0, 14, SCR_W, COL_DIM);
    conY = 20;
    Serial.println("\n[ esp32 // tiny-ia : quijote ]");

    // ---- model.load() ----
    conPrompt("model.load()");
    bool ok = gru.begin(&MODEL);
    conKV("name", MODEL_NAME);
    conKVf("arch", "gru %dx%d int8", MODEL_LAYERS, MODEL_HIDDEN);
    conKVf("vocab", "%d chars", MODEL_VOCAB);
    conKVf("params", "%d", MODEL_PARAMS);
    conKVf("size", "%d KB flash", (MODEL_BYTES + 1023) / 1024);
    conStatus(ok);

    // ---- mem.info() ----
    conPrompt("mem.info()");
    conKVf("heap", "%u KB free", (unsigned)(ESP.getFreeHeap() / 1024));
    conKVf("minheap", "%u KB", (unsigned)(ESP.getMinFreeHeap() / 1024));
    conKVf("largest", "%u KB", (unsigned)(ESP.getMaxAllocHeap() / 1024));
    conKVf("sketch", "%u / %u KB", (unsigned)(ESP.getSketchSize() / 1024),
           (unsigned)((ESP.getSketchSize() + ESP.getFreeSketchSpace()) / 1024));
    conKVf("cpu", "%u MHz", (unsigned)ESP.getCpuFreqMHz());
    conStatus(true);

    // ---- selftest() ----
    conPrompt("selftest()");
    uint32_t usG = 0, usS = 0;
    uint32_t hg = runGolden(false, &usG);
    uint32_t hs = runGolden(true, &usS);
    bool okG = hg == MODEL_GOLDEN_GREEDY_HASH, okS = hs == MODEL_GOLDEN_SAMPLE_HASH;
    float toks = 2.0f * MODEL_GOLDEN_N * 1e6f / (float)(usG + usS);
    Serial.printf("selftest greedy %s (0x%08x, esperado 0x%08x)\n", okG ? "OK" : "FAIL", (unsigned)hg, (unsigned)MODEL_GOLDEN_GREEDY_HASH);
    Serial.printf("selftest sample %s (0x%08x, esperado 0x%08x)\n", okS ? "OK" : "FAIL", (unsigned)hs, (unsigned)MODEL_GOLDEN_SAMPLE_HASH);
    Serial.printf("selftest tok/s %.1f  heap=%u minheap=%u\n", toks, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
    conKV("greedy", okG ? "OK" : "FAIL", okG ? COL_OK : COL_ERR);
    conKV("sample", okS ? "OK" : "FAIL", okS ? COL_OK : COL_ERR);
    conKVf("speed", "%.1f tok/s", toks);
    conStatus(okG && okS);

    conPrompt("generate()");
    lastToks = toks;
    delay(1200);
    tft.fillScreen(COL_BG);
    drawBar();
}

void loop() {
    generateParagraph();
}
