/*
 * Animaciones de los avisos del monitor de sesiones, con medición de fps.
 *
 *   ./placa.sh cyd024 cyd_animaciones --upload
 *
 * Para comparar el contraste del panel (los cuadritos dicen cuál de los 4 es; el círculo, colores vivos):
 *   tocar a la derecha = otro ajuste de panel   | tocar a la izquierda = colores vivos sí/no
 *   tocar al centro    = siguiente animación    | BOOT = guardar el ajuste de panel para todos los sketches
 * Por serie: "n" otro ajuste, "v" vivos, "g" guardar.
 * Serial 115200: "0".."9" elige (0-4 = vizsla) y deja fija una animación, "a" vuelve al modo automático.
 *
 * El núcleo 1 dibuja franjas en RAM y el núcleo 0 las manda a la pantalla. Las franjas
 * que no cambiaron desde el cuadro anterior no se mandan.
 */
#include <EspLienzo.h>
#include "textos.h"

static const uint16_t TINTA = rgb(0x101418), AMAR = rgb(0xFFD84A), NARA = rgb(0xFF6B3D), ROJO = rgb(0xC4122F),
                      AZUL = rgb(0x1F5FD0), CELE = rgb(0x6AA8FF), BLAN = 0xFFFF, NARA2 = rgb(0xFF8B63), GRIS = rgb(0x28313B);

// ───────────── curvas ─────────────
static float tr(float t, float ini, float dur) { return constrain((t - ini) / dur, 0.f, 1.f); }
static float sal(float p) { p = 1 - p; return 1 - p * p * p; }
static float reb(float p) { p -= 1; return 1 + 2.7f * p * p * p + 1.7f * p * p; }      // se pasa un poco y vuelve
static float bota(float p) {
    if (p < .3636f) return 7.5625f * p * p;
    if (p < .7272f) { p -= .5454f; return 7.5625f * p * p + .75f; }
    if (p < .9090f) { p -= .8181f; return 7.5625f * p * p + .9375f; }
    p -= .9545f; return 7.5625f * p * p + .984375f;
}
static float sacude(float t, float ini, float dur, float amp) {
    float p = tr(t, ini, dur);
    return p > 0 && p < 1 ? sinf(p * 25.f) * amp * (1 - p) : 0;
}

