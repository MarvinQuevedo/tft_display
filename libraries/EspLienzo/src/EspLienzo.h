/*
 * EspLienzo: pantalla de 320x240 por franjas de 24 filas, con bordes suaves y sin parpadeo.
 * El núcleo que llama a lienzoCuadro() dibuja en RAM y el núcleo 0 manda a la pantalla.
 * Incluir en un solo .ino (todo es static). Uso:
 *   lienzoBegin();  ...  lienzoCuadro([] { fondo(0); circulo(160, 120, 40, 0xFFFF); });
 * La función de dibujo se llama una vez por franja: debe dar lo mismo todas las veces.
 */
#pragma once
#include <EspTftDisplay.h>

#ifndef LIENZO_BUFERES
#define LIENZO_BUFERES 4      // franjas en RAM, de 15 KB cada una; con 2 ya se dibuja una mientras sale otra
#endif
static const int W = 320, H = 240, FH = 24, NF = H / FH, NBUF = LIENZO_BUFERES;
struct Texto { int16_t w, h; const uint8_t* a; };   // máscara de 4 bits por pixel

// ───────────── envío en el otro núcleo ─────────────
struct Envio { uint16_t* buf; int16_t y; };
static QueueHandle_t libres, listas;
static volatile uint32_t usEnvio = 0;

static void tareaEnvio(void*) {
    Envio e;
    for (;;) {
        xQueueReceive(listas, &e, portMAX_DELAY);
        uint32_t t0 = micros();
        tft.drawRGBBitmap(0, e.y, e.buf, W, FH);
        usEnvio += micros() - t0;
        xQueueSend(libres, &e.buf, portMAX_DELAY);
    }
}

// ───────────── dibujo con bordes suaves sobre una franja ─────────────
static uint16_t* fb;      // franja actual
static int fy;            // su y en la pantalla

static constexpr uint16_t rgb(uint32_t c) {
    return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F);
}

static inline uint16_t mezcla(uint16_t bg, uint16_t fg, uint32_t a) {   // a: 0..32
    uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81F, f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81F;
    uint32_t r = (b + (((f - b) * a) >> 5)) & 0x07E0F81F;
    return r | (r >> 16);
}
static inline void punto(int x, int y, uint16_t c, float cob) {
    if (x < 0 || x >= W || cob <= 0) return;
    uint16_t& p = fb[(y - fy) * W + x];
    p = cob >= 1 ? c : mezcla(p, c, (uint32_t)(cob * 32));
}
static void tramo(float x0, float x1, int y, uint16_t c) {              // [x0,x1) con extremos suaves
    if (x1 <= x0 || x1 <= 0 || x0 >= W) return;
    int a = (int)ceilf(x0), b = (int)floorf(x1);
    if (a > b) { punto(b, y, c, x1 - x0); return; }
    punto(a - 1, y, c, a - x0);
    punto(b, y, c, x1 - b);
    uint16_t* f = fb + (y - fy) * W;
    for (int x = max(a, 0), fin = min(b, W); x < fin; x++) f[x] = c;
}
static void fondo(uint16_t c) { for (int i = 0; i < W * FH; i++) fb[i] = c; }
static void rect(float x, float y, float w, float h, uint16_t c) {
    for (int j = max(fy, (int)lroundf(y)), f = min(fy + FH, (int)lroundf(y + h)); j < f; j++) tramo(x, x + w, j, c);
}
static void circulo(float cx, float cy, float r, uint16_t c) {
    if (r <= 0) return;
    for (int j = max(fy, (int)floorf(cy - r)), f = min(fy + FH, (int)ceilf(cy + r) + 1); j < f; j++) {
        float d = j - cy, q = r * r - d * d;
        if (q > 0) { float m = sqrtf(q); tramo(cx - m, cx + m, j, c); }
    }
}
static void trazo(float x0, float y0, float x1, float y1, float g, uint16_t c) {   // línea gruesa, puntas redondas
    float r = g / 2, dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy, inv = l2 > 0 ? 1 / l2 : 0;
    int xa = max(0, (int)(min(x0, x1) - r - 1)), xb = min(W - 1, (int)(max(x0, x1) + r + 1));
    int ya = max(fy, (int)(min(y0, y1) - r - 1)), yb = min(fy + FH - 1, (int)(max(y0, y1) + r + 1));
    float ex2 = (r + .5f) * (r + .5f), in2 = (r - .5f) * (r - .5f);
    for (int y = ya; y <= yb; y++)
        for (int x = xa; x <= xb; x++) {
            float px = x - x0, py = y - y0, u = (px * dx + py * dy) * inv;
            u = u < 0 ? 0 : u > 1 ? 1 : u;
            float ax = px - u * dx, ay = py - u * dy, d2 = ax * ax + ay * ay;
            if (d2 >= ex2) continue;
            punto(x, y, c, d2 <= in2 ? 1.f : r + .5f - sqrtf(d2));
        }
}
static void texto(const Texto& t, float cx, float y, uint16_t c) {
    int x0 = (int)(cx - t.w / 2), y0 = (int)lroundf(y);
    for (int j = max(fy, y0), f = min(fy + FH, y0 + t.h); j < f; j++) {
        const uint8_t* a = t.a + (j - y0) * t.w / 2;
        for (int i = 0; i < t.w; i++) {
            uint8_t v = (i & 1) ? a[i >> 1] & 15 : a[i >> 1] >> 4;
            if (v) punto(x0 + i, j, c, v / 15.f);
        }
    }
}

