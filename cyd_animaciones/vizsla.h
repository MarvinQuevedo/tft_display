// Mascota vizsla: una escena por estado. Usa las funciones de dibujo del sketch.
// Mismo dibujo que el diseño: si cambia uno, cambiar el otro.
#pragma once
enum Estado { E_TRABAJA, E_TERMINO, E_PERMISO, E_FALLO, E_CALMA };

// Color con más saturación cuando `vivo` está activo (compensa un panel pálido)
static bool vivo = false;
static uint16_t viv(uint32_t c) {
    if (!vivo) return rgb(c);
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, m = (r * 77 + g * 150 + b * 29) >> 8;
    auto f = [&](int v) { return (uint32_t)constrain(m + (v - m) * 145 / 100 - (255 - m) / 16, 0, 255); };
    return rgb(f(r) << 16 | f(g) << 8 | f(b));
}

static void arco(float x, float y, float r, float a0, float a1, float g, uint16_t c) {   // ángulos en vueltas de PI
    if (y + r + g < fy || y - r - g > fy + FH) return;
    const int n = 6;
    float px = x + cosf(a0 * PI) * r, py = y + sinf(a0 * PI) * r;
    for (int i = 1; i <= n; i++) {
        float a = (a0 + (a1 - a0) * i / n) * PI, qx = x + cosf(a) * r, qy = y + sinf(a) * r;
        trazo(px, py, qx, qy, g, c); px = qx; py = qy;
    }
}