// ───────────── animaciones (t en segundos) ─────────────
static void aTermino(float t) {
    fondo(TINTA);
    circulo(160, 100, 215 * sal(tr(t, 0, .5f)), AMAR);
    static const uint16_t COL[4] = {BLAN, AZUL, NARA, TINTA};
    float c = t - .55f;
    if (c > 0 && c < 2.2f)
        for (int i = 0; i < 32; i++) {
            float an = i * 2.4f, v = 110 + (i * 53 % 130);
            float x = 160 + cosf(an) * v * c, y = 100 + sinf(an) * v * c - 90 * c + 190 * c * c;
            float g = 5 + i % 4 * 2;
            if (i & 1) circulo(x, y, g / 2, COL[i & 3]);
            else rect(x, y, g * fabsf(cosf(c * 7 + i)) + 1, g, COL[(i >> 1) & 3]);
        }
    float b = t > 1.4f ? sinf((t - 1.4f) * 3) * 3 : 0;
    float p = sal(tr(t, .35f, .18f)), q = sal(tr(t, .5f, .3f));
    if (p > 0) trazo(104, 98 + b, 104 + 38 * p, 98 + 38 * p + b, 24, TINTA);
    if (q > 0) trazo(142, 136 + b, 142 + 80 * q, 136 - 88 * q + b, 24, TINTA);
    texto(T_TERMINO, 160, 250 - 70 * reb(tr(t, .7f, .45f)), TINTA);
}
static void aPermiso(float t) {
    fondo(NARA);
    for (int i = 0; i < 2; i++) {
        float p = fmodf(max(0.f, t - .7f) / 1.8f + i * .5f, 1.f);
        if (t > .7f + i * .9f) { circulo(160, 92, 40 + 130 * p, NARA2); circulo(160, 92, 40 + 130 * p - 14 * (1 - p), NARA); }
    }
    float y = -150 + 150 * bota(tr(t, 0, .8f)), x = 160 + sacude(fmodf(t, 2.4f), 1.2f, .6f, 11);
    circulo(x, 62 + y, 33, TINTA); circulo(x, 62 + y, 19, t > .7f ? NARA2 : NARA);
    rect(x - 33, 62 + y, 14, 30, TINTA); rect(x + 19, 62 + y, 14, 30, TINTA);
    rect(x - 19, 62 + y, 38, 22, t > .7f ? NARA2 : NARA);
    rect(x - 48, 82 + y, 96, 72, TINTA);
    circulo(x, 111 + y, 9, NARA); rect(x - 4, 112 + y, 8, 24, NARA);
    texto(T_PERMISO, 160, 250 - 72 * reb(tr(t, .75f, .45f)), TINTA);
}
static void aFallo(float t) {
    float s = sacude(t, .18f, .3f, 9) + sacude(t, .5f, .45f, 14);
    bool golpe = (t > .16f && t < .22f) || (t > .48f && t < .55f);
    fondo(golpe ? BLAN : ROJO);
    uint16_t c = golpe ? ROJO : BLAN;
    float p = tr(t, .06f, .12f), q = tr(t, .38f, .12f), l = t > 1.2f ? (1 + sinf((t - 1.2f) * 4)) * 2 : 0;
    if (p > 0) trazo(112 - l + s, 42 - l, 112 - l + (96 + 2 * l) * p + s, 42 - l + (96 + 2 * l) * p, 26, c);
    if (q > 0) trazo(208 + l + s, 42 - l, 208 + l - (96 + 2 * l) * q + s, 42 - l + (96 + 2 * l) * q, 26, c);
    texto(T_FALLO, 160 + s, 250 - 72 * reb(tr(t, .7f, .4f)), c);
}
static void aCuota(float t) {
    fondo(BLAN);
    static const float alto[5] = {34, 56, 78, 104, 132};
    for (int i = 0; i < 5; i++) {
        float h = alto[i] * reb(tr(t, .1f + i * .13f, .5f));
        bool u = i == 4;
        if (u && t > 1.3f) h += sinf((t - 1.3f) * 6) * 5;
        rect(50 + i * 46, 160 - h, 36, h, u ? NARA : AZUL);
    }
    rect(40, 162, 240 * sal(tr(t, 0, .4f)), 4, TINTA);
    texto(T_CUOTA, 160, 250 - 70 * reb(tr(t, .9f, .45f)), TINTA);
}
static void aTrabaja(float t) {
    fondo(AZUL);
    for (int i = 0; i < 10; i++) {
        float an = t * 2.6f - i * .3f + .9f * sinf(t * 1.6f), r = 56 + 8 * sinf(t * 2.1f);
        circulo(160 + cosf(an) * r, 92 + sinf(an) * r, 15 - i * 1.25f, i < 3 ? BLAN : i < 6 ? rgb(0xB9D3FF) : CELE);
    }
    circulo(160, 92, 17 + 4 * sinf(t * 4), AMAR);
    texto(T_TRABAJA, 160, 180, BLAN);
}
static void aCalma(float t) {
    fondo(TINTA);
    static const uint16_t C[3] = {GRIS, rgb(0x1B3F80), AZUL};
    float ly = 74 + 6 * sinf(t * .8f);
    circulo(160, ly, 34, AMAR); circulo(174, ly - 9, 29, TINTA);
    texto(T_CALMA, 160, 116, BLAN);
    float s1[3], s2[3];
    for (int k = 0; k < 3; k++) { s1[k] = t * (.7f + k * .35f) + k * 2; s2[k] = t * (1.1f - k * .3f) + k; }
    for (int x = 0; x < W; x++)
        for (int k = 0; k < 3; k++) {
            float y = 180 + k * 18 + 8 * sinf(x * .021f + s1[k]) + 4 * sinf(x * .047f - s2[k]);
            int yi = (int)y;
            if (yi >= fy + FH) continue;
            if (yi >= fy) punto(x, yi, C[k], 1 - (y - yi));
            for (int j = max(fy, yi + 1); j < fy + FH; j++) fb[(j - fy) * W + x] = C[k];
        }
}
static int ajustePanel = 0;
#include "vizsla.h"
typedef void (*Anim)(float);
static const Anim ANIM[] = {vTrabaja, vTermino, vPermiso, vFallo, vCalma, aTermino, aPermiso, aFallo, aCuota, aTrabaja, aCalma};
static const char* NOMBRE[] = {"vizsla trabaja", "vizsla termino", "vizsla permiso", "vizsla fallo", "vizsla calma", "termino", "permiso", "fallo", "cuota", "trabajando", "calma"};
static const int NA = 11;

