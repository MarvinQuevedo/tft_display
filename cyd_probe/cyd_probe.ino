// cyd_probe: prueba y calibra la CYD 2.4" (ESP32-2432S024R) con EspTftDisplay (TFT_eSPI).
//
// Vistas (BOOT pasa a la siguiente):
//   COLORES   bandas, borde y flecha para comprobar orientación; toca para dibujar
//   PATRON    degradados R/G/B/gris y tablero: comprueba colores e inversión
//   SENSORES  luz (LDR) con gráfica, temperatura del chip, WiFi, IO35, memoria, táctil
//
// Comandos por Serial a 115200 (cada respuesta termina en "OK"):
//   ayuda | info | sensores | wifi | tactil [s]
//   vista colores|patron|sensores | rot 0-3
//   invert 0|1          invierte colores y lo guarda en la placa
//   calibrar            calibración del táctil: tocar el centro de 5 cruces (se guarda)
//   reset ajustes       vuelve a la calibración de fábrica
//   led r g b (0/1)     beep hz ms
//   barrido [bgr] | fin | madctl XX   prueba cruda del registro de orientación (0x36)
//
// Compilar y subir: ./placa.sh cyd024 cyd_probe --upload
// Por terminal:     uvx --from pyserial python -I serial_tools/placa_cmd.py sensores
#include <EspTftDisplay.h>
#include <WiFi.h>

#ifndef TFT_BOARD_CYD024
#error "cyd_probe es para la CYD: compila con ./placa.sh cyd024 cyd_probe"
#endif

#define IO35 35   // entrada libre del conector P3 (solo entrada, ADC)

enum Vista { V_COLORES, V_PATRON, V_SENSORES, V_N };
static Vista vista = V_COLORES;
static uint8_t rotacion = TFT_LANDSCAPE;       // horizontal, USB a la derecha

// ───────────── utilidades ─────────────
static void led(bool r, bool g, bool b) {      // activo en bajo
    digitalWrite(CYD_LED_R, !r);
    digitalWrite(CYD_LED_G, !g);
    digitalWrite(CYD_LED_B, !b);
}

static void pitido(uint16_t hz, uint16_t ms) {
    ledcAttach(CYD_SPEAKER, hz, 8);
    ledcWriteTone(CYD_SPEAKER, hz);
    delay(ms);
    ledcWriteTone(CYD_SPEAKER, 0);
    ledcDetach(CYD_SPEAKER);
}

static int leerLDR() {                         // promedio de 16 lecturas
    uint32_t s = 0;
    for (int i = 0; i < 16; i++) s += analogRead(CYD_LDR);
    return s / 16;
}

// 0..100 %: el LDR de la CYD da ~0 con mucha luz y sube en la oscuridad
static int luzPct(int ldr) { return constrain(100 - ldr * 100 / 1500, 0, 100); }

static void titulo(const char *t) {
    tft.fillScreen(ST77XX_BLACK);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    tft.setCursor(6, 6);
    tft.print(t);
    tft.setTextSize(1);
    tft.setTextColor(tftRGB(120, 120, 140), ST77XX_BLACK);
    tft.setCursor(tft.width() - 66, 10);
    tft.printf("rot %d BOOT>", rotacion);
}

// ───────────── vistas ─────────────
static void dibujarColores() {
    titulo("COLORES");
    int w = tft.width(), h = tft.height();
    tft.drawRect(0, 0, w, h, ST77XX_WHITE);     // borde completo = área bien
    const uint16_t c[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_WHITE, ST77XX_YELLOW};
    const char *n[]    = {"ROJO", "VERDE", "AZUL", "BLANCO", "AMAR"};
    int bw = (w - 16) / 5;
    for (int i = 0; i < 5; i++) {
        tft.fillRect(8 + i * bw, 32, bw - 3, 26, c[i]);
        tft.setTextColor(ST77XX_BLACK, c[i]);
        tft.setCursor(11 + i * bw, 41);
        tft.print(n[i]);
    }
    // Flecha en la esquina de ARRIBA-IZQUIERDA
    tft.fillTriangle(3, 64, 23, 64, 3, 84, ST77XX_CYAN);
    tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
    tft.setCursor(28, 70);
    tft.print("<- esquina arriba-izquierda");
    tft.setTextColor(tftRGB(160, 160, 180), ST77XX_BLACK);
    tft.setCursor(8, 92);
    tft.print("Toca para dibujar.");
    // Cruces de referencia: al tocar su centro, el punto debe caer encima
    const int m = 20;
    int px[] = {m, w - m, m, w - m, w / 2}, py[] = {120, 120, h - m, h - m, (120 + h - m) / 2};
    for (int i = 0; i < 5; i++) {
        tft.drawFastHLine(px[i] - 8, py[i], 17, ST77XX_MAGENTA);
        tft.drawFastVLine(px[i], py[i] - 8, 17, ST77XX_MAGENTA);
    }
}

