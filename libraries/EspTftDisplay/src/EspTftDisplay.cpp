#include "EspTftDisplay.h"

#if defined(TFT_BOARD_CYD024)

#include <Preferences.h>
#include <initializer_list>

EspTft tft;

// Calibración del táctil, referida a la rotación 0. La de fábrica es de otro panel y es
// solo un punto de partida: hay que calibrar (cyd_probe: calibrar) y queda guardada en NVS.
// TFT_eSPI NO la adapta al rotar, así que
// la de cada rotación se calcula aquí: cada giro de 90° intercambia los ejes
// e invierte uno (rot0 = MX, rot1 = MV, rot2 = MY, rot3 = MX|MY|MV).
// Si se calibró con tftSaveTouchCal() (cyd_probe: calibrar), se usa la guardada en NVS.
static uint16_t cal0[5] = {405, 3238, 287, 3292, 2};
static int8_t rotTouch = -1;           // rotación para la que está cargada en TFT_eSPI
static bool invertida = false;
static uint8_t panel = TFT_PANEL_DEFECTO;

// Calibración de la rotación r a la r+1 (formato de TFT_eSPI::setTouch)
static void girar90(const uint16_t in[5], uint16_t out[5]) {
    bool r = in[4] & 1, ix = in[4] & 2, iy = in[4] & 4;
    uint16_t t[5] = {in[2], in[3], in[0], in[1],
                     (uint16_t)((!r ? 1 : 0) | (iy ? 2 : 0) | (!ix ? 4 : 0))};
    memcpy(out, t, sizeof t);
}

static void calParaRotacion(uint8_t rot, uint16_t out[5]) {
    memcpy(out, cal0, sizeof cal0);
    for (uint8_t i = 0; i < (rot & 3); i++) girar90(out, out);
}

static void aplicarCalTouch() {
    uint8_t rot = tft.getRotation() & 3;
    if (rot == rotTouch) return;
    uint16_t c[5];
    calParaRotacion(rot, c);
    tft.setTouch(c);
    rotTouch = rot;
}

static void cargarAjustes() {
    Preferences p;
    if (!p.begin("esptft", true)) return;      // aún no hay nada guardado
    uint16_t c[5];
    if (p.getBytes("cal0", c, sizeof c) == sizeof c) memcpy(cal0, c, sizeof c);
    invertida = p.getBool("inv", false);
    panel = p.getUChar("panel", TFT_PANEL_DEFECTO);
    p.end();
}

// ───────────── voltajes y curva de color del panel ─────────────
// TFT_eSPI manda la secuencia del ILI9341 también con ILI9342_DRIVER, y los colores pueden
// salir pálidos. Se comparan a ojo con cyd_animaciones; el elegido queda en NVS.
static void reg(uint8_t c, std::initializer_list<uint8_t> d) {
    tft.writecommand(c);
    for (uint8_t v : d) tft.writedata(v);
}
static void gamma9342() {
    reg(0xE0, {0x00, 0x0C, 0x11, 0x04, 0x11, 0x08, 0x37, 0x89, 0x4C, 0x06, 0x0C, 0x0A, 0x2E, 0x34, 0x0F});
    reg(0xE1, {0x00, 0x0B, 0x11, 0x05, 0x13, 0x09, 0x33, 0x67, 0x48, 0x07, 0x0E, 0x0B, 0x2E, 0x33, 0x0F});
}
static void iniciarPanel() {
    tft.init();                        // sin pin RST hace reset por software: parte de cero
    switch (panel) {
        case 1:                        // ILI9342C completo: voltajes y gamma propios
            reg(0xC8, {0xFF, 0x93, 0x42});
            reg(0xC0, {0x12, 0x12}); reg(0xC1, {0x03}); reg(0xC5, {0xF2});
            reg(0xB0, {0xE0}); reg(0xF6, {0x01, 0x00, 0x00});
            gamma9342();
            break;
        case 2: gamma9342(); break;    // solo la curva del ILI9342
        case 3:                        // variante ILI9341_2 de TFT_eSPI: otros voltajes
            reg(0xC0, {0x10}); reg(0xC1, {0x00}); reg(0xC5, {0x30, 0x30}); reg(0xC7, {0xB7});
            break;
    }
}
void tftPanel(uint8_t n) {
    uint8_t rot = tft.getRotation();
    panel = n % TFT_PANELES;
    iniciarPanel();
    tft.setRotation(rot);
    tft.invertDisplay(invertida);
}
uint8_t tftPanelActual() { return panel; }
void tftSavePanel(uint8_t n) {
    tftPanel(n);
    Preferences p;
    p.begin("esptft", false);
    p.putUChar("panel", panel);
    p.end();
}

