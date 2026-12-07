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
// Modelo: 0 = GRU 2x160 (mejor texto, ~125 letras/s); 1 = GRU 2x128 (~217 letras/s, algo peor)
#define MODELO_128 0
#if MODELO_128
#include "model_weights_h128.h"
#else
#include "model_weights.h"
#endif

// ---- Parametros de generacion ----
static const float    TEMP        = 0.8f;
static const int      TOPK        = 10;
static const int      MIN_CHARS   = 80;     // generar hasta '\n' con >= MIN_CHARS caracteres
static const int      MAX_CHARS   = 600;
static const size_t   RAM_RESERVE = 40 * 1024;   // RAM que se deja libre al copiar pesos
static const bool     USE_TWO_CORES = true;      // repartir cada matvec entre los 2 nucleos
// Frases de arranque (todo en minusculas: el modelo no conoce mayusculas).
// Por defecto se elige una al azar con semilla nueva; el boton BOOT o el Serial eligen otra.
static const char* const PROMPTS[] = {
    "en un lugar de la mancha", "dijo don quijote", "respondió sancho",
    "señor caballero", "la sin par dulcinea", "en esto llegaron",
    "sancho panza", "rocinante", "el cura y el barbero", "la duquesa",
    "molinos de viento", "dijo el ventero", "oh, señora mía", "vuestra merced",
    "caballero andante", "los encantadores" };
static const int NPROMPTS = sizeof(PROMPTS) / sizeof(PROMPTS[0]);
static const int BTN_PIN = 0;    // boton BOOT de la placa

// Eventos de la tarea del modelo -> pantalla (aqui arriba: Arduino genera prototipos que los usan)
enum : uint8_t { EV_PROMPT = 1, EV_GEN = 2, EV_PARA_END = 3, EV_PARA_START = 4, EV_RESET = 5 };
enum : uint8_t { SRC_RANDOM = 0, SRC_CHOSEN = 1, SRC_CUSTOM = 2 };
struct Ev { uint8_t type, id, src; uint32_t aux; };   // PARA_START: id = frase, aux = semilla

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
static uint8_t kind[ROWS][COLS];   // KIND_TEXT / KIND_PROMPT / KIND_HDR
enum : uint8_t { KIND_TEXT = 0, KIND_PROMPT = 1, KIND_HDR = 2 };
static int16_t curRow = 0, curCol = 0;
static bool    capNext = true;
static bool    cursorOn = false;
static bool    turbo = true;   // por defecto: imprimir directo, al ritmo del modelo (sin efecto)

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

static inline uint16_t cellColor(int r, int c) {
    return kind[r][c] == KIND_PROMPT ? COL_PROMPT_TXT : kind[r][c] == KIND_HDR ? COL_DIM : COL_TEXT;
}

static bool oculto = false;   // modo pagina: el texto generado se arma en RAM y se muestra entero al final

static void drawCell(int r, int c, bool cursor) {
    if (oculto) return;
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
    memmove(kind[0], kind[1], sizeof(kind) - sizeof(kind[0]));
    memset(lines[ROWS - 1], 0, COLS); memset(kind[ROWS - 1], 0, COLS);
    if (!oculto) for (int r = 0; r < ROWS; r++) drawRow(r);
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
    kind[curRow][curCol] = prompt ? KIND_PROMPT : KIND_TEXT;
    drawCell(curRow, curCol, false);
    curCol++;
    if (curCol < COLS && !turbo) cursorDraw(true);   // cursor fijo justo detras de la letra
}