static void dibujarPatron() {
    titulo("PATRON");
    int w = tft.width(), h = tft.height();
    int y = 30, alto = (h - 30 - 40) / 4;
    const char *n[] = {"R", "G", "B", "gris"};
    for (int f = 0; f < 4; f++) {
        for (int x = 0; x < w; x++) {
            uint8_t v = x * 255 / (w - 1);
            uint16_t c = f == 0 ? tftRGB(v, 0, 0) : f == 1 ? tftRGB(0, v, 0)
                       : f == 2 ? tftRGB(0, 0, v) : tftRGB(v, v, v);
            tft.drawFastVLine(x, y + f * alto, alto - 2, c);
        }
        tft.setTextColor(ST77XX_WHITE);
        tft.setCursor(3, y + f * alto + 2);
        tft.print(n[f]);
    }
    // Tablero fino: si se ve gris parejo, el panel no tiene problemas de timing
    for (int yy = h - 38; yy < h - 2; yy += 2)
        for (int xx = 0; xx < w; xx += 2)
            tft.drawPixel(xx + ((yy / 2) & 1), yy, ST77XX_WHITE);
    tft.setTextColor(tftRGB(200, 200, 120), ST77XX_BLACK);
    tft.setCursor(4, h - 50);
    tft.print("Degradados suaves, negro a la izquierda");
}

static int histLuz[200];
static int nHist = 0;
static int16_t wifiRedes = -1, wifiMejor = 0;
static String wifiMejorNombre;

static void dibujarSensoresFijo() {
    titulo("SENSORES");
    tft.drawRect(4, 186, tft.width() - 8, 64, tftRGB(80, 80, 100));
    tft.setTextColor(tftRGB(120, 120, 140), ST77XX_BLACK);
    tft.setCursor(8, 176);
    tft.print("Luz (ultimos ~3 min)");
}

static void fila(int y, uint16_t color, const char *fmt, ...) {
    char buf[48];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    tft.setTextSize(1);
    tft.setTextColor(color, ST77XX_BLACK);
    tft.setCursor(8, y);
    tft.printf("%-38s", buf);
}

static void actualizarSensores() {
    int ldr = leerLDR();
    histLuz[nHist % 200] = luzPct(ldr);
    nHist++;
    uint16_t tx = 0, ty = 0;
    bool toque = tftTouch(tx, ty);

    tft.setTextSize(2);
    tft.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft.setCursor(8, 32);
    tft.printf("Luz %3d%%  ", luzPct(ldr));
    tft.setTextColor(ST77XX_ORANGE, ST77XX_BLACK);
    tft.setCursor(8, 54);
    tft.printf("Chip %4.1f C ", temperatureRead());
    fila(80, ST77XX_WHITE, "LDR crudo %d (%d mV)", ldr, analogReadMilliVolts(CYD_LDR));
    fila(92, ST77XX_WHITE, "IO35 (P3) %d mV", analogReadMilliVolts(IO35));
    if (wifiRedes < 0) fila(104, ST77XX_CYAN, "WiFi: buscando redes...");
    else fila(104, ST77XX_CYAN, "WiFi: %d redes, mejor %d dBm", wifiRedes, wifiMejor);
    fila(116, ST77XX_CYAN, "  %s", wifiMejorNombre.c_str());
    fila(128, ST77XX_GREEN, "Memoria libre %u KB", ESP.getFreeHeap() / 1024);
    fila(140, ST77XX_GREEN, "Encendida %lu s", millis() / 1000);
    if (toque) fila(152, ST77XX_MAGENTA, "Tactil x=%u y=%u", tx, ty);
    else fila(152, ST77XX_MAGENTA, "Tactil: sin tocar   BOOT=%d", digitalRead(CYD_BOOT_BTN) == LOW);

    // Gráfica de luz
    int gx = 5, gy = 187, gw = tft.width() - 10, gh = 62;
    tft.fillRect(gx, gy, gw, gh, ST77XX_BLACK);
    int n = min(nHist, 200), ini = nHist - n;
    for (int i = 1; i < n; i++) {
        int x0 = gx + (i - 1) * gw / 200, x1 = gx + i * gw / 200;
        int y0 = gy + gh - 1 - histLuz[(ini + i - 1) % 200] * (gh - 2) / 100;
        int y1 = gy + gh - 1 - histLuz[(ini + i) % 200] * (gh - 2) / 100;
        tft.drawLine(x0, y0, x1, y1, ST77XX_YELLOW);
    }
}