static int actual = 0;
static bool fija = false;
static uint32_t inicio, cuadros, usDibujo, enviadas, peorMs;

static void resumen() {
    float s = (millis() - inicio) / 1000.f;
    if (cuadros) Serial.printf("[%s] %.1f fps | dibujo %.1f ms | envio %.1f ms | franjas %.1f/%d | peor cuadro %u ms | heap %u\n",
        NOMBRE[actual], cuadros / s, usDibujo / 1000.f / cuadros, usEnvio / 1000.f / cuadros,
        (float)enviadas / cuadros, NF, (unsigned)peorMs, (unsigned)ESP.getFreeHeap());
}
static void elegir(int n) {
    resumen();
    actual = n % NA; cuadros = usDibujo = enviadas = peorMs = 0; usEnvio = 0; inicio = millis();
}

void setup() {
    Serial.begin(115200);
    tftBegin(TFT_LANDSCAPE);
    ajustePanel = tftPanelActual();
    pinMode(0, INPUT_PULLUP);
    if (!lienzoBegin()) { Serial.println("sin memoria"); while (true) delay(1000); }
    inicio = millis();
}

void loop() {
    static uint32_t ultToque = 0;
    uint32_t c0 = millis();
    float t = (c0 - inicio) / 1000.f;
    lienzoEnviadas = 0;
    lienzoCuadro([&] { uint32_t t0 = micros(); ANIM[actual](t); usDibujo += micros() - t0; });
    enviadas += lienzoEnviadas;
    cuadros++;
    peorMs = max(peorMs, millis() - c0);

    uint16_t x, y;
    bool boton = digitalRead(0) == LOW;
    auto otroPanel = [] {
        ajustePanel = (ajustePanel + 1) % TFT_PANELES;
        tftPanel(ajustePanel);
        lienzoTodo();          // el panel se reinició: volver a mandar todo
        Serial.printf("panel %d\n", ajustePanel);
    };
    auto guardar = [] {
        tftSavePanel(ajustePanel); lienzoTodo();
        Serial.printf("guardado: panel %d, vivos %d\n", ajustePanel, vivo);
#ifdef CYD_LED_G
        pinMode(CYD_LED_G, OUTPUT); digitalWrite(CYD_LED_G, LOW); delay(400); digitalWrite(CYD_LED_G, HIGH);
#endif
    };
    if (millis() - ultToque > 500) {
        if (boton) { ultToque = millis(); guardar(); }
        else if (tftTouch(x, y)) {
            ultToque = millis();
            if (x > 213) otroPanel(); else if (x < 107) vivo = !vivo; else elegir((actual + 1) % 5);
        }
    }
    if (!fija && t > 5) elegir((actual + 1) % 5)   /* solo las del vizsla */;
    while (Serial.available()) {
        char c = Serial.read();
        if (c >= '0' && c <= '9') { fija = true; elegir(c - '0'); }
        if (c == 'n') otroPanel();
        if (c == 'v') vivo = !vivo;
        if (c == 'g') guardar();
        if (c == 'a') { fija = false; elegir(0); }
    }
}