// Escribe un byte CP437 tal cual (para la cabecera de cada parrafo)
static void putRaw(uint8_t ch, uint8_t k) {
    if (curCol >= COLS) newLine();
    lines[curRow][curCol] = ch;
    kind[curRow][curCol] = k;
    drawCell(curRow, curCol, false);
    curCol++;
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
static const int EVQ_LEN = 256;
static QueueHandle_t evq;

// Peticion de cambio (la escribe la pantalla/Serial, la lee la tarea del modelo)
static const int REQ_NONE = -1, REQ_CUSTOM = 100, REQ_RANDOM = 101;
static volatile int reqPrompt = REQ_NONE;   // 0..NPROMPTS-1 = frase elegida
static char customPrompt[64] = "";

static volatile float    lastToks = 0;   // escritos por la tarea, leidos por la pantalla
static volatile uint32_t paraCount = 0;
static volatile uint32_t totTok = 0;     // tokens generados desde el arranque
static volatile uint32_t totInferUs = 0; // tiempo de calculo puro acumulado (sin esperas)
static uint32_t          totTyped = 0;   // letras escritas en pantalla (solo loop)

static char txt[MAX_CHARS * 2 + 64];
static int  txtLen = 0;

static void txtAppend(uint8_t id) {
    const char* u = MODEL_VOCAB_UTF8[id];
    while (*u && txtLen < (int)sizeof(txt) - 1) txt[txtLen++] = *u++;
    txt[txtLen] = 0;
}

// Encola un evento. Si la pantalla va atras, espera; pero devuelve false en cuanto
// llega una peticion de cambio de frase, para cortar el parrafo actual.
static bool pushEv(uint8_t type, uint8_t id, uint8_t src = 0, uint32_t aux = 0) {
    Ev e = { type, id, src, aux };
    while (xQueueSend(evq, &e, pdMS_TO_TICKS(20)) != pdTRUE)
        if (reqPrompt != REQ_NONE) return false;
    return reqPrompt == REQ_NONE;
}

static TaskHandle_t genHandle = nullptr;

// ---- Ayudante en el nucleo 1: calcula la mitad de las filas de cada matvec ----
static TaskHandle_t helperHandle = nullptr;
static volatile tinyia::TiRowsFn hFn = nullptr;
static void* volatile hCtx = nullptr;
static volatile int hR0 = 0, hR1 = 0;
static volatile TaskHandle_t hWaiter = nullptr;
static const int SPLIT_NUM = 50;   // % de filas que hace el que llama (el resto, el ayudante)

static void helperTask(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        hFn(hCtx, hR0, hR1);
        xTaskNotifyGive(hWaiter);
    }
}

static void parallelRows(tinyia::TiRowsFn fn, void* ctx, int rows) {
    int mid = rows * SPLIT_NUM / 100;
    hFn = fn; hCtx = ctx; hR0 = mid; hR1 = rows; hWaiter = xTaskGetCurrentTaskHandle();
    xTaskNotifyGive(helperHandle);
    fn(ctx, 0, mid);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // esperar la otra mitad
}

