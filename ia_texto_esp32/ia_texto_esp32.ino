/*
 * Mini IA de texto en ESP32 + ST7789V (240x320, landscape).
 *
 * GRU char-level (2 capas, int8) entrenada con el Quijote; la inferencia corre
 * entera en el ESP32 (libraries/EspTinyIA). El texto sale en pantalla como una
 * maquina de escribir. Sin WiFi.
 *
 * Arranque: mini-consola (model.load / mem.info / selftest) y luego generacion infinita.
 * El modelo corre en una tarea del nucleo 0 y deja letras en una cola; loop() (nucleo 1)
 * las escribe en pantalla. Asi la pantalla nunca se congela esperando al modelo.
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
static const int16_t TXT_SIZE = 1;                                   // 1 = letra chica, 2 = grande
static const int16_t LINE_GAP = (TXT_SIZE == 1) ? 2 : 0;             // aire entre lineas con letra chica
static const int16_t CHAR_W = 6 * TXT_SIZE, LINE_H = 9 * TXT_SIZE + LINE_GAP;   // 6 x 11
static const int16_t BODY_X = CON_LEFT, BODY_Y = 20;
static const int16_t COLS = (SCR_W - 2 * CON_LEFT) / CHAR_W;         // 51
static const int16_t ROWS = (SCR_H - BODY_Y) / LINE_H;               // 20

static uint8_t lines[ROWS][COLS];   // CP437, 0 = vacio
static bool    isPrompt[ROWS][COLS];
static int16_t curRow = 0, curCol = 0;
static bool    capNext = true;
static bool    cursorOn = false;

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
// Todo el dibujo pasa por canvases en RAM y se envia en un solo bloque:
// nada de fillRect + redibujar (eso era lo que parpadeaba en el scroll).
static GFXcanvas16 cellCv(CHAR_W, LINE_H);          // 1 celda: letra + cursor   (432 B)
static GFXcanvas16 rowCv(COLS * CHAR_W, LINE_H);    // 1 fila completa          (~10.8 KB)
static GFXcanvas16 barCv(SCR_W, BAR_H);             // barra de estado          (~9 KB)

static inline uint16_t cellColor(int r, int c) { return isPrompt[r][c] ? COL_PROMPT_TXT : COL_TEXT; }

static void drawCell(int r, int c, bool cursor) {
    cellCv.fillScreen(COL_BG);
    uint8_t ch = lines[r][c];
    if (ch) cellCv.drawChar(0, 0, ch, cellColor(r, c), COL_BG, TXT_SIZE);
    if (cursor) cellCv.fillRect(0, LINE_H - 3, CHAR_W - 2, 2, COL_CURSOR);
    tft.drawRGBBitmap(BODY_X + c * CHAR_W, BODY_Y + r * LINE_H, cellCv.getBuffer(), CHAR_W, LINE_H);
}

static void drawRow(int r) {
    rowCv.fillScreen(COL_BG);
    for (int c = 0; c < COLS; c++)
        if (lines[r][c]) rowCv.drawChar(c * CHAR_W, 0, lines[r][c], cellColor(r, c), COL_BG, TXT_SIZE);
    tft.drawRGBBitmap(BODY_X, BODY_Y + r * LINE_H, rowCv.getBuffer(), COLS * CHAR_W, LINE_H);
}

static void cursorDraw(bool on) {
    if (curCol >= COLS) { cursorOn = false; return; }
    drawCell(curRow, curCol, on);
    cursorOn = on;
}

static void newLine() {
    if (cursorOn) cursorDraw(false);
    curCol = 0;
    if (curRow < ROWS - 1) { curRow++; return; }
    // scroll: mover el buffer y reenviar cada fila ya armada (sin borrar la pantalla)
    memmove(lines[0], lines[1], sizeof(lines) - sizeof(lines[0]));
    memmove(isPrompt[0], isPrompt[1], sizeof(isPrompt) - sizeof(isPrompt[0]));
    memset(lines[ROWS - 1], 0, COLS); memset(isPrompt[ROWS - 1], 0, COLS);
    for (int r = 0; r < ROWS; r++) drawRow(r);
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
    drawCell(curRow, curCol, false);
    curCol++;
    if (curCol < COLS) cursorDraw(true);   // cursor fijo justo detras de la letra
}

// Capitaliza nombres propios al inicio de la palabra
static bool isName(const uint8_t* w, int n) {
    char s[2 * COLS + 1]; int k = 0;
    for (int i = 0; i < n && isLetterId(w[i]) && k < 2 * COLS - 2; i++) {
        const char* u = MODEL_VOCAB_UTF8[w[i]];
        while (*u) s[k++] = *u++;
    }
    s[k] = 0;
    for (const char* nm : NAMES) if (!strcmp(s, nm)) return true;
    return false;
}

// ==================== Generacion (tarea en el nucleo 0) ====================
// El modelo genera sin parar y deja eventos en una cola; la pantalla (loop, nucleo 1)
// los consume a ritmo de maquina de escribir. Ninguno bloquea al otro.
enum : uint8_t { EV_PROMPT = 1, EV_GEN = 2, EV_PARA_END = 3 };
static const int EVQ_LEN = 256;
static QueueHandle_t evq;

static volatile float    lastToks = 0;   // escritos por la tarea, leidos por la pantalla
static volatile uint32_t paraCount = 0;

static char txt[MAX_CHARS * 2 + 64];
static int  txtLen = 0;

static void txtAppend(uint8_t id) {
    const char* u = MODEL_VOCAB_UTF8[id];
    while (*u && txtLen < (int)sizeof(txt) - 1) txt[txtLen++] = *u++;
    txt[txtLen] = 0;
}

static inline void pushEv(uint8_t type, uint8_t id) {
    uint16_t e = ((uint16_t)type << 8) | id;
    xQueueSend(evq, &e, portMAX_DELAY);   // si la pantalla va atras, la tarea espera aqui
}

static void genTask(void*) {
    for (;;) {
        uint32_t seed = esp_random();
        rng.seed(seed);
        gru.reset();
        txtLen = 0; txt[0] = 0;
        const char* prompt = PROMPTS[esp_random() % (sizeof(PROMPTS) / sizeof(PROMPTS[0]))];
        Serial.printf("[par] seed=%u prompt=\"%s\"\n", (unsigned)seed, prompt);

        uint8_t pids[64];
        int np = tinyia::ti_encode_utf8(prompt, MODEL_VOCAB_UTF8, MODEL_VOCAB, pids, 64);
        gru.feed(pids, np);
        for (int i = 0; i < np; i++) pushEv(EV_PROMPT, pids[i]);

        int genChars = 0;
        uint32_t inferUs = 0;
        for (;;) {
            uint32_t t0 = micros();
            int t = tinyia::ti_sample_topk(gru.logits(), MODEL_VOCAB, TEMP, TOPK, rng);
            gru.step((uint8_t)t);
            inferUs += micros() - t0;
            genChars++;
            txtAppend((uint8_t)t);
            pushEv(EV_GEN, (uint8_t)t);
            vTaskDelay(1);   // deja correr la tarea IDLE del nucleo 0 (watchdog)
            if ((t == 0 && genChars >= MIN_CHARS) || genChars >= MAX_CHARS) break;
        }
        lastToks = inferUs ? genChars * 1e6f / (float)inferUs : 0;
        paraCount++;
        Serial.printf("[gen] chars=%d infer_us=%lu tok/s=%.1f heap=%u minheap=%u\n", genChars,
                      (unsigned long)inferUs, lastToks, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
        Serial.println(txt);
        pushEv(EV_PARA_END, 0);
    }
}

// ==================== Maquina de escribir (loop, nucleo 1) ====================
static uint8_t  wIds[COLS];         // palabra pendiente (ids) y si cada letra es del prompt
static bool     wPrompt[COLS];
static int      wLen = 0, wPos = 0;
static int      wDelim = -1;        // 0 = '\n', 1 = espacio, EV_PARA_END, -1 = ninguno (palabra larga)
static bool     wReady = false, wStarted = false;
static uint32_t nextAt = 0, lastTyped = 0, lastBar = 0;

static void drawBar() {
    barCv.fillScreen(COL_BG);
    barCv.setTextSize(1);
    barCv.setTextColor(COL_TITLE);
    barCv.setCursor(CON_LEFT, 3); barCv.print(MODEL_NAME);
    char b[48];
    float tk = lastToks;
    snprintf(b, sizeof(b), "%.0f tok/s  buf %3u  heap %uK", tk, (unsigned)uxQueueMessagesWaiting(evq),
             (unsigned)(ESP.getFreeHeap() / 1024));
    barCv.setTextColor(COL_BAR);
    barCv.setCursor(SCR_W - CON_LEFT - 6 * (int)strlen(b), 3); barCv.print(b);
    barCv.drawFastHLine(0, BAR_H - 1, SCR_W, COL_DIM);
    tft.drawRGBBitmap(0, 0, barCv.getBuffer(), SCR_W, BAR_H);
}

// Lee de la cola (sin bloquear) hasta tener una palabra completa con su separador.
static bool fillWord() {
    uint16_t e;
    while (!wReady && xQueueReceive(evq, &e, 0) == pdTRUE) {
        uint8_t type = e >> 8, id = e & 0xFF;
        if (type == EV_PARA_END)       { wDelim = EV_PARA_END; wReady = true; }
        else if (id == 0 || id == 1)   { wDelim = id;          wReady = true; }
        else {
            wIds[wLen] = id; wPrompt[wLen] = (type == EV_PROMPT); wLen++;
            if (wLen == COLS) { wDelim = -1; wReady = true; }
        }
    }
    return wReady;
}

static uint32_t charDelay(uint8_t id, bool prompt) {
    if (prompt) return 15;
    uint32_t d = 30 + (esp_random() % 25);
    if (endsSentence(id)) d += 220; else if (pauseShort(id)) d += 100;
    return d;
}

// Avanza un paso de la maquina de escribir. Nunca espera al modelo.
static void typeStep(uint32_t now) {
    if ((int32_t)(now - nextAt) < 0) return;
    if (!fillWord()) return;   // el modelo aun no tiene la palabra completa: seguir parpadeando

    if (!wStarted) {           // antes de la primera letra: decidir salto de linea y mayuscula
        wStarted = true;
        if (wLen > 0 && curCol > 0 && curCol + wLen > COLS) newLine();
        if (wLen > 0 && isName(wIds, wLen)) capNext = true;
    }
    if (wPos < wLen) {
        putId(wIds[wPos], wPrompt[wPos]);
        nextAt = now + charDelay(wIds[wPos], wPrompt[wPos]);
        wPos++;
        lastTyped = now;
        return;
    }
    // palabra terminada: aplicar el separador
    bool prompt = wLen > 0 && wPrompt[wLen - 1];
    if (wDelim == 1) {
        if (curCol > 0 && curCol < COLS) { putId(1, prompt); }
        nextAt = now + (prompt ? 15 : 30);
    } else if (wDelim == 0) {
        newLine(); capNext = true;
        nextAt = now + 100;
    } else if (wDelim == EV_PARA_END) {
        if (curCol > 0) newLine();
        newLine();                 // linea en blanco entre parrafos
        capNext = true;
        drawBar();
        nextAt = now + 2500;
    }
    if (curCol < COLS) cursorDraw(true);
    lastTyped = now;
    wLen = wPos = 0; wDelim = -1; wReady = wStarted = false;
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

    cellCv.cp437(true); rowCv.cp437(true); barCv.cp437(true);
    evq = xQueueCreate(EVQ_LEN, sizeof(uint16_t));
    // modelo en el nucleo 0; loop() (pantalla) corre en el nucleo 1
    xTaskCreatePinnedToCore(genTask, "gen", 8192, nullptr, 1, nullptr, 0);

    delay(1200);
    tft.fillScreen(COL_BG);
    drawBar();
    nextAt = lastTyped = millis();
}

void loop() {
    uint32_t now = millis();
    typeStep(now);

    // cursor: fijo mientras escribe, parpadea si esta en pausa
    uint32_t idle = now - lastTyped;
    bool want = idle < 400 || ((idle / 400) & 1) == 0;
    if (want != cursorOn && curCol < COLS) cursorDraw(want);

    if (now - lastBar >= 1000) { lastBar = now; drawBar(); }
    delay(1);
}