static void mostrarVista() {
    tft.setRotation(rotacion);
    if (vista == V_COLORES) dibujarColores();
    else if (vista == V_PATRON) dibujarPatron();
    else dibujarSensoresFijo();
    Serial.printf("[vista] %s rot=%d %dx%d\n",
                  vista == V_COLORES ? "colores" : vista == V_PATRON ? "patron" : "sensores",
                  rotacion, tft.width(), tft.height());
}

// ───────────── WiFi (escaneo en segundo plano) ─────────────
static uint32_t tWifi = 0;

static void wifiTick() {
    int r = WiFi.scanComplete();
    if (r == WIFI_SCAN_RUNNING) return;
    if (r >= 0) {
        wifiRedes = r;
        wifiMejor = -200;
        for (int i = 0; i < r; i++)
            if (WiFi.RSSI(i) > wifiMejor) { wifiMejor = WiFi.RSSI(i); wifiMejorNombre = WiFi.SSID(i); }
        if (r == 0) wifiMejorNombre = "(ninguna)";
        tWifi = millis();
        WiFi.scanDelete();
    }
    if (millis() - tWifi > 30000 || tWifi == 0) {
        tWifi = millis();
        WiFi.scanNetworks(true);
    }
}

// ───────────── calibración del táctil ─────────────
// 5 cruces (4 esquinas + centro), una a la vez. Por cada una se promedian las lecturas
// crudas mientras se toca; luego se ajusta una recta por eje (mínimos cuadrados) y se
// convierte al formato de TFT_eSPI::setTouch. Más tolerante que calibrateTouch().
static bool esperarToque(uint32_t timeoutMs) {
    uint32_t t0 = millis();
    while (tft.getTouchRawZ() < 600) {
        if (millis() - t0 > timeoutMs) return false;
        delay(10);
    }
    return true;
}