static void genTask(void*) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // espera a que setup() termine el selftest
    bool aborted = false;
    for (;;) {
        int req = reqPrompt; reqPrompt = REQ_NONE;
        if (aborted) {                 // se pidio otra frase: tirar lo pendiente y avisar a la pantalla
            xQueueReset(evq);
            pushEv(EV_RESET, 0);
            aborted = false;
        }
        int pi; uint8_t src; const char* prompt;
        if (req >= 0 && req < NPROMPTS) { pi = req; src = SRC_CHOSEN; prompt = PROMPTS[pi]; }
        else if (req == REQ_CUSTOM)     { pi = 255; src = SRC_CUSTOM; prompt = customPrompt; }
        else { pi = esp_random() % NPROMPTS; src = SRC_RANDOM; prompt = PROMPTS[pi]; }

        uint32_t seed = esp_random();
        rng.seed(seed);
        gru.reset();
        txtLen = 0; txt[0] = 0;
        Serial.printf("[par] seed=%u prompt=\"%s\" (#%d %s)\n", (unsigned)seed, prompt, pi == 255 ? 0 : pi + 1,
                      src == SRC_RANDOM ? "azar" : src == SRC_CHOSEN ? "elegida" : "propia");
        if (!pushEv(EV_PARA_START, (uint8_t)pi, src, seed)) { aborted = true; continue; }

        uint8_t pids[64];
        int np = tinyia::ti_encode_utf8(prompt, MODEL_VOCAB_UTF8, MODEL_VOCAB, pids, 64);
        gru.feed(pids, np);
        for (int i = 0; i < np && !aborted; i++) if (!pushEv(EV_PROMPT, pids[i])) aborted = true;
        if (aborted) continue;

        int genChars = 0;
        uint32_t inferUs = 0;
        for (;;) {
            uint32_t t0 = micros();
            int t = tinyia::ti_sample_topk(gru.logits(), MODEL_VOCAB, TEMP, TOPK, rng);
            gru.step((uint8_t)t);
            uint32_t dt = micros() - t0;
            inferUs += dt;
            totInferUs += dt;
            totTok++;
            genChars++;
            txtAppend((uint8_t)t);
            if (!pushEv(EV_GEN, (uint8_t)t)) { aborted = true; break; }
            if ((totTok & 7) == 0) vTaskDelay(1);   // cada 8 letras: deja correr la IDLE del nucleo 0 (watchdog)
            if ((t == 0 && genChars >= MIN_CHARS) || genChars >= MAX_CHARS) break;
        }
        if (aborted) { Serial.println("[par] cortado: se eligio otra frase"); continue; }
        lastToks = inferUs ? genChars * 1e6f / (float)inferUs : 0;
        paraCount++;
        Serial.printf("[gen] chars=%d infer_us=%lu tok/s=%.1f heap=%u minheap=%u\n", genChars,
                      (unsigned long)inferUs, lastToks, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
        Serial.println(txt);
        if (!pushEv(EV_PARA_END, 0)) aborted = true;
    }
}

// ==================== Maquina de escribir (loop, nucleo 1) ====================
static uint8_t  wIds[COLS];         // palabra pendiente (ids) y si cada letra es del prompt
static bool     wPrompt[COLS];
static int      wLen = 0, wPos = 0;
static int      wDelim = -1;        // 0 = '\n', 1 = espacio, EV_PARA_END/START/RESET, -1 = ninguno
static Ev       wEv;                // datos del evento PARA_START
static Ev       pendEv; static bool havePend = false;   // evento leido pero aun no aplicado
static char     barMsg[64] = ""; static uint32_t barMsgUntil = 0;
static float    spdInfer = 0, spdGen = 0, spdTyped = 0, spdUtil = 0;   // ultimo segundo
static bool     wReady = false, wStarted = false;
static uint32_t nextAt = 0, lastTyped = 0, lastBar = 0;

// Barra de estado: velocidad del modelo, % del tiempo calculando, velocidad de la pantalla,
// cola (barrita) y RAM libre. En modo TURBO la pantalla escribe al ritmo del modelo.
static void drawBar() {
    barCv.fillScreen(COL_BG);
    barCv.setTextSize(1);
    barCv.setCursor(CON_LEFT, 3);
    if (barMsg[0] && (int32_t)(millis() - barMsgUntil) < 0) {   // aviso temporal (frase elegida, turbo)
        barCv.setTextColor(COL_CURSOR); barCv.print(barMsg);
    } else {
        barCv.setTextColor(turbo ? COL_CURSOR : COL_TITLE);
        barCv.print(turbo ? "IA" : "IA~");
        char b[48];
        snprintf(b, sizeof(b), " %3.0f l/s %3.0f%%", spdInfer, spdUtil);
        barCv.setTextColor(COL_OK); barCv.print(b);
        snprintf(b, sizeof(b), "  pant %3.0f l/s ", spdTyped);
        barCv.setTextColor(COL_BAR); barCv.print(b);
        // cola: barrita llena = el modelo va adelantado; vacia = la pantalla lo esta esperando
        int16_t gx = barCv.getCursorX() + 2, gw = 50, gy = 3, gh = 7;
        unsigned q = uxQueueMessagesWaiting(evq);
        barCv.drawRect(gx, gy, gw, gh, COL_DIM);
        int16_t fw = (int16_t)((gw - 2) * q / EVQ_LEN);
        if (fw > 0) barCv.fillRect(gx + 1, gy + 1, fw, gh - 2, q > EVQ_LEN / 4 ? COL_OK : COL_ERR);
        snprintf(b, sizeof(b), "%uK", (unsigned)(ESP.getFreeHeap() / 1024));
        barCv.setTextColor(COL_DIM);
        barCv.setCursor(SCR_W - CON_LEFT - 6 * (int)strlen(b), 3); barCv.print(b);
    }
    barCv.drawFastHLine(0, BAR_H - 1, SCR_W, COL_DIM);
    tft.drawRGBBitmap(0, 0, barCv.getBuffer(), SCR_W, BAR_H);
}

