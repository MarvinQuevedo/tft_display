/*
 * glosario_medico_esp32 — diccionario médico/enfermería sin conexión en la pantalla ST7789.
 *
 * Escribes una palabra y la placa busca la definición en un glosario guardado en su flash
 * (MedlinePlus, Wikcionario y Wikipedia en español, comprimidos con deflate y leídos con el
 * descompresor que trae la ROM del ESP32). No inventa nada: muestra el texto de la fuente.
 *
 * Cómo preguntar:
 *   - Por el puerto serie (115200): escribe la palabra y Enter.  Enter solo = página siguiente,
 *     "?" = término al azar, 1..8 = elegir una sugerencia.   (ia_training/medico/terminal_placa.py)
 *   - Por WiFi (si existe secrets.h con WIFI_SSID/WIFI_PASS): abre http://<IP de la barra>/
 *   - Botón BOOT: corto = página siguiente, largo = término al azar.
 * Si nadie pregunta en 90 s, va mostrando términos al azar (12 s por página).
 *
 * Datos: glosario_datos.h lo genera ia_training/medico/empaquetar.py (no se commitea).
 * Placa: esquema de particiones "Huge APP" (ver ia_training/medico/subir_glosario.sh).
 */
#include <EspTftDisplay.h>
#include <esp_random.h>
#include "miniz.h"
#include "glosario_datos.h"

#if __has_include("secrets.h")
#include "secrets.h"
#include <WiFi.h>
#include <WebServer.h>
#define CON_WIFI 1
#else
#define CON_WIFI 0
#endif

// ==================== Tipos (arriba por los prototipos automáticos de Arduino) ====================
struct Linea { uint16_t off; uint8_t len; uint8_t tipo; };   // tipo 0 = texto, 1 = cabecera de fuente
struct Sug   { uint16_t ent; };

// ==================== Pantalla ====================
static const int16_t SCR_W = 320, SCR_H = 240, MARGEN = 6;
static const int16_t BAR_H = 14;
static const int16_t TIT_Y = 17, TIT_H = 18;
static const int16_t BODY_Y = 40, LINE_H = 11, CHAR_W = 6;
static const int16_t COLS = (SCR_W - 2 * MARGEN) / CHAR_W;          // 51
static const int16_t ROWS = (SCR_H - BODY_Y - 12) / LINE_H;           // 17
static const int16_t FOOT_Y = SCR_H - 11;
static const uint8_t BTN_PIN = 0;

static uint16_t COL_BG, COL_TEXT, COL_DIM, COL_TIT, COL_SRC, COL_BAR, COL_OK, COL_ERR;

static GFXcanvas16 rowCv(COLS * CHAR_W, LINE_H);
static GFXcanvas16 titCv(SCR_W - 2 * MARGEN, TIT_H);
static GFXcanvas16 barCv(SCR_W, BAR_H);

// ==================== Glosario ====================
static tinfl_decompressor dec;                  // ~11 KB, estático (no cabe en la pila del loop)
static uint8_t  blk[GL_MAXRAW + 1];
static int      blkCargado = -1;

static const char* claveEn(int i) { return GL_KEYSTR + GL_KEYOFF[i]; }