void tftBegin(uint8_t rotation, uint16_t bg) {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW);        // apagado mientras se inicializa: sin basura visible
    cargarAjustes();
    iniciarPanel();
    tft.setRotation(rotation);
    tft.invertDisplay(invertida);
    tft.setSwapBytes(true);           // drawRGBBitmap/pushImage con arreglos uint16_t normales
    rotTouch = -1;
    aplicarCalTouch();
    tft.fillScreen(bg);
    digitalWrite(TFT_BL, HIGH);
}

const uint16_t *tftTouchCal() {
    static uint16_t c[5];
    calParaRotacion(tft.getRotation(), c);
    return c;
}

void tftSaveTouchCal(const uint16_t cal[5]) {
    // `cal` es de la rotación actual: se pasa a rotación 0 girando lo que falta hasta 4
    uint8_t rot = tft.getRotation() & 3;
    uint16_t c[5];
    memcpy(c, cal, sizeof c);
    for (uint8_t i = 0; i < (4 - rot) % 4; i++) girar90(c, c);
    memcpy(cal0, c, sizeof c);
    rotTouch = -1;
    aplicarCalTouch();
    Preferences p;
    p.begin("esptft", false);
    p.putBytes("cal0", cal0, sizeof cal0);
    p.end();
}

void tftSaveInvert(bool on) {
    invertida = on;
    tft.invertDisplay(on);
    Preferences p;
    p.begin("esptft", false);
    p.putBool("inv", on);
    p.end();
}

void tftResetSettings() {
    Preferences p;
    p.begin("esptft", false);
    p.clear();
    p.end();
}

void tftBacklight(bool on) { digitalWrite(TFT_BL, on ? HIGH : LOW); }

bool tftTouch(uint16_t &x, uint16_t &y) {
    aplicarCalTouch();                // por si el sketch cambió la rotación
    return tft.getTouch(&x, &y, 600);
}

bool tftTouchRapido(uint16_t &x, uint16_t &y, bool sostenido) {
    aplicarCalTouch();
    if (tft.getTouchRawZ() < (sostenido ? 350 : 600)) return false;
    uint16_t a[5], b[5];
    for (int i = 0; i < 5; i++) {                 // mediana de 5 lecturas
        uint16_t p, q; tft.getTouchRaw(&p, &q);
        int j = i; while (j > 0 && a[j - 1] > p) { a[j] = a[j - 1]; j--; } a[j] = p;
        j = i; while (j > 0 && b[j - 1] > q) { b[j] = b[j - 1]; j--; } b[j] = q;
    }
    if (tft.getTouchRawZ() < 300) return false;   // el dedo se levantó a media lectura
    x = a[2]; y = b[2];
    tft.convertRawXY(&x, &y);
    return x < tft.width() && y < tft.height();
}

#else  // PROTO: ST7789V en el SPI por defecto (VSPI, SCK 18 / MOSI 23)

EspTft tft = EspTft(TFT_CS, TFT_DC, TFT_RST);

void tftBegin(uint8_t rotation, uint16_t bg) {
    tft.init(240, 320, SPI_MODE3);   // ST7789V, no ILI9341
    tft.setSPISpeed(TFT_SPI_HZ);
    tft.setRotation(rotation);
    // Este panel ya invierte por hardware; Adafruit manda INVON en init(),
    // así que hay que desactivarlo o todos los colores salen al revés.
    tft.invertDisplay(false);
    tft.fillScreen(bg);
}

void tftBacklight(bool) {}
void tftPanel(uint8_t) {}
void tftSavePanel(uint8_t) {}
uint8_t tftPanelActual() { return 0; }

bool tftTouch(uint16_t &, uint16_t &) { return false; }
bool tftTouchRapido(uint16_t &, uint16_t &, bool) { return false; }

#endif