static bool nextEv(Ev& e) {
    if (havePend) { e = pendEv; havePend = false; return true; }
    return xQueueReceive(evq, &e, 0) == pdTRUE;
}

// Lee de la cola (sin bloquear) hasta tener una palabra completa con su separador.
static bool fillWord() {
    Ev e;
    while (!wReady && nextEv(e)) {
        if (e.type == EV_PARA_START || e.type == EV_RESET) {
            if (wLen > 0) { pendEv = e; havePend = true; wDelim = -1; }   // primero termina la palabra
            else { wDelim = e.type; wEv = e; }
            wReady = true;
        }
        else if (e.type == EV_PARA_END)    { wDelim = EV_PARA_END; wReady = true; }
        else if (e.id == 0 || e.id == 1)   { wDelim = e.id;        wReady = true; }
        else {
            wIds[wLen] = e.id; wPrompt[wLen] = (e.type == EV_PROMPT); wLen++;
            if (wLen == COLS) { wDelim = -1; wReady = true; }
        }
    }
    return wReady;
}

// Modo pagina: cada parrafo en pantalla limpia (frase + resultado), pausa y el siguiente.
static const bool     PAGE_MODE     = true;
static const uint32_t PAGE_PAUSE_MS = 2000;
static uint16_t       parChars      = 0;    // letras generadas en el parrafo actual
static uint32_t       genDesde      = 0;    // cuando empezo a llegar el texto generado

static void mostrarTodo() {   // fin del parrafo: enviar la pagina completa de una vez
    oculto = false;
    for (int r = 0; r < ROWS; r++) drawRow(r);
}

static void clearBody() {
    memset(lines, 0, sizeof(lines)); memset(kind, 0, sizeof(kind));
    curRow = curCol = 0; cursorOn = false;
    tft.fillRect(BODY_X, BODY_Y, COLS * CHAR_W, ROWS * LINE_H, COL_BG);
}

// Linea tenue al empezar cada parrafo:  -- #3/16 · semilla 711175150 · azar --
static void drawParaHeader(const Ev& e) {
    if (PAGE_MODE) clearBody();
    else if (curCol > 0) newLine();
    parChars = 0;
    char b[COLS + 1];
    const char* how = e.src == SRC_RANDOM ? "azar" : e.src == SRC_CHOSEN ? "elegida" : "propia";
    if (e.src == SRC_CUSTOM) snprintf(b, sizeof(b), "%c%c frase propia %c semilla %lu %c%c", 0xC4, 0xC4, 0xFA,
                                      (unsigned long)e.aux, 0xC4, 0xC4);
    else snprintf(b, sizeof(b), "%c%c #%d/%d %c semilla %lu %c %s %c%c", 0xC4, 0xC4, e.id + 1, NPROMPTS, 0xFA,
                  (unsigned long)e.aux, 0xFA, how, 0xC4, 0xC4);
    for (const char* p = b; *p; p++) putRaw((uint8_t)*p, KIND_HDR);
    newLine();
    capNext = true;
}

