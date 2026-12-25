// Texto con fuentes suaves (UTF-8, Latin-1), sprites con opacidad y ajuste de color.
#pragma once
// DEPURAR 1: mensajes, órdenes de prueba y capturas por USB. En 0 nada de eso se compila (FINAL=1 ./placa.sh ...)
#ifndef DEPURAR
#define DEPURAR 1
#endif
#if DEPURAR
#define traza(...) Serial.printf(__VA_ARGS__)
#else
#define traza(...) ((void)0)
#endif
enum Vista { CARGA, REPOSO, LISTA, SESION, DATOS, CUOTA, PLACA, COLOR, DESTELLO, AVISO, IMAGEN, PREGUNTA, ANIMA };
#include <vector>
#include "letras.h"
#include "tsuki.h"

// Ajuste de color guardado en la placa: saturación y contraste en %, y nivel de negros
struct Ajuste { int16_t sat = 100, con = 100; };
static Ajuste aj;
static uint16_t col(uint32_t c) {
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, m = (r * 77 + g * 150 + b * 29) >> 8;
    auto f = [&](int v) { v = m + (v - m) * aj.sat / 100; v = 128 + (v - 128) * aj.con / 100; return (uint32_t)constrain(v, 0, 255); };
    return rgb(f(r) << 16 | f(g) << 8 | f(b));
}

static uint32_t letraSig(const char*& s) {
    uint8_t c = *s++;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && (*s & 0xC0) == 0x80) return (c & 31) << 6 | (*s++ & 63);
    while ((*s & 0xC0) == 0x80) s++;
    return '?';
}
static const Glifo* glifo(const Fuente& f, uint32_t c) {
    if (f.solo) { const char* p = strchr(f.solo, (int)c); return p && c ? &f.g[p - f.solo] : nullptr; }
    if (c >= 32 && c < 127) return &f.g[c - 32];
    return c >= 161 && c < 256 ? &f.g[95 + c - 161] : &f.g['?' - 32];
}
static int ancho(const Fuente& f, const char* s) {
    int w = 0;
    while (*s) if (const Glifo* g = glifo(f, letraSig(s))) w += g->av;
    return w;
}
// y = línea base. maxw > 0 recorta con "..."
static void letra(const Fuente& f, int x, int y, const char* s, uint16_t c, int maxw = 0) {
    if (y - f.alto > fy + FH || y + f.alto / 3 < fy) return;
    bool corta = maxw && ancho(f, s) > maxw;
    int lim = corta ? x + maxw - ancho(f, "...") : 0;
    while (*s) {
        const Glifo* g = glifo(f, letraSig(s));
        if (!g) continue;
        if (corta && x + g->av > lim) { letra(f, x, y, "...", c); return; }
        for (int j = max(fy, y + g->y), e = min(fy + FH, y + g->y + g->h); j < e; j++) {
            uint32_t o = (uint32_t)(j - y - g->y) * g->w;
            for (int i = 0; i < g->w; i++, o++) {
                uint8_t v = f.a[g->o + (o >> 1)]; v = o & 1 ? v & 15 : v >> 4;
                if (v) punto(x + g->x + i, j, c, v / 15.f);
            }
        }
        x += g->av;
    }
}
static void letraD(const Fuente& f, int xd, int y, const char* s, uint16_t c) { letra(f, xd - ancho(f, s), y, s, c); }
static void letraC(const Fuente& f, int xc, int y, const char* s, uint16_t c) { letra(f, xc - ancho(f, s) / 2, y, s, c); }

static void sprite(const Sprite& s, int cuadro, int x, int y) {
    if (y >= fy + FH || y + s.h <= fy) return;
    const uint16_t* fila = s.fila + (cuadro % s.n) * s.h;
    static uint16_t tono[64]; static const uint32_t* de = nullptr; static Ajuste con;
    if (de != s.pal || con.sat != aj.sat || con.con != aj.con) { for (int i = 0; i < 64; i++) tono[i] = col(s.pal[i] & 0xFFFFFF); de = s.pal; con = aj; }
    for (int j = max(fy, y), e = min(fy + FH, y + s.h); j < e; j++) {
        const uint8_t* q = s.px + 2u * fila[j - y]; uint16_t* d = fb + (j - fy) * W;
        for (int i = x, fin = x + s.w; i < fin;) {  // por tramos de un mismo color
            uint8_t k = *q++, n = k >> 6; int z = i + (n < 3 ? n + 1 : *q++ + 4); k &= 63; uint8_t a = s.pal[k] >> 24;
            if (a > 247) for (int m = max(i, 0), l = min(z, W); m < l; m++) d[m] = tono[k];
            else if (a) for (int m = max(i, 0), l = min(z, W); m < l; m++) d[m] = mezcla(d[m], tono[k], a >> 3);
            i = z;
        }
    }
}

// Parte un texto en renglones que caben en `w`. Cada uno es un trozo del original; `p` = empieza párrafo
struct Renglon { uint16_t o, n; bool p; };
static void partir(const Fuente& f, const String& t, int w, std::vector<Renglon>& r) {
    const char *b = t.c_str(), *ini = b, *s = b, *corte = nullptr;   // corte: último espacio del renglón
    int x = 0, xc = 0; bool par = false;
    r.clear();
    auto cerrar = [&](const char* fin, bool sig) { r.push_back({(uint16_t)(ini - b), (uint16_t)(fin - ini), par}); par = sig; };
    while (*s) {
        if (*s == '\n') { cerrar(s, true); ini = ++s; x = 0; corte = nullptr; continue; }
        const char* q = s; const Glifo* g = glifo(f, letraSig(s)); int a = g ? g->av : 0;
        if (*q == ' ') { corte = q; xc = x + a; }
        if (x + a > w && q > ini && *q != ' ') {
            if (corte) { cerrar(corte, false); ini = corte + 1; x -= xc; } else { cerrar(q, false); ini = q; x = 0; }
            corte = nullptr;
        }
        x += a;
    }
    if (s > ini) cerrar(s, false);
}
static void letraR(const Fuente& f, int x, int y, const String& t, const Renglon& r, uint16_t c) {
    if (y - f.alto > fy + FH || y + f.alto / 3 < fy) return;
    char b[200]; int n = min<int>(r.n, sizeof b - 1);
    memcpy(b, t.c_str() + r.o, n); b[n] = 0; letra(f, x, y, b, c);
}