static bool leerPunto(int sx, int sy, float &rx, float &ry) {
    tft.fillScreen(ST77XX_BLACK);
    tft.drawCircle(sx, sy, 10, ST77XX_MAGENTA);
    tft.drawFastHLine(sx - 16, sy, 33, ST77XX_WHITE);
    tft.drawFastVLine(sx, sy - 16, 33, ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    tft.setCursor(tft.width() / 2 - 70, tft.height() / 2 - 4);
    tft.print("Toca el CENTRO de la cruz");
    if (!esperarToque(60000)) return false;
    delay(60);                                     // que se asiente la presión
    uint32_t sumx = 0, sumy = 0; int n = 0;
    while (tft.getTouchRawZ() > 400) {             // promedia mientras se mantiene el dedo
        uint16_t x, y;
        tft.getTouchRaw(&x, &y);
        if (tft.getTouchRawZ() > 400 && n < 2000) { sumx += x; sumy += y; n++; }
        delay(5);
    }
    if (n < 5) return leerPunto(sx, sy, rx, ry);   // toque demasiado corto: repetir
    rx = (float)sumx / n; ry = (float)sumy / n;
    pitido(1000, 40);
    delay(250);
    return true;
}

// Ajuste r = m*s + c
static void recta(const float *s, const float *r, int n, float &m, float &c) {
    float ms = 0, mr = 0;
    for (int i = 0; i < n; i++) { ms += s[i]; mr += r[i]; }
    ms /= n; mr /= n;
    float sxy = 0, sxx = 0;
    for (int i = 0; i < n; i++) { sxy += (s[i] - ms) * (r[i] - mr); sxx += (s[i] - ms) * (s[i] - ms); }
    m = sxy / sxx; c = mr - m * ms;
}

static void calibrar() {
    tft.setRotation(rotacion);
    const int W = tft.width(), H = tft.height(), M = 24;
    const int px[5] = {M, W - 1 - M, W - 1 - M, M, W / 2};
    const int py[5] = {M, M, H - 1 - M, H - 1 - M, H / 2};
    float sx[5], sy[5], rx[5], ry[5];
    Serial.println("[calibrar] toca el centro de cada cruz (5); 60 s por cruz");
    for (int i = 0; i < 5; i++) {
        sx[i] = px[i]; sy[i] = py[i];
        if (!leerPunto(px[i], py[i], rx[i], ry[i])) {
            Serial.println("[calibrar] cancelado: nadie tocó la pantalla");
            mostrarVista();
            return;
        }
        Serial.printf("  cruz %d (%d,%d) -> crudo (%.0f, %.0f)\n", i + 1, px[i], py[i], rx[i], ry[i]);
    }
    // ¿Qué eje crudo sigue a la x de la pantalla? El que más cambia entre izquierda y derecha.
    float dxr = fabsf((rx[1] + rx[2]) - (rx[0] + rx[3]));
    float dyr = fabsf((ry[1] + ry[2]) - (ry[0] + ry[3]));
    bool intercambia = dyr > dxr;
    const float *rX = intercambia ? ry : rx;       // crudo para la x de pantalla
    const float *rY = intercambia ? rx : ry;
    float mx, cx, my, cy;
    recta(sx, rX, 5, mx, cx);
    recta(sy, rY, 5, my, cy);
    // Formato TFT_eSPI: x = (r - x0) * W / x1 (o W - eso si se invierte)
    uint16_t cal[5];
    uint16_t flags = intercambia ? 1 : 0;
    float x1 = fabsf(mx) * W, y1 = fabsf(my) * H;
    float x0 = mx > 0 ? cx : cx - x1;
    float y0 = my > 0 ? cy : cy - y1;
    if (mx < 0) flags |= 2;
    if (my < 0) flags |= 4;
    cal[0] = (uint16_t)lroundf(x0); cal[1] = (uint16_t)lroundf(x1);
    cal[2] = (uint16_t)lroundf(y0); cal[3] = (uint16_t)lroundf(y1); cal[4] = flags;
    // Error de cada cruz con la calibración nueva
    float peor = 0;
    for (int i = 0; i < 5; i++) {
        float ex = (rX[i] - cx) / mx - sx[i], ey = (rY[i] - cy) / my - sy[i];
        float e = sqrtf(ex * ex + ey * ey);
        if (e > peor) peor = e;
        Serial.printf("  cruz %d: error %.1f px (%+.1f, %+.1f)\n", i + 1, e, ex, ey);
    }
    tftSaveTouchCal(cal);
    Serial.printf("[calibrar] rot %d: {%u, %u, %u, %u, %u}, peor error %.1f px (guardada)\n",
                  rotacion, cal[0], cal[1], cal[2], cal[3], cal[4], peor);
    pitido(1320, 120);
    vista = V_COLORES;
    mostrarVista();
}

// ───────────── barrido del registro MADCTL (0x36) ─────────────
// Escribe valores crudos para encontrar la orientación que de verdad acepta el panel.
static int barridoPaso = -1;          // -1 = apagado
static uint32_t barridoT = 0;
static bool barridoRGB = true;        // true: bit BGR apagado

static void probarMadctl(uint8_t m) {
    tft.setRotation((m & 0x20) ? 1 : 0);          // ancho/alto (panel nativo 320x240: MV = vertical)
    tft.writecommand(0x36);
    tft.writedata(m);
    tft.startWrite();                              // borra 320x320 sin importar la orientación
    tft.setWindow(0, 0, 319, 319);
    tft.pushBlock(tftRGB(25, 25, 35), 320UL * 320UL);
    tft.endWrite();
    int w = tft.width(), h = tft.height();
    tft.drawRect(0, 0, w, h, ST77XX_WHITE);
    tft.drawRect(2, 2, w - 4, h - 4, ST77XX_WHITE);
    tft.fillRect(6, 6, 64, 30, ST77XX_RED);
    tft.setTextColor(ST77XX_WHITE, ST77XX_RED);
    tft.setTextSize(2);
    tft.setCursor(14, 14);
    tft.print("ROJO");
    tft.fillRect(w - 70, h - 36, 64, 30, ST77XX_BLUE);
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLUE);
    tft.setCursor(w - 62, h - 28);
    tft.print("AZUL");
    tft.setTextColor(ST77XX_YELLOW, tftRGB(25, 25, 35));
    tft.setTextSize(4);
    tft.setCursor(20, h / 2 - 34);
    tft.printf("0x%02X", m);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE, tftRGB(25, 25, 35));
    tft.setCursor(20, h / 2 + 10);
    tft.printf("%dx%d ARRIBA", w, h);
    Serial.printf("[madctl] 0x%02X (%dx%d)\n", m, w, h);
}