// Ritmo de la maquina de escribir (ms por letra). El modelo va a ~125 letras/s,
// asi que la pantalla puede ir rapido sin vaciar la cola.
static const uint32_t TYPE_BASE_MS = 14, TYPE_JITTER_MS = 10, TYPE_PROMPT_MS = 10;
static const uint32_t PAUSE_SENTENCE_MS = 150, PAUSE_COMMA_MS = 60, PAUSE_PARAGRAPH_MS = 1800;

static uint32_t charDelay(uint8_t id, bool prompt) {
    if (turbo) return 0;
    if (prompt) return TYPE_PROMPT_MS;
    uint32_t d = TYPE_BASE_MS + (esp_random() % TYPE_JITTER_MS);
    if (endsSentence(id)) d += PAUSE_SENTENCE_MS; else if (pauseShort(id)) d += PAUSE_COMMA_MS;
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
        if (PAGE_MODE && !wPrompt[wPos] && !oculto && parChars == 0) {   // termino la frase: a generar
            int16_t y = BODY_Y + (curRow + (curCol > 0 ? 1 : 0)) * LINE_H;
            tft.setTextSize(TXT_SIZE); tft.setTextColor(COL_DIM, COL_BG);
            tft.setCursor(BODY_X, y + 1); tft.print("generando...");
            oculto = true; genDesde = millis();
        }
        putId(wIds[wPos], wPrompt[wPos]);
        totTyped++;
        if (!wPrompt[wPos]) parChars++;
        nextAt = now + charDelay(wIds[wPos], wPrompt[wPos]);
        wPos++;
        lastTyped = now;
        return;
    }
    // palabra terminada: aplicar el separador
    bool prompt = wLen > 0 && wPrompt[wLen - 1];
    if (wDelim == 1) {
        if (curCol > 0 && curCol < COLS) { putId(1, prompt); }
        nextAt = now + (turbo ? 0 : prompt ? TYPE_PROMPT_MS : TYPE_BASE_MS);
    } else if (wDelim == 0) {
        newLine(); capNext = true;
        nextAt = now + (turbo ? 0 : 100);
    } else if (wDelim == EV_PARA_END) {
        if (curCol > 0) newLine();
        newLine();                 // linea en blanco entre parrafos
        capNext = true;
        if (PAGE_MODE) {           // pie: cuantas letras; luego pausa para leer
            char b[COLS + 1];
            float seg = (millis() - genDesde) / 1000.0f;
            snprintf(b, sizeof(b), "%c%c %u letras en %.1f s %c siguiente en %lus %c%c", 0xC4, 0xC4, parChars, seg,
                     0xFA, (unsigned long)(PAGE_PAUSE_MS / 1000), 0xC4, 0xC4);
            for (const char* p = b; *p; p++) putRaw((uint8_t)*p, KIND_HDR);
            mostrarTodo();
        }
        drawBar();
        nextAt = now + (PAGE_MODE ? PAGE_PAUSE_MS : turbo ? 300 : PAUSE_PARAGRAPH_MS);
    } else if (wDelim == EV_PARA_START) {
        drawParaHeader(wEv);
        nextAt = now + (turbo ? 0 : 250);
    } else if (wDelim == EV_RESET) {
        if (oculto) mostrarTodo();
        if (curCol > 0) newLine();
        newLine();
        capNext = true;
        nextAt = now + 50;
    }
    if (curCol < COLS && !turbo) cursorDraw(true);
    lastTyped = now;
    wLen = wPos = 0; wDelim = -1; wReady = wStarted = false;
}