static bool cargarBloque(int b) {
    if (b == blkCargado) return true;
    tinfl_init(&dec);
    size_t inLen = GL_BLKOFF[b + 1] - GL_BLKOFF[b], outLen = GL_MAXRAW;
    tinfl_status st = tinfl_decompress(&dec, GL_DATA + GL_BLKOFF[b], &inLen, blk, blk, &outLen,
                                       TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (st != TINFL_STATUS_DONE) { blkCargado = -1; return false; }
    blk[outLen] = 0;
    blkCargado = b;
    return true;
}

// Puntero al título (y al texto, justo después de su \0) de la entrada e. Válido hasta el próximo bloque.
static const char* entradaRaw(int e) {
    if (!cargarBloque(GL_ENTBLK[e])) return nullptr;
    return (const char*)blk + GL_ENTOFF[e];
}

// minúsculas, sin acentos, solo a-z0-9 y un espacio entre palabras (igual que normal() en Python)
static void normalizar(const char* in, char* out, size_t n) {
    size_t o = 0; bool esp = true;
    for (const uint8_t* p = (const uint8_t*)in; *p && o + 1 < n; p++) {
        char c = 0;
        uint8_t b = *p;
        if (b >= 'A' && b <= 'Z') c = b + 32;
        else if ((b >= 'a' && b <= 'z') || (b >= '0' && b <= '9')) c = b;
        else if (b == 0xC3 && p[1]) {
            uint8_t x = *++p | 0x20;   // misma letra en mayúscula o minúscula
            if (x >= 0xA0 && x <= 0xA5) c = 'a'; else if (x == 0xA7) c = 'c';
            else if (x >= 0xA8 && x <= 0xAB) c = 'e'; else if (x >= 0xAC && x <= 0xAF) c = 'i';
            else if (x == 0xB1) c = 'n'; else if (x >= 0xB2 && x <= 0xB6) c = 'o';
            else if (x >= 0xB9 && x <= 0xBC) c = 'u'; else if (x == 0xBD || x == 0xBF) c = 'y';
        } else if (b >= 0x80) {        // otro carácter UTF-8: saltar sus bytes de continuación
            while ((p[1] & 0xC0) == 0x80) p++;
        }
        if (c) { out[o++] = c; esp = false; }
        else if (!esp) { out[o++] = ' '; esp = true; }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

static int lowerBound(const char* q) {
    int lo = 0, hi = GL_NKEYS;
    while (lo < hi) { int m = (lo + hi) / 2; if (strcmp(claveEn(m), q) < 0) lo = m + 1; else hi = m; }
    return lo;
}

static int exacta(const char* q) {
    int i = lowerBound(q);
    return (i < GL_NKEYS && strcmp(claveEn(i), q) == 0) ? GL_KEYENT[i] : -1;
}

static int lev(const char* a, const char* b, int tope) {
    int la = strlen(a), lb = strlen(b);
    if (la > 40 || lb > 40) return tope + 1;
    uint8_t prev[41], cur[41];
    for (int j = 0; j <= lb; j++) prev[j] = j;
    for (int i = 1; i <= la; i++) {
        cur[0] = i; uint8_t mn = cur[0];
        for (int j = 1; j <= lb; j++) {
            uint8_t v = min(prev[j] + 1, cur[j - 1] + 1);
            cur[j] = min<int>(v, prev[j - 1] + (a[i - 1] != b[j - 1]));
            if (cur[j] < mn) mn = cur[j];
        }
        if (mn > tope) return tope + 1;
        memcpy(prev, cur, lb + 1);
    }
    return prev[lb];
}

static const int MAXSUG = 8;
static Sug sug[MAXSUG]; static int nSug = 0;

static void addSug(int i) {
    uint16_t e = GL_KEYENT[i];
    for (int k = 0; k < nSug; k++) if (sug[k].ent == e) return;
    if (nSug < MAXSUG) sug[nSug++].ent = e;
}

// Devuelve la entrada encontrada o -1; en ese caso deja sugerencias en sug[].
static int buscar(const char* texto) {
    char q[48]; normalizar(texto, q, sizeof(q));
    nSug = 0;
    if (!q[0]) return -1;
    char v[52]; size_t n = strlen(q);
    int e;
    if ((e = exacta(q)) >= 0) return e;
    snprintf(v, sizeof(v), "%ss", q);  if ((e = exacta(v)) >= 0) return e;
    snprintf(v, sizeof(v), "%ses", q); if ((e = exacta(v)) >= 0) return e;
    if (n > 3 && q[n - 1] == 's') { strcpy(v, q); v[n - 1] = 0; if ((e = exacta(v)) >= 0) return e;
        if (q[n - 2] == 'e') { v[n - 2] = 0; if ((e = exacta(v)) >= 0) return e; } }
    // 1) empieza por...
    for (int i = lowerBound(q); i < GL_NKEYS && nSug < MAXSUG && strncmp(claveEn(i), q, n) == 0; i++) addSug(i);
    // 2) contiene la palabra
    if (nSug < MAXSUG) {
        char pat[52]; snprintf(pat, sizeof(pat), " %s", q);
        for (int i = 0; i < GL_NKEYS && nSug < MAXSUG; i++) if (strstr(claveEn(i), pat)) addSug(i);
    }
    // 3) parecida (errores de tecleo), las de menor distancia primero
    if (nSug == 0) {
        for (int d = 1; d <= 2 && nSug < MAXSUG; d++)
            for (int i = 0; i < GL_NKEYS && nSug < MAXSUG; i++) {
                int lk = strlen(claveEn(i));
                if (abs(lk - (int)n) <= d && lev(q, claveEn(i), d) == d) addSug(i);
            }
    }
    return -1;
}

// ==================== Entrada en pantalla ====================
static char     curTit[64];
static char     curTxt[4100];
static Linea    lin[420]; static int nLin = 0;
static int      pag = 0, nPag = 1;
static int      curEnt = -1;
static bool     modoSug = false;
static char     ultimaBusqueda[48] = "";

static void partirLineas() {
    nLin = 0;
    const char* t = curTxt;
    int i = 0, L = strlen(t);
    while (i < L && nLin < (int)(sizeof(lin) / sizeof(lin[0]))) {
        int fin = i; while (fin < L && t[fin] != '\n') fin++;
        if (t[i] == 1) {                                  // \x01Fuente
            if (nLin > 0) lin[nLin++] = {(uint16_t)i, 0, 0};
            lin[nLin++] = {(uint16_t)(i + 1), (uint8_t)min(fin - i - 1, 40), 1};
        } else {
            while (i < fin && nLin < (int)(sizeof(lin) / sizeof(lin[0]))) {
                int len = fin - i;
                if (len > COLS) { len = COLS; while (len > 20 && t[i + len] != ' ') len--; if (len <= 20) len = COLS; }
                lin[nLin++] = {(uint16_t)i, (uint8_t)len, 0};
                i += len; while (i < fin && t[i] == ' ') i++;
            }
        }
        i = fin + 1;
    }
    nPag = max(1, (nLin + ROWS - 1) / ROWS);
}

static void dibujarBarra(const char* msg = nullptr) {
    barCv.fillScreen(COL_BG);
    barCv.setTextSize(1); barCv.setCursor(MARGEN, 3);
    barCv.setTextColor(COL_TIT); barCv.print("Glosario m\x82" "dico");
    barCv.setTextColor(COL_DIM);
    char b[64];
    snprintf(b, sizeof(b), " \xFA %d t\xA2rminos", GL_NENT);
    barCv.print(b);
    if (msg) { barCv.setTextColor(COL_OK); barCv.print("  "); barCv.print(msg); }
#if CON_WIFI
    else if (WiFi.status() == WL_CONNECTED) {
        String ip = WiFi.localIP().toString();
        barCv.setTextColor(COL_BAR);
        barCv.setCursor(SCR_W - MARGEN - 6 * ip.length(), 3); barCv.print(ip);
    }
#endif
    barCv.drawFastHLine(0, BAR_H - 1, SCR_W, COL_DIM);
    tft.drawRGBBitmap(0, 0, barCv.getBuffer(), SCR_W, BAR_H);
}

static void dibujarTitulo(const char* t, uint16_t col) {
    titCv.fillScreen(COL_BG);
    int w = SCR_W - 2 * MARGEN;
    bool grande = (int)strlen(t) * 12 <= w;
    titCv.setTextSize(grande ? 2 : 1);
    titCv.setTextColor(col);
    titCv.setCursor(0, grande ? 1 : 5);
    titCv.print(t);
    tft.drawRGBBitmap(MARGEN, TIT_Y, titCv.getBuffer(), w, TIT_H);
    tft.drawFastHLine(MARGEN, TIT_Y + TIT_H + 2, w, COL_DIM);
}

static void dibujarFila(int r, const char* s, int len, uint16_t col) {
    rowCv.fillScreen(COL_BG);
    for (int c = 0; c < len && c < COLS; c++)
        if (s[c] != ' ') rowCv.drawChar(c * CHAR_W, 1, (uint8_t)s[c], col, COL_BG, 1);
    tft.drawRGBBitmap(MARGEN, BODY_Y + r * LINE_H, rowCv.getBuffer(), COLS * CHAR_W, LINE_H);
}

static void dibujarPie(const char* s) {
    tft.fillRect(0, FOOT_Y, SCR_W, SCR_H - FOOT_Y, COL_BG);
    tft.setTextSize(1); tft.setTextColor(COL_DIM);
    tft.setCursor(MARGEN, FOOT_Y + 2); tft.print(s);
}

static void dibujarPagina() {
    for (int r = 0; r < ROWS; r++) {
        int k = pag * ROWS + r;
        if (k >= nLin) { dibujarFila(r, "", 0, COL_TEXT); continue; }
        const Linea& l = lin[k];
        if (l.tipo == 1) {
            char b[COLS + 1];
            int n = snprintf(b, sizeof(b), "\xC4\xC4 %.*s \xC4\xC4", l.len, curTxt + l.off);
            dibujarFila(r, b, n, COL_SRC);
        } else dibujarFila(r, curTxt + l.off, l.len, COL_TEXT);
    }
    char p[64];
    if (nPag > 1) snprintf(p, sizeof(p), "p\xA0g %d/%d  \xFA  BOOT: siguiente  \xFA  mantener: al azar", pag + 1, nPag);
    else snprintf(p, sizeof(p), "BOOT mantenido: t\xA2rmino al azar  \xFA  serie o web: buscar");
    dibujarPie(p);
}

// Imprime CP437 por el puerto serie como UTF-8
static void serialCP437(const char* s, int len = -1) {
    for (int i = 0; (len < 0 ? s[i] != 0 : i < len); i++) {
        uint8_t c = s[i];
        if (c == 1) { Serial.print("── "); continue; }
        if (c < 0x80) { Serial.write(c); continue; }
        uint16_t u = GL_CP437_UNI[c - 0x80];
        if (u < 0x800) { Serial.write(0xC0 | (u >> 6)); Serial.write(0x80 | (u & 0x3F)); }
        else { Serial.write(0xE0 | (u >> 12)); Serial.write(0x80 | ((u >> 6) & 0x3F)); Serial.write(0x80 | (u & 0x3F)); }
    }
}

static void mostrarEntrada(int e) {
    const char* r = entradaRaw(e);
    if (!r) { dibujarTitulo("error al descomprimir", COL_ERR); return; }
    strlcpy(curTit, r, sizeof(curTit));
    strlcpy(curTxt, r + strlen(r) + 1, sizeof(curTxt));
    curEnt = e; modoSug = false; pag = 0;
    partirLineas();
    dibujarTitulo(curTit, COL_TIT);
    dibujarPagina();
    Serial.print("\n[def] "); serialCP437(curTit); Serial.println();
    serialCP437(curTxt); Serial.println("\n[fin]");
}

static void mostrarSugerencias(const char* q) {
    modoSug = true; curEnt = -1;
    char t[64];
    // q viene en UTF-8 y la pantalla usa CP437: en el título va la versión normalizada
    char qn[48]; normalizar(q, qn, sizeof(qn));
    snprintf(t, sizeof(t), "\xA8%s?", qn);
    dibujarTitulo(t, COL_ERR);
    Serial.printf("\n[sug] %d\n", nSug);
    // armar curTxt con la lista, para reutilizar el dibujo por páginas
    size_t o = 0;
    if (nSug == 0) o += snprintf(curTxt + o, sizeof(curTxt) - o, "No est\xA0 en el glosario.\n\nPrueba con otra palabra, en singular o sin abreviar.");
    else o += snprintf(curTxt + o, sizeof(curTxt) - o, "\x01Quiz\xA0s quisiste decir (escribe el n\xA3mero)\n");
    for (int k = 0; k < nSug; k++) {
        const char* r = entradaRaw(sug[k].ent);
        o += snprintf(curTxt + o, sizeof(curTxt) - o, "%d. %s\n", k + 1, r ? r : "?");
        Serial.printf("%d. ", k + 1); serialCP437(r ? r : "?"); Serial.println();
    }
    Serial.println("[fin]");
    pag = 0; partirLineas(); dibujarPagina();
}

static void preguntar(const char* q) {
    strlcpy(ultimaBusqueda, q, sizeof(ultimaBusqueda));
    uint32_t t0 = micros();
    int e = buscar(q);
    Serial.printf("[busca] \"%s\" -> %s en %lu us\n", q, e >= 0 ? "encontrado" : "sugerencias", (unsigned long)(micros() - t0));
    if (e < 0 && nSug == 1) e = sug[0].ent;
    if (e >= 0) mostrarEntrada(e); else mostrarSugerencias(q);
}

static void alAzar() { mostrarEntrada(esp_random() % GL_NENT); }

static void paginaSiguiente() {
    if (nPag > 1) { pag = (pag + 1) % nPag; dibujarPagina(); }
}

// ==================== Web (opcional) ====================
#if CON_WIFI
static WebServer web(80);

static void htmlCP437(String& h, const char* s) {
    for (; *s; s++) {
        uint8_t c = *s;
        if (c == '<') h += "&lt;"; else if (c == '>') h += "&gt;"; else if (c == '&') h += "&amp;";
        else if (c == '\n') h += "<br>";
        else if (c < 0x80) h += (char)c;
        else { uint16_t u = GL_CP437_UNI[c - 0x80]; h += "&#" + String(u) + ";"; }
    }
}

// enlace ?q=<título> con el título pasado a UTF-8 y codificado %XX
static void urlCP437(String& h, const char* s) {
    const char* hex = "0123456789ABCDEF";
    auto byte = [&](uint8_t b) {
        if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9')) h += (char)b;
        else { h += '%'; h += hex[b >> 4]; h += hex[b & 15]; }
    };
    for (; *s; s++) {
        uint8_t c = *s;
        if (c < 0x80) { byte(c); continue; }
        uint16_t u = GL_CP437_UNI[c - 0x80];
        if (u < 0x800) { byte(0xC0 | (u >> 6)); byte(0x80 | (u & 0x3F)); }
        else { byte(0xE0 | (u >> 12)); byte(0x80 | ((u >> 6) & 0x3F)); byte(0x80 | (u & 0x3F)); }
    }
}

static void paginaWeb() {
    String q = web.arg("q");
    String h;
    h.reserve(7000);
    h += F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
           "<title>Glosario m\xC3\xA9" "dico</title><style>body{font-family:system-ui;max-width:42em;margin:1em auto;padding:0 1em;"
           "line-height:1.45}input{font-size:1.1em;padding:.4em;width:70%}h3{color:#b8860b;margin-bottom:.2em}"
           "small{color:#888}</style><h2>Glosario m\xC3\xA9" "dico <small>(ESP32)</small></h2>"
           "<form><input name=q autofocus placeholder='palabra...'> <button>Buscar</button> "
           "<button name=q value='?'>Al azar</button></form>");
    if (q.length()) {
        if (q == "?") alAzar(); else preguntar(q.c_str());
        if (!modoSug) {
            h += "<h1>"; htmlCP437(h, curTit); h += "</h1>";
            const char* t = curTxt;
            for (const char* p = t; *p; ) {
                const char* fin = strchr(p, '\n'); if (!fin) fin = p + strlen(p);
                String linea(p, fin - p);
                if (*p == 1) { h += "<h3>"; htmlCP437(h, linea.c_str() + 1); h += "</h3>"; }
                else { h += "<p>"; htmlCP437(h, linea.c_str()); h += "</p>"; }
                p = *fin ? fin + 1 : fin;
            }
        } else if (nSug == 0) h += "<p>No est&aacute; en el glosario.</p>";
        else {
            h += "<p>&iquest;Quiz&aacute;s quisiste decir?</p><ul>";
            for (int k = 0; k < nSug; k++) {
                const char* r = entradaRaw(sug[k].ent);
                h += "<li><a href='/?q="; urlCP437(h, r ? r : ""); h += "'>";
                htmlCP437(h, r ? r : "?"); h += "</a></li>";
            }
            h += "</ul>";
        }
    }
    h += "<p><small>" GL_FUENTES ". MedlinePlus: dominio p&uacute;blico (NLM). Wikcionario y Wikipedia: CC BY-SA 4.0. "
         "Informaci&oacute;n general, no sustituye la consulta con un profesional de la salud.</small></p>";
    web.send(200, "text/html; charset=utf-8", h);
}
#endif

// ==================== Entrada: serie y botón ====================
static uint32_t ultimoUso = 0, ultimoCambio = 0;

static void leerSerie() {
    static char buf[64]; static int n = 0;
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\r') continue;
        if (c != '\n') { if (n < (int)sizeof(buf) - 1) buf[n++] = c; continue; }
        buf[n] = 0; n = 0;
        ultimoUso = ultimoCambio = millis();
        if (!buf[0]) { paginaSiguiente(); continue; }
        if (!strcmp(buf, "?")) { alAzar(); continue; }
        if (modoSug && buf[1] == 0 && buf[0] >= '1' && buf[0] < '1' + nSug) { mostrarEntrada(sug[buf[0] - '1'].ent); continue; }
        preguntar(buf);
    }
}

static void leerBoton() {
    static bool antes = false; static uint32_t desde = 0;
    bool ahora = digitalRead(BTN_PIN) == LOW;
    uint32_t t = millis();
    if (ahora && !antes) desde = t;
    if (!ahora && antes && t - desde > 30) {
        ultimoUso = ultimoCambio = t;
        if (t - desde > 700) alAzar(); else paginaSiguiente();
    }
    antes = ahora;
}

// ==================== setup / loop ====================
void setup() {
    Serial.begin(115200);
    pinMode(BTN_PIN, INPUT_PULLUP);
    tftBegin(TFT_LANDSCAPE, ST77XX_BLACK);
    COL_BG = ST77XX_BLACK; COL_TEXT = tftRGB(225, 225, 225); COL_DIM = tftRGB(110, 110, 120);
    COL_TIT = tftRGB(120, 210, 255); COL_SRC = tftRGB(255, 190, 70); COL_BAR = tftRGB(140, 200, 140);
    COL_OK = tftRGB(120, 230, 120); COL_ERR = tftRGB(255, 120, 100);
    tft.cp437(true); rowCv.cp437(true); titCv.cp437(true); barCv.cp437(true);
    dibujarBarra();

    // autoprueba: buscar una palabra conocida y medir la descompresión
    uint32_t t0 = micros();
    int e = buscar("fiebre");
    bool ok = e >= 0 && entradaRaw(e) != nullptr;
    Serial.printf("\nglosario: %d entradas, %d claves, %d bloques, %u KB comprimidos; prueba 'fiebre' %s (%lu us), heap %u\n",
                  GL_NENT, GL_NKEYS, GL_NBLK, (unsigned)(GL_BLKOFF[GL_NBLK] / 1024), ok ? "OK" : "FALLO",
                  (unsigned long)(micros() - t0), (unsigned)ESP.getFreeHeap());

#if CON_WIFI
    dibujarBarra("conectando WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) delay(250);
    if (WiFi.status() == WL_CONNECTED) {
        web.on("/", paginaWeb);
        web.begin();
        Serial.printf("web: http://%s/\n", WiFi.localIP().toString().c_str());
    } else Serial.println("web: sin WiFi (sigue por serie y botón)");
    dibujarBarra();
#endif
    if (ok) mostrarEntrada(e); else alAzar();
    ultimoUso = 0; ultimoCambio = millis();
}

void loop() {
    leerSerie();
    leerBoton();
#if CON_WIFI
    web.handleClient();
#endif
    uint32_t t = millis();
    // sin preguntas durante 90 s: modo exposición (12 s por página, luego otro término)
    if (t - ultimoUso > 90000 && t - ultimoCambio > 12000) {
        ultimoCambio = t;
        if (!modoSug && pag + 1 < nPag) paginaSiguiente(); else alAzar();
    }
    delay(2);
}