static void vizsla(float t, Estado e) {
    const uint16_t P = viv(0xB9784A), O = viv(0xA4673D), S = viv(0xC88F63), HG = viv(0x7D4C38), AM = viv(0xD09040),
                          K = viv(0x48DFE6), N = viv(0x17252B), PLACA = viv(0xFFE08A), EST = viv(0xFFB52E);
    const uint16_t FON[5] = {viv(0x1F6FB5), viv(0x35C9B6), viv(0xF58A3C), viv(0xB92F45), viv(0x0E2A30)};
    const uint16_t HAL[5] = {viv(0xD5ECFA), viv(0xE6FBF5), viv(0xFFF0DC), viv(0xFBDCDC), viv(0x2B5560)};
    const uint16_t TIN[5] = {BLAN, viv(0x0E2A30), viv(0x0E2A30), BLAN, BLAN};
    static const Texto* PAL[5] = {&T_TRABAJA, &T_TERMINO, &T_PERMISO, &T_FALLO, &T_CALMA};
    const bool trab = e == E_TRABAJA, feliz = e == E_TERMINO, pide = e == E_PERMISO, mal = e == E_FALLO;

    fondo(FON[e]);
    circulo(160, 96, 88 + (pide ? 4 * sinf(t * 6) : 2 * sinf(t * 2)), HAL[e]);
    if (feliz) {
        const uint16_t CF[4] = {TIN[e], viv(0xFF6F61), viv(0x1F6FB5), BLAN};
        for (int i = 0; i < 22; i++) {
            float cy = fmodf(i * 47 + t * (50 + i % 5 * 14), 250) - 8, cx = (i * 83) % 320 + 8 * sinf(t * 2 + i);
            if (i & 1) circulo(cx, cy, 4, CF[i & 3]); else rect(cx, cy, 9 * fabsf(cosf(t * 4 + i)) + 1, 7, CF[i & 3]);
        }
    }
    if (e == E_CALMA) {
        float r = 2 * sinf(t * 1.6f);
        trazo(206, 142, 178, 160, 10, O); elipse(170, 132 - r * .5f, 54, 28 + r, P); elipse(200, 136, 24, 23, P);
        arco(200, 139, 21, 1.05f, 1.75f, 3, O);
        trazo(116, 157, 152, 158, 10, P); trazo(206, 157, 150, 160, 9, O);
        elipse(128, 130, 26, 22, P); elipse(111, 141, 25, 11.5f, S); elipse(89, 137, 6.5f, 5.5f, HG);
        arco(117, 125, 6, .15f, .85f, 3.5f, N); arco(104, 143, 6, .2f, .8f, 2.5f, HG);
        trazo(138, 116, 148, 143 + r * .4f, 15, O);
        for (int i = 0; i < 3; i++) {
            float p = fmodf(t * .35f + i / 3.f, 1), zx = 214 + p * 34, zy = 60 - p * 46, d = 3 + p * 6;
            trazo(zx - d, zy - d, zx + d, zy - d, 3, BLAN); trazo(zx + d, zy - d, zx - d, zy + d, 3, BLAN); trazo(zx - d, zy + d, zx + d, zy + d, 3, BLAN);
        }
    } else {
        float y = 94 + (feliz ? -16 * fabsf(sinf(t * 5)) : trab ? 1.5f * sinf(t * 9) : 0), x = 160 + (mal ? 6 * sinf(t * 2.4f) : 0);
        bool parpa = fmodf(t, 3.1f) < .13f;
        float mx = trab ? 1.5f * sinf(t * 3) : 0, my = trab ? 1.2f : pide ? -.8f : 0;
        float w = (feliz ? .55f : pide ? .1f : mal ? .05f : .22f) * sinf(t * (feliz ? 16 : 5)) + (mal ? .9f : -.55f);
        int lc = pide ? -1 : 1;
        trazo(x + lc * 20, y + 42, x + lc * (20 + cosf(w) * 46), y + 42 + sinf(w) * 50, 6, P);
        elipse(x, y + 36, 23, 33, P); trazo(x - 15, y + 56, x - 20, y + 67, 12, P); trazo(x + 15, y + 56, x + 20, y + 67, 12, P);
        elipse(x, y + 36, 13, 21, S);
        if (feliz) { trazo(x - 18, y + 24, x - 40, y + 4 + 5 * sinf(t * 12), 11, P); trazo(x + 18, y + 24, x + 40, y + 4 - 5 * sinf(t * 12), 11, P); }
        else if (trab) { trazo(x - 17, y + 24, x - 26, y + 42 + 3 * sinf(t * 16), 11, P); trazo(x + 17, y + 24, x + 26, y + 42 - 3 * sinf(t * 16), 11, P); }
        else {
            trazo(x - 8, y + 32, x - 9, y + 67, 10, P);
            if (pide) { float m = 3 * sinf(t * 7); trazo(x + 13, y + 27, x + 45, y + 22 + m, 11, P); trazo(x + 45, y + 22 + m, x + 47, y + 36 + m, 10, P); }
            else trazo(x + 8, y + 32, x + 9, y + 67, 10, P);
        }
        trazo(x, y + 2, x, y + 20, 21, P); trazo(x - 12, y + 16, x + 12, y + 16, 6, K); circulo(x, y + 22, 4.5f, PLACA);
        float cy = y - 27 + (trab ? 2 : mal ? 5 : 0), v = feliz ? 13 * fabsf(sinf(t * 5)) : pide ? 7 : 0, me = 2 * sinf(t * 3);
        elipse(x, cy - 7, 30, 30, P); elipse(x, cy - 27, 19, 10, P);
        for (int q = -1; q <= 1; q += 2) {
            float ex = x + q * (36 + v * .7f) + me, ey = cy + 6 - v * 1.6f;
            trazo(x + q * 23, cy - 21, ex, ey, 14, O); trazo(ex, ey, x + q * (34 + v) + me, cy + 22 - v * 2, 15, O);
        }
        elipse(x, cy + 13, 16, 22, S); trazo(x, cy - 16, x, cy + 6, 10, S);
        if (feliz) { elipse(x, cy + 29, 7, 7, HG); elipse(x, cy + 35, 5, 8, viv(0xFF8DA1)); }
        if (mal) arco(x, cy + 31, 6, 1.15f, 1.85f, 2.8f, HG);
        else for (int q = -1; q <= 1; q += 2) arco(x + q * 5, cy + 21, 5, .1f, .9f, 2.8f, HG);
        elipse(x, cy + 12, 8, 6, HG); elipse(x - 3, cy + 10, 2.5f, 1.5f, S);
        for (int q = -1; q <= 1; q += 2) {
            float ox = x + q * 15, oy = cy - 10;
            if (mal) { trazo(ox - 5, oy - 5, ox + 5, oy + 5, 4, N); trazo(ox + 5, oy - 5, ox - 5, oy + 5, 4, N); }
            else if (feliz) arco(ox, oy + 3, 7, 1, 2, 4, N);
            else if (parpa) arco(ox, oy - 2, 7, .15f, .85f, 3.5f, N);
            else { circulo(ox, oy, 7.4f, HG); circulo(ox + mx, oy + my, 6.4f, AM); circulo(ox + mx, oy + my, 4, N); circulo(ox + mx - 2.2f, oy + my - 2.6f, 2.2f, BLAN); }
            float ce = pide ? 3 : 0;
            trazo(ox - q * 4, oy - 15 - ce - (mal ? 2 : 0), ox + q * 5, oy - 14 - ce + (mal ? 4 : 0), 4, O);
        }
        if (trab) { rect(118, 134, 84, 42, N); rect(108, 174, 104, 7, viv(0x4B5B66)); circulo(160, 155, 5 + 1.5f * sinf(t * 6), K); }
        if (pide) { float k = 3 * sinf(t * 8); circulo(282, 38 + k, 25, BLAN); trazo(264, 56 + k, 257, 66 + k, 9, BLAN); trazo(282, 26 + k, 282, 40 + k, 7, N); circulo(282, 50 + k, 4, N); }
        if (mal) for (int i = 0; i < 4; i++) { float a = t * 2.6f + i * PI / 2, sx = x + cosf(a) * 66, sy = y - 58 + sinf(a) * 13; trazo(sx - 5, sy, sx + 5, sy, 4, EST); trazo(sx, sy - 5, sx, sy + 5, 4, EST); }
    }
    texto(*PAL[e], 160, 190, TIN[e]);
    for (int i = 0; i < 10; i++) { int v = i * 255 / 9; rect(0, i * 24, 14, 24, rgb(v << 16 | v << 8 | v)); }   // escala de grises
    for (int i = 0; i <= ajustePanel; i++) rect(22 + i * 14, 8, 10, 10, BLAN);
    if (vivo) circulo(28, 32, 7, BLAN);
}
static void vTrabaja(float t) { vizsla(t, E_TRABAJA); }
static void vTermino(float t) { vizsla(t, E_TERMINO); }
static void vPermiso(float t) { vizsla(t, E_PERMISO); }
static void vFallo(float t)   { vizsla(t, E_FALLO); }
static void vCalma(float t)   { vizsla(t, E_CALMA); }