static void requestPrompt(int req) {
    if (req >= 0 && req < NPROMPTS) snprintf(barMsg, sizeof(barMsg), "> #%d/%d %s", req + 1, NPROMPTS, PROMPTS[req]);
    else if (req == REQ_CUSTOM)     snprintf(barMsg, sizeof(barMsg), "> frase propia");
    else                            snprintf(barMsg, sizeof(barMsg), "> al azar");
    // la barra usa CP437: pasar las tildes/ñ del UTF-8 a sus codigos (ver MODEL_VOCAB_CP437)
    char out[64]; int k = 0;
    for (int i = 0; barMsg[i] && k < 63; i++) {
        unsigned char c = barMsg[i];
        if (c == 0xC3 && barMsg[i + 1]) {
            unsigned char d = barMsg[++i];
            const char* src = "\xa1\xa9\xad\xb3\xba\xbc\xb1";   // á é í ó ú ü ñ (2o byte UTF-8)
            const char* dst = "\xA0\x82\xA1\xA2\xA3\x81\xA4";
            const char* f = strchr(src, d);
            out[k++] = f ? dst[f - src] : '?';
        } else out[k++] = c;
    }
    out[k] = 0; strcpy(barMsg, out);
    barMsgUntil = millis() + 2500;
    Serial.printf("[cmd] %s\n", req == REQ_CUSTOM ? customPrompt : req == REQ_RANDOM ? "azar" : PROMPTS[req]);
    reqPrompt = req;
    drawBar();
}

static void toggleTurbo() {
    turbo = !turbo;
    snprintf(barMsg, sizeof(barMsg), turbo ? "> directo: al ritmo del modelo" : "> efecto maquina de escribir");
    barMsgUntil = millis() + 2000;
    Serial.printf("[cmd] turbo %s\n", turbo ? "on" : "off");
    drawBar();
}

// Boton BOOT: pulsacion corta = siguiente frase de la lista; larga (>0.7 s) = efecto maquina de escribir on/off
static void pollButton(uint32_t now) {
    static bool down = false; static uint32_t t0 = 0; static int lastChosen = -1;
    bool pressed = digitalRead(BTN_PIN) == LOW;
    if (pressed && !down) { down = true; t0 = now; }
    else if (!pressed && down) {
        down = false;
        uint32_t d = now - t0;
        if (d < 40) return;   // rebote
        if (d < 700) { lastChosen = (lastChosen + 1) % NPROMPTS; requestPrompt(lastChosen); }
        else toggleTurbo();
    }
}

// Serial: "3" = frase 3, "r" = azar, "p texto" = frase propia, "t" = turbo, "l" = listar
static void pollSerial() {
    static char buf[72]; static int n = 0;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n' && c != '\r') { if (n < (int)sizeof(buf) - 1) buf[n++] = c; continue; }
        buf[n] = 0; n = 0;
        if (!buf[0]) continue;
        if (buf[0] == 'l') { for (int i = 0; i < NPROMPTS; i++) Serial.printf("  %2d: %s\n", i + 1, PROMPTS[i]); }
        else if (buf[0] == 'r') requestPrompt(REQ_RANDOM);
        else if (buf[0] == 't') toggleTurbo();
        else if (buf[0] == 'p' && buf[1] == ' ' && buf[2]) {
            for (int i = 2, k = 0; ; i++, k++) {   // a minusculas (solo ASCII; tildes ya van en minuscula)
                char ch = buf[i]; customPrompt[k] = (ch >= 'A' && ch <= 'Z') ? ch + 32 : ch;
                if (!ch || k >= (int)sizeof(customPrompt) - 1) { customPrompt[k] = 0; break; }
            }
            requestPrompt(REQ_CUSTOM);
        } else {
            int v = atoi(buf);
            if (v >= 1 && v <= NPROMPTS) requestPrompt(v - 1);
            else Serial.println("[cmd] usa: numero 1..16, r (azar), p <texto>, t (turbo), l (listar)");
        }
    }
}