static void barridoTick() {
    if (barridoPaso < 0 || millis() - barridoT < 4000) return;
    barridoT = millis();
    static const uint8_t ORDEN[8] = {0x00, 0x40, 0x80, 0xC0, 0x20, 0x60, 0xA0, 0xE0};
    probarMadctl(ORDEN[barridoPaso % 8] | (barridoRGB ? 0x00 : 0x08));
    barridoPaso++;
}

// ───────────── informes por Serial ─────────────
static void info() {
    const uint16_t *c = tftTouchCal();
    Serial.printf("placa: %s\n", TFT_BOARD_NAME);
    Serial.printf("chip: %s rev %d, %d nucleos, %lu MHz, flash %lu MB\n", ESP.getChipModel(),
                  ESP.getChipRevision(), ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz(),
                  (unsigned long)(ESP.getFlashChipSize() >> 20));
    Serial.printf("pantalla: rot=%d %dx%d\n", rotacion, tft.width(), tft.height());
    Serial.printf("calibracion tactil: {%u, %u, %u, %u, %u}\n", c[0], c[1], c[2], c[3], c[4]);
}

static void sensores() {
    int ldr = leerLDR();
    Serial.printf("luz: %d%%  (LDR crudo %d, %d mV; mas bajo = mas luz)\n", luzPct(ldr), ldr,
                  analogReadMilliVolts(CYD_LDR));
    Serial.printf("temperatura chip: %.1f C  (sensor interno, poco preciso)\n", temperatureRead());
    Serial.printf("IO35 (P3, libre): %d mV\n", analogReadMilliVolts(IO35));
    Serial.printf("boton BOOT: %s\n", digitalRead(CYD_BOOT_BTN) == LOW ? "presionado" : "suelto");
    uint16_t x, y;
    if (tftTouch(x, y)) Serial.printf("tactil: tocando en x=%u y=%u\n", x, y);
    else Serial.printf("tactil: sin tocar (presion %u)\n", tft.getTouchRawZ());
    Serial.printf("memoria libre: %u KB (minimo %u KB)\n", ESP.getFreeHeap() / 1024,
                  ESP.getMinFreeHeap() / 1024);
    Serial.printf("encendida: %lu s\n", millis() / 1000);
}

static void wifiLista() {
    WiFi.scanDelete();
    int n = WiFi.scanNetworks(false);
    Serial.printf("wifi: %d redes\n", n);
    for (int i = 0; i < n && i < 15; i++)
        Serial.printf("  %4d dBm  canal %2d  %s  %s\n", WiFi.RSSI(i), WiFi.channel(i),
                      WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "abierta" : "segura ",
                      WiFi.SSID(i).c_str());
    WiFi.scanDelete();
    tWifi = 0;
}

static void tactilStream(int segundos) {
    Serial.printf("tactil: leyendo %d s...\n", segundos);
    uint32_t fin = millis() + segundos * 1000UL, ult = 0;
    int n = 0;
    while (millis() < fin) {
        uint16_t x, y, rx, ry;
        if (tftTouch(x, y) && millis() - ult > 100) {
            ult = millis();
            tft.getTouchRaw(&rx, &ry);
            Serial.printf("  x=%u y=%u  (crudo %u,%u z=%u)\n", x, y, rx, ry, tft.getTouchRawZ());
            n++;
        }
        delay(5);
    }
    Serial.printf("tactil: %d lecturas\n", n);
}