static void elipse(float cx, float cy, float a, float b, uint16_t c) {
    if (a <= 0 || b <= 0) return;
    float k = a / b;
    for (int j = max(fy, (int)floorf(cy - b)), f = min(fy + FH, (int)ceilf(cy + b) + 1); j < f; j++) {
        float d = j - cy, q = b * b - d * d;
        if (q > 0) { float m = sqrtf(q) * k; tramo(cx - m, cx + m, j, c); }
    }
}

static uint32_t firma[NF];
static uint32_t lienzoEnviadas = 0;
static void (*lienzoCopia)(const uint16_t*) = nullptr;         // si no es nulo recibe cada franja (capturas)
static void lienzoTodo() { memset(firma, 0, sizeof firma); }   // obliga a mandar la pantalla completa

static bool lienzoBegin() {
    libres = xQueueCreate(NBUF, sizeof(uint16_t*));
    listas = xQueueCreate(NBUF, sizeof(Envio));
    for (int i = 0; i < NBUF; i++) {
        uint16_t* b = (uint16_t*)malloc(W * FH * 2);
        if (!b) return false;
        xQueueSend(libres, &b, 0);
    }
    return xTaskCreatePinnedToCore(tareaEnvio, "envio", 4096, nullptr, 3, nullptr, 0) == pdPASS;
}
// Dibuja un cuadro y espera a que salga: al volver, el bus SPI está libre para leer el táctil.
template <typename F> static void lienzoCuadro(F dibuja) {
    for (int i = 0; i < NF; i++) {
        xQueueReceive(libres, &fb, portMAX_DELAY);
        fy = i * FH;
        dibuja();
        if (lienzoCopia) lienzoCopia(fb);
        uint32_t h = 2166136261u, *p = (uint32_t*)fb;
        for (int k = 0; k < W * FH / 2; k++) h = (h ^ p[k]) * 16777619u;
        if (h == firma[i]) { xQueueSend(libres, &fb, 0); continue; }
        firma[i] = h; lienzoEnviadas++;
        Envio e = {fb, (int16_t)fy};
        xQueueSend(listas, &e, portMAX_DELAY);
    }
    while (uxQueueMessagesWaiting(libres) < NBUF) delay(1);
}