// Linea [spd] por Serial cada segundo (la lee ia_training/speed_monitor.py)
static void reportSpeed(uint32_t now) {
    static uint32_t pNow = 0, pTok = 0, pUs = 0, pTyped = 0;
    uint32_t tok = totTok, us = totInferUs, typed = totTyped;
    if (pNow) {
        float dt = (now - pNow) / 1000.0f;
        uint32_t dTok = tok - pTok, dUs = us - pUs;
        if (dUs) spdInfer = dTok * 1e6f / dUs;
        spdGen = dTok / dt;
        spdTyped = (typed - pTyped) / dt;
        spdUtil = dUs / (dt * 1e4f);   // % del tiempo que el modelo estuvo calculando
        if (spdUtil > 100) spdUtil = 100;
        Serial.printf("[spd] up=%lus infer=%.1f gen=%.1f typed=%.1f buf=%u heap=%u tot=%lu util=%.0f turbo=%d\n",
                      (unsigned long)(now / 1000), dUs ? dTok * 1e6f / dUs : 0.0f, spdGen,
                      spdTyped, (unsigned)uxQueueMessagesWaiting(evq),
                      (unsigned)ESP.getFreeHeap(), (unsigned long)tok, spdUtil, turbo ? 1 : 0);
    }
    pNow = now; pTok = tok; pUs = us; pTyped = typed;
}

// ==================== setup / loop ====================
void setup() {
    Serial.begin(115200);
    pinMode(BTN_PIN, INPUT_PULLUP);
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

    // Cola y tarea del modelo (nucleo 0) se crean ANTES de copiar pesos a RAM, para que
    // su pila tenga sitio; la tarea queda dormida hasta el final de setup().
    evq = xQueueCreate(EVQ_LEN, sizeof(uint16_t));
    if (xTaskCreatePinnedToCore(genTask, "gen", 8192, nullptr, 1, &genHandle, 0) != pdPASS)
        Serial.println("ERROR: no se pudo crear la tarea gen");
    if (USE_TWO_CORES) {
        if (xTaskCreatePinnedToCore(helperTask, "mvhelp", 4096, nullptr, 2, &helperHandle, 1) == pdPASS)
            gru.setParallel(parallelRows);
        else Serial.println("ERROR: no se pudo crear la tarea mvhelp");
    }

    // ---- model.load() ----
    conPrompt("model.load()");
    bool ok = gru.begin(&MODEL);
    conKV("name", MODEL_NAME);
    conKVf("arch", "gru %dx%d int8", MODEL_LAYERS, MODEL_HIDDEN);
    conKVf("vocab", "%d chars", MODEL_VOCAB);
    conKVf("params", "%d", MODEL_PARAMS);
    conKVf("size", "%d KB flash", (MODEL_BYTES + 1023) / 1024);
    // Pesos mas leidos -> RAM (dejando RAM_RESERVE libre para la pantalla y la cola)
    size_t freeNow = ESP.getFreeHeap();
    size_t budget = freeNow > RAM_RESERVE ? freeNow - RAM_RESERVE : 0;
    size_t cached = ok ? gru.cacheWeights(budget) : 0;
    conKVf("ram", "%u KB de pesos en RAM", (unsigned)(cached / 1024));
    Serial.printf("cache pesos: %u bytes en RAM (presupuesto %u)\n", (unsigned)cached, (unsigned)budget);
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

    delay(1200);
    tft.fillScreen(COL_BG);
    drawBar();
    nextAt = lastTyped = millis();
    xTaskNotifyGive(genHandle);   // arrancar la generacion
}

void loop() {
    uint32_t now = millis();
    pollButton(now);
    pollSerial();
    if (turbo) { uint32_t t0 = micros(); do typeStep(millis()); while (micros() - t0 < 2000); }
    else typeStep(now);

    // cursor solo en modo maquina de escribir (fijo mientras escribe, parpadea en pausa)
    if (!turbo || cursorOn) {
        uint32_t idle = now - lastTyped;
        bool want = !turbo && (idle < 400 || ((idle / 400) & 1) == 0);
        if (want != cursorOn && curCol < COLS) cursorDraw(want);
    }

    if (now - lastBar >= 1000) { lastBar = now; reportSpeed(now); drawBar(); }
    delay(1);
}
