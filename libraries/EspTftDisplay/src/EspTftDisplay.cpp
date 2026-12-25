#include "EspTftDisplay.h"

#if defined(TFT_BOARD_CYD024)

#include <Preferences.h>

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
    p.end();
}

void tftBegin(uint8_t rotation, uint16_t bg) {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW);        // apagado mientras se inicializa: sin basura visible
    cargarAjustes();
    tft.init();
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

bool tftTouch(uint16_t &, uint16_t &) { return false; }

#endif