static void comandoSerial() {
    static String cmd;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n' && c != '\r') { if (cmd.length() < 60) cmd += c; continue; }
        cmd.trim();
        if (!cmd.length()) continue;
        Serial.printf("> %s\n", cmd.c_str());
        int a = 0, b = 0, d = 0;
        if (cmd == "ayuda") {
            Serial.println("ayuda | info | sensores | wifi | tactil [s] | vista colores|patron|sensores");
            Serial.println("rot 0-3 | invert 0|1 | calibrar | reset ajustes | led r g b | beep hz ms");
            Serial.println("barrido [bgr] | fin | madctl XX   (prueba cruda del registro de orientacion)");
        } else if (cmd == "info") info();
        else if (cmd == "sensores") sensores();
        else if (cmd == "wifi") wifiLista();
        else if (cmd.startsWith("tactil")) tactilStream(sscanf(cmd.c_str(), "tactil %d", &a) == 1 ? a : 10);
        else if (cmd == "vista colores") { vista = V_COLORES; mostrarVista(); }
        else if (cmd == "vista patron") { vista = V_PATRON; mostrarVista(); }
        else if (cmd == "vista sensores") { vista = V_SENSORES; mostrarVista(); }
        else if (sscanf(cmd.c_str(), "rot %d", &a) == 1) { rotacion = a & 3; mostrarVista(); }
        else if (sscanf(cmd.c_str(), "invert %d", &a) == 1) { tftSaveInvert(a); Serial.printf("invert=%d (guardado)\n", a); }
        else if (cmd == "calibrar") calibrar();
        else if (cmd == "barrido") { barridoPaso = 0; barridoT = 0; barridoRGB = true; Serial.println("barrido RGB cada 4 s; 'fin' para parar"); }
        else if (cmd == "barrido bgr") { barridoPaso = 0; barridoT = 0; barridoRGB = false; }
        else if (cmd == "fin") { barridoPaso = -1; mostrarVista(); }
        else if (sscanf(cmd.c_str(), "madctl %x", &a) == 1) { barridoPaso = -1; probarMadctl(a); }
        else if (cmd == "reset ajustes") { tftResetSettings(); Serial.println("ajustes borrados; se aplican al reiniciar"); }
        else if (sscanf(cmd.c_str(), "led %d %d %d", &a, &b, &d) == 3) led(a, b, d);
        else if (sscanf(cmd.c_str(), "beep %d %d", &a, &b) == 2) pitido(a, b);
        else Serial.println("no entiendo; escribe: ayuda");
        Serial.println("OK");
        cmd = "";
    }
}

// ───────────── principal ─────────────
void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n== cyd_probe ==");
    pinMode(CYD_LED_R, OUTPUT); pinMode(CYD_LED_G, OUTPUT); pinMode(CYD_LED_B, OUTPUT);
    led(0, 0, 0);
    pinMode(CYD_BOOT_BTN, INPUT_PULLUP);
    pinMode(IO35, INPUT);
    WiFi.mode(WIFI_STA);

    tftBegin(rotacion);
    info();
    mostrarVista();
    led(1, 0, 0); delay(250); led(0, 1, 0); delay(250); led(0, 0, 1); delay(250); led(0, 0, 0);
    pitido(880, 100); pitido(1320, 100);
    Serial.println("listo; escribe: ayuda");
}

void loop() {
    comandoSerial();
    wifiTick();
    barridoTick();
    if (barridoPaso >= 0) {                 // durante el barrido BOOT lo detiene
        if (digitalRead(CYD_BOOT_BTN) == LOW) {
            barridoPaso = -1;
            mostrarVista();
            while (digitalRead(CYD_BOOT_BTN) == LOW) delay(10);
        }
        delay(5);
        return;
    }

    if (vista == V_COLORES) {
        uint16_t x, y;
        if (tftTouch(x, y)) {
            tft.fillCircle(x, y, 2, ST77XX_YELLOW);
            led(0, 1, 0);
            tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
            tft.setCursor(8, 104);
            tft.printf("x=%3u y=%3u ", x, y);
        } else {
            led(0, 0, 0);
        }
    } else if (vista == V_SENSORES) {
        static uint32_t t = 0;
        if (millis() - t > 1000) { t = millis(); actualizarSensores(); }
    }

    if (digitalRead(CYD_BOOT_BTN) == LOW) {
        vista = (Vista)((vista + 1) % V_N);
        mostrarVista();
        pitido(660, 50);
        while (digitalRead(CYD_BOOT_BTN) == LOW) delay(10);
    }
    delay(5);
}
