/*
 * Monitor de sesiones de Claude Code para la CYD 2.4", con Tsuki de mascota.
 *
 *   FQBN=esp32:esp32:esp32:PartitionScheme=huge_app ./placa.sh cyd024 monitor_claude_esp32 --upload
 *
 * Necesita monitor_claude/servidor.py en la PC y secrets.h (monitor_claude/secretos_placa.sh lo crea).
 * Núcleo 1: dibujo y táctil. Núcleo 0: WiFi + WebSocket seguro (red.h) y envío a la pantalla (EspLienzo).
 * Serie 115200, una orden por línea (serial_tools/pantalla.py las manda y guarda capturas):
 * Versión final, sin nada de esto: FINAL=1 delante de ./placa.sh
 *   P n baja hasta la imagen n del chat · I información · C captura · O id abre esa sesión · E q la principal finge ese estado (p t f w q; d sin conexión, u: sin leer; E solo: normal; E x n: con la animación n, de 0 a 4) · K n arranque en la etapa n · V n abre la vista n · T x y toca · D x0 y0 x1 y1 ms arrastra · A t|p|f aviso de prueba · S k suena k
 */
#include <vector>
#define LIENZO_BUFERES 2       // el resto de la RAM es para TLS, el chat y las miniaturas
#include <EspLienzo.h>
#include <Preferences.h>
#include "letra.h"
#include "red.h"
#include "sonido.h"
#include <rom/tjpgd.h>          // decodificador JPEG que ya viene en la ROM del ESP32

// ───────────── colores: todo el tema está aquí ─────────────
static uint16_t ACENTO, ATINTA, FONDO, GRISO, TENUE, BLANCO, AZUL, CELESTE, NARANJA, ROJO, TINTA, RIEL, H_ACE, H_NAR, H_ROJ, H_AZU, H_NOC;
static void tema() {
    ACENTO = col(0x35C9B6); ATINTA = col(0x101418); RIEL = col(0x1D8F82);
    FONDO = col(0x101418); GRISO = col(0x28313B); TENUE = col(0xC3CCD6); BLANCO = 0xFFFF; TINTA = col(0x101418);
    AZUL = col(0x1F5FD0); CELESTE = col(0x6AA8FF); NARANJA = col(0xF58A3C); ROJO = col(0xB92F45);
    H_ACE = col(0xE6FBF5); H_NAR = col(0xFFF0DC); H_ROJ = col(0xFBDCDC); H_AZU = col(0xD5ECFA); H_NOC = col(0x2B5560);
}

static Vista vista = CARGA;
static Datos d;
static std::vector<Aviso> cola;                     // avisos sin atender; el primero es el que se muestra
static std::vector<Renglon> avLin, avTit; static String avTitulo;
static char sel[37] = "";                           // sesión abierta
static bool franja = false, toques = true, sucio = true;
static uint8_t volumen = 2, timbre = 0, luces = 2, letraChat = 1;    // ajustes de la pestaña Placa
static uint8_t gal = 0;                             // animación que se ve en la galería
static uint32_t tVerde = 0;                         // destello verde del LED: respuesta enviada
static uint8_t brillo = 0;                          // 0 auto, 1 alto, 2 bajo
static uint32_t tc = 0;                             // hora del cuadro: todas las franjas dibujan el mismo instante
static uint32_t tVista = 0, tToque = 0, tFranja = 0;
static int panelAj = 0, luz = 0;

static bool masOp = false;                          // menú de más opciones abierto en la sesión
static bool sinCab = false; static float cabY = 0;   // al leer un chat la cabecera se esconde; cabY: cuántos píxeles subió
static Vista raiz = REPOSO;                         // de qué pantalla se partió: al responder desde la principal se vuelve a ella
static uint32_t tCasa = 0;                          // cuándo se respondió, si hay que volver
static void ir(Vista v) { if (v == REPOSO || v == LISTA || v == CUOTA || v == PLACA) raiz = v; masOp = false; sinCab = false; cabY = 0; vista = v; tVista = millis(); sucio = true; }
static const Sesion* buscar(const char* id) { for (int i = 0; i < d.n; i++) if (!strcmp(d.s[i].id, id)) return &d.s[i]; return nullptr; }
static int cuenta(const char* e) { int n = 0; for (int i = 0; i < d.n; i++) n += strchr(e, d.s[i].estado) != nullptr; return n; }

// ───────────── dedo y desplazamiento con inercia ─────────────
struct Dedo { bool abajo = false, arrastra = false; int x0, y0, x, y; uint32_t t; } dedo;
struct Rollo {
    float y = 0, v = 0; int alto = 0, ver = 1; uint32_t visto = 0;
    float tope() const { return max(0, alto - ver); }
    void mover(float dy, float dt) { y += dy; if (y < 0 || y > tope()) y -= dy * .6f; v = v * .4f + dy / max(dt, 1.f) * .6f; visto = millis(); }
    bool paso(float dt, bool suelto) {              // true si todavía se mueve
        if (!suelto) return true;
        float fuera = y < 0 ? y : y > tope() ? y - tope() : 0;
        if (fuera) { v = 0; y -= fuera * min(1.f, dt / 60); if (fabsf(fuera) < 1) y = constrain(y, 0.f, tope()); return true; }
        if (fabsf(v) < .02f) { v = 0; return false; }
        y += v * dt; v *= expf(-dt / 330); visto = millis(); return true;
    }
    void barra(int y0) const {                      // solo mientras se mueve
        if (alto <= ver || (int32_t)(tc - visto) > 700) return;
        float h = max(18.f, (float)ver * ver / alto); rect(316, y0 + (ver - h) * constrain(y / tope(), 0.f, 1.f), 3, h, TENUE);
    }
};
static Rollo rLista, rChat;
static bool toca(int x, int y, int w, int h) { return dedo.abajo && !dedo.arrastra && dedo.x0 >= x && dedo.x0 < x + w && dedo.y0 >= y && dedo.y0 < y + h; }

static const char* hace(uint32_t t) {
    static char b[16]; long s = max(0L, (long)time(nullptr) - (long)t);
    if (s < 60) return "ahora";
    if (s < 3600) snprintf(b, 16, "%ld min", s / 60); else if (s < 172800) snprintf(b, 16, "%ld h", s / 3600); else snprintf(b, 16, "%ld días", s / 86400);
    return b;
}
static const char* duracion(uint32_t s) {
    static char b[16];
    if (s < 60) snprintf(b, 16, "%u s", (unsigned)s); else if (s < 6000) snprintf(b, 16, "%u min", (unsigned)s / 60); else snprintf(b, 16, "%.1f h", s / 3600.f);
    return b;
}
static void subtitulo(const Sesion& s, char* b, size_t n) {
    const char* h = hace(s.desde);
    const char* x = strchr("wp", s.estado) ? s.accion : s.ultimo;
    if (s.estado == 'w') snprintf(b, n, "%s", x[0] ? x : "Trabajando"); else if (x[0]) snprintf(b, n, "%s · %s", h, x); else snprintf(b, n, "%s", h);
}
static const char* nombreEstado(char e) { return e == 'p' ? "Te necesita" : e == 'f' ? "Falló" : e == 't' ? "Terminó" : e == 'w' ? "Trabajando" : e == 'l' ? "Leída" : "Inactiva"; }
static void horaTexto(char* b, size_t n, const char* f, time_t t) { tm x; localtime_r(&t, &x); strftime(b, n, f, &x); }

static float tr(float t, float ini, float dur) { return constrain((t - ini) / dur, 0.f, 1.f); }
static float sal(float p) { p = 1 - p; return 1 - p * p * p; }
static float reb(float p) { p -= 1; return 1 + 2.7f * p * p * p + 1.7f * p * p; }

// ───────────── piezas ─────────────
static bool toca(int x, int y, int w, int h);       // el dedo está sobre este botón
static void puntos(int x, int y, uint16_t c, float r = 2.2f) {      // tres puntos que saltan: trabajando
    for (int i = 0; i < 3; i++) { float s = sinf(tc % 81681 / 130.f - i * .9f); circulo(x + i * r * 2.7f, y - (s > 0 ? s * r * 2 : 0), r, c); }
}
static void corre(int x, int y, int w, int h, uint16_t c, uint16_t r) {   // barra sin fin: conectando
    rect(x, y, w, h, r); float p = tc % 1100 / 1100.f, a = x + w * (p * 1.35f - .35f), b = a + w * .35f;
    a = max(a, (float)x); b = min(b, (float)x + w); if (b > a) rect(a, y, b - a, h, c);
}
static void icono(char e, int x, int y, uint16_t c) {         // caja de 16x16
    if (e == 'w') puntos(x + 2, y + 10, c);
    else if (e == 't' || e == 'l') { trazo(x + 2, y + 9, x + 6, y + 13, 3.2f, c); trazo(x + 6, y + 13, x + 14, y + 4, 3.2f, c); }
    else if (e == 'p') { trazo(x + 8, y + 2, x + 8, y + 9, 4, c); circulo(x + 8, y + 14, 2.2f, c); }
    else if (e == 'f') { trazo(x + 3, y + 3, x + 13, y + 13, 3.2f, c); trazo(x + 13, y + 3, x + 3, y + 13, 3.2f, c); }
    else rect(x + 3, y + 7, 10, 3, c);
}
static void estrella(int x, int y, uint16_t c) {                          // fijada; caja de 11x11
    static const uint16_t E[11] = {0x020, 0x020, 0x070, 0x7FF, 0x3FE, 0x1FC, 0x0F8, 0x1FC, 0x1DC, 0x306, 0x202};
    for (int j = max(0, fy - y); j < 11 && y + j < fy + FH; j++) for (int i = 0; i < 11; i++) if (E[j] >> (10 - i) & 1) punto(x + i, y + j, c, 1);
}
static void barra(int x, int y, int w, int h, int pct, uint16_t c, uint16_t r) { rect(x, y, w, h, r); rect(x, y, w * constrain(pct, 0, 100) / 100, h, c); }
static void cara(char e, int x, int y) { sprite(S_CARA, e == 'w' ? 0 : e == 't' || e == 'l' ? 1 : e == 'p' ? 2 : e == 'f' ? 3 : 4, x, y); }
static char animo() { return cuenta("p") ? 'p' : cuenta("f") ? 'f' : cuenta("t") ? 't' : cuenta("w") ? 'w' : 'q'; }
static void boton(int x, int y, int w, int h, const char* t, uint16_t f, uint16_t c, bool hueco = false, uint16_t bajo = 0) {
    if (toca(x, y, w, h)) { f = mezcla(f, hueco ? bajo : c, 9); if (hueco) bajo = mezcla(bajo, c, 6); }
    rect(x, y, w, h, f); if (hueco) rect(x + 2, y + 2, w - 4, h - 4, bajo);
    letraC(F18, x + w / 2, y + h / 2 + 6, t, c);
}
static int varia = 0, variaFija = -1;               // cuál de las 5 animaciones del estado toca; fija: solo para probar por serie
static void variar(char e) {                        // otra al cambiar de estado y cada 30 s (en la galería, cada 3)
    static char de = 0; static uint32_t t = 0;
    if (!fy && (e != de || tc - t >= (vista == ANIMA ? 3000u : 30000u))) { varia = (varia + 2) % 5; de = e; t = tc; }
    if (variaFija >= 0) varia = variaFija;
}
static const Sprite& cuerpo(char e, bool g) {       // g: grande, con sus variantes
    if (g) variar(e);
    switch (e) {
        case 'w': return g ? *V_TRABAJA[varia] : S_TRABAJA; case 't': case 'l': return g ? *V_TERMINO[varia] : S_TERMINO;
        case 'p': return g ? *V_PERMISO[varia] : S_PERMISO; case 'f': return g ? *V_FALLO[varia] : S_FALLO; default: return g ? *V_CALMA[varia] : S_CALMA;
    }
}
static int cuadro(const Sprite& s) { return tc / s.ms; }
static uint16_t halo(char e) { return e == 't' ? H_ACE : e == 'p' ? H_NAR : e == 'f' ? H_ROJ : e == 'w' ? H_AZU : H_NOC; }
static void sombra(float cx, float cy, float r, uint16_t bg, uint16_t c) {      // borde difuminado: sombra, o resplandor sobre fondo oscuro
    for (int i = 5; i; i--) circulo(cx, cy, r + i * 2, mezcla(bg, c, (6 - i) * 2));
}
static void tsuki(char e, int cx, int cy, int r, uint16_t bg) { sombra(cx, cy, r, bg, bg == FONDO ? halo(e) : TINTA); circulo(cx, cy, r, halo(e)); const Sprite& s = cuerpo(e, false); sprite(s, cuadro(s), cx - s.w / 2, cy - s.h / 2 + (e == 'q' ? 0 : 2)); }
static void coloresAviso(char k, uint16_t& f, uint16_t& c) { f = k == 'p' ? NARANJA : k == 'f' ? ROJO : ACENTO; c = k == 'f' ? BLANCO : TINTA; }
static const char* palabra(char k) { return k == 'p' ? "Te necesita" : k == 'f' ? "Falló" : "Terminó"; }

static const int HD = 36;                           // alto del encabezado
static void encabezado(const char* titulo) {
    char b[48], h[8];
    rect(0, 0, 320, HD, FONDO); cara(animo(), 4, 5);
    letra(F18, 48, 16, titulo, BLANCO);
    if (!d.conectado) strlcpy(b, d.wifi ? "Buscando la PC" : "Buscando el WiFi", sizeof b);
    else if (d.h5 >= 0) snprintf(b, sizeof b, "%d trabajando · cuota %d%%", cuenta("w"), d.h5);
    else snprintf(b, sizeof b, "%d trabajando", cuenta("w"));
    letra(F13, 48, 30, b, d.conectado ? TENUE : NARANJA);
    horaTexto(h, 8, "%H:%M", time(nullptr)); letraD(F16, 314, 24, h, BLANCO);
    if (!d.conectado) corre(0, 33, 320, 3, NARANJA, GRISO);
}
static const int YT = 204;                          // donde empiezan las pestañas
static void pestanas(int act) {
    static const char* N[3] = {"Sesiones", "Cuota", "Placa"};
    rect(0, YT, 320, 240 - YT, GRISO);
    for (int i = 0; i < 3; i++) {
        int x = i * 107; if (i == act) rect(x, YT, 107, 36, BLANCO); else if (toca(x, YT, 107, 36)) rect(x, YT, 107, 36, mezcla(GRISO, BLANCO, 6));
        letraC(F16, x + 53, YT + 24, N[i], i == act ? TINTA : BLANCO);
    }
}

// ───────────── pantallas ─────────────
// ── arranque: Tsuki enchufa un cable al WiFi y el otro a la PC, y celebra cuando llegan las sesiones
static int etapa = 0; static uint32_t tEtapa = 0;   // 0 busca el WiFi, 1 la PC, 2 las sesiones, 3 lista
static bool cargaLista() { return etapa == 3 && millis() - tEtapa > 1500; }
static void cable(float x0, float y0, float x1, float y1, float x2, float y2) {      // curva de tres puntos, con borde
    for (int v = 0; v < 2; v++) for (int i = 0; i <= 48; i++) { float t = i / 48.f, u = 1 - t; circulo(u * u * x0 + 2 * u * t * x1 + t * t * x2, u * u * y0 + 2 * u * t * y1 + t * t * y2, v ? 2.6f : 4.2f, v ? col(0xA06BFF) : col(0x4A1A10)); }
}
static void enchufe(float x, int y, int s) {        // la punta mira hacia s; x: donde terminan las patitas
    const uint16_t n = col(0x4A1A10); float a = s < 0 ? x : x - 8;
    rect(a, y - 5, 8, 3, TENUE); rect(a, y + 2, 8, 3, TENUE); a = s < 0 ? x + 7 : x - 23; rect(a, y - 9, 16, 18, n); rect(a + 2, y - 7, 12, 14, BLANCO);
}
static void chispas(int x, int y, float t) {        // al enchufar
    if (t <= 0 || t >= 1) return;
    for (int i = 0; i < 7; i++) { float a = i * .9f + .3f, r = 8 + 24 * sal(t); circulo(x + r * cosf(a), y + r * sinf(a), 3.4f * (1 - t), i & 1 ? BLANCO : col(0xFFD04A)); }
}
static void pCarga() {
    if (!fy) { int m = d.datos ? 3 : min<int>(d.paso, 2); if (!tEtapa) tEtapa = tc; if (etapa < m && tc - tEtapa > 750) { etapa++; tEtapa = tc; } }
    float u = (tc - tEtapa) / 1000.f, vai = sinf(tc / 190.f); const int Y = 150; bool wifi = etapa > 0, pc = etapa > 1, fin = etapa == 3;
    fondo(AZUL); if (fin) circulo(160, 110, 240 * sal(tr(u, 0, .4f)), ACENTO);
    circulo(160, 104, 88, fin ? H_ACE : H_AZU);
    // el WiFi, a la izquierda: las ondas se encienden una por una mientras busca
    uint16_t caja = col(0x101418), on = col(0x35F0C0), no = col(0x6F87A8);
    for (int k = 0; k < 3; k++) {
        bool l = wifi || (int)(tc / 260) % 4 > k; float r = 7 + k * 8; uint16_t c = l ? wifi ? fin ? TINTA : on : BLANCO : mezcla(AZUL, BLANCO, 9);
        for (int i = -5; i <= 5; i++) { float a = i * .155f; circulo(32 + r * sinf(a), 122 - r * cosf(a), 1.9f, c); }
    }
    circulo(32, 122, 3, wifi ? fin ? TINTA : on : BLANCO);
    rect(6, 134, 52, 32, caja); for (int k = 0; k < 3; k++) circulo(16 + k * 10, 150, 2.6f, wifi || (int)(tc / 200) % 3 == k ? on : no); rect(54, 143, 6, 14, TENUE);
    // la PC, a la derecha
    rect(264, 118, 52, 40, caja); rect(268, 122, 44, 32, pc ? on : mezcla(caja, BLANCO, etapa == 1 && (tc / 350) & 1 ? 9 : 5)); rect(284, 158, 12, 6, caja); rect(274, 164, 32, 4, caja); rect(260, 143, 6, 14, TENUE);
    if (pc) for (int j = max(fy, 128), f = min(fy + FH, 148); j < f; j++) { int q = j - 128; if (q >= 9) tramo(278 + (q - 9), 285 + (q - 9) * .9f, j, TINTA); tramo(301 - q * .75f, 307 - q * .75f, j, TINTA); }
    letraC(F16, 32, 183, "WiFi", fin ? TINTA : BLANCO); letraC(F16, 290, 183, "PC", fin ? TINTA : BLANCO);
    if (fin) {
        cable(60, Y, 100, 206, 160, 190); cable(160, 190, 220, 206, 260, Y);
        const Sprite& s = S_TERMINO_G; sprite(s, cuadro(s), 160 - s.w / 2, 196 - s.h);
        letraC(F24, 160, 226, "¡Todo listo!", TINTA); return;
    }
    float gi = wifi ? 15 * (1 - sal(tr(u + (etapa > 1 ? 9 : 0), 0, .16f))) : 15 + 5 * vai, gd = pc ? 15 * (1 - sal(tr(u, 0, .16f))) : etapa ? 15 + 5 * vai : 17;
    cable(80 + gi, Y, 92, Y + 2, 108, Y); cable(212, Y, 228, Y + 2, 240 - gd, Y); enchufe(60 + gi, Y, -1); enchufe(260 - gd, Y, 1);
    const Sprite& s = S_CONECTA_G; sprite(s, (etapa ? 3 : 0) + (int)(1.5f + 1.4f * vai), 160 - s.w / 2, 196 - s.h);      // el tramo del medio y las patitas que lo agarran vienen en el dibujo
    for (int k = 0; k < 3; k++) {                   // por el cable ya enchufado corre la señal
        float t = fmodf(tc / 900.f + k / 3.f, 1), v = 1 - t; if (!wifi) break;
        circulo(v * v * 106 + 2 * v * t * 160 + t * t * 214, v * v * Y + 2 * v * t * 216 + t * t * Y, 2.2f, BLANCO);
    }
    if (etapa == 1) chispas(60, Y, u / .6f); if (etapa == 2) chispas(260, Y, u / .6f);
    static const char* T[3] = {"Buscando el WiFi", "Buscando la PC", "Trayendo las sesiones"}; static const char* A[3] = {"No encuentro la red. ¿Está encendido el router?", "¿Está encendida la PC?", "Está tardando más de lo normal"};
    bool tarda = tc - max(tVista, tEtapa) > 12000; letraC(F20, 160, tarda ? 216 : 224, T[etapa], BLANCO); if (tarda) letraC(F13, 160, 233, A[etapa], BLANCO);
}
// ── pantalla principal: Tsuki, sentada sobre la sesión, cuenta en un globo lo que hace Claude
static char fingir = 0;                             // solo para probar por serie: estado que muestra la principal
static const int YP0 = 188;                         // donde empieza la sesión
// Qué sesión va: la que espera un permiso; si no, las que trabajan (se turnan cada 6 s); luego lo que falta leer; al final la más reciente
static int sesionPrincipal(int& nw, int& k) {
    int w[16], t = -1, u = -1; nw = k = 0;
    for (int i = 0; i < d.n; i++) {
        char e = d.s[i].estado; if (e == 'p') return i;
        if (e == 'w') w[nw++] = i;
        if (strchr("tf", e) && (t < 0 || d.s[i].desde > d.s[t].desde)) t = i;
        if (u < 0 || d.s[i].desde > d.s[u].desde) u = i;
    }
    if (fingir == 'u') nw = 0;
    if (nw) { k = tc / 6000 % nw; return w[k]; }
    return t >= 0 ? t : u;
}
// Parte un texto y lo recorta con "..." si pasa de n renglones. Lo recuerda hasta que cambie: se llama en cada franja
struct Parrafo {
    String de, v; int nm = 0; std::vector<Renglon> l;
    int poner(const Fuente& f, const String& t, int w, int n) {
        if (t == de && n == nm) return l.size();
        de = v = t; nm = n; for (size_t i = 0; i < v.length(); i++) if (v[i] == '\n') v[i] = ' ';
        partir(f, v, w, l);
        while ((int)l.size() > n) { int q = l[n - 1].o + l[n - 1].n - 4; while (q > 0 && ((v[q] & 0xC0) == 0x80 || v[q - 1] == ' ')) q--; v = v.substring(0, q) + "..."; partir(f, v, w, l); }
        return l.size();
    }
};
// Lo que dice Tsuki: un rótulo de color, la frase y, bajo una raya, lo que se le pidió
static void globo(int x, int y, int w, int pico, const char* rot, uint16_t rc, const Fuente& f, const String& t, const String& pie) {
    static Parrafo a, b; const int R = 9; int n = a.poner(f, t, w - 18, 3), m = b.poner(F13, pie, w - 18, n > 2 ? 2 : 3), h = 30 + 20 * n + (m ? 11 + 15 * m : 0);
    for (int i = 0; i < 4; i++) circulo(i & 1 ? x + w - R : x + R, (i & 2 ? y + h - R : y + R) - .5f, R, BLANCO);
    rect(x + R, y, w - 2 * R, h, BLANCO); rect(x, y + R, w, h - 2 * R, BLANCO); pico = min(pico, h - 24);
    for (int j = max(fy, y + pico), z = min(fy + FH, y + pico + 14); j < z; j++) { int q = j - y - pico; tramo(x + w - 1, x + w + (q < 5 ? q * 2.4f : (14 - q) * 1.33f), j, BLANCO); }
    letra(F13, x + 9, y + 19, rot, rc, w - 18);
    for (int i = 0; i < n; i++) letraR(f, x + 9, y + 38 + i * 20, a.v, a.l[i], TINTA);
    if (!m) return;
    y += 28 + 20 * n; rect(x + 9, y, w - 18, 1, TENUE); uint16_t g = mezcla(TINTA, BLANCO, 9);
    for (int i = 0; i < m; i++) letraR(F13, x + 9, y + 16 + i * 15, b.v, b.l[i], g);
    if (!strncmp(b.v.c_str(), "Le pediste:", 11)) letra(F13, x + 9, y + 16, "Le pediste:", TINTA);
}
static int sinLeer() { int t = -1; for (int i = 0; i < d.n; i++) if (strchr("tf", d.s[i].estado) && (t < 0 || d.s[i].desde > d.s[t].desde)) t = i; return t; }
// Contadores de abajo a la derecha, solo los que dicen algo: te esperan o trabajan, y sin leer
static int contadores(Contador* k, char e) {
    if (e == 'd') return 0;                         // sin conexión, las cuentas ya no son de fiar
    int p = cuenta("p"), w = cuenta("w"), l = cuenta("tf"), n = 0;
    if (p > 1 || (p && e != 'p')) k[n++] = {p, p == 1 ? "espera" : "esperan", NARANJA, TINTA};
    else if (w > 1 || (w && e != 'w')) k[n++] = {w, w == 1 ? "trabaja" : "trabajan", e == 'w' ? GRISO : AZUL, BLANCO};
    if (l) k[n++] = {l, "sin leer", ACENTO, TINTA};
    return n;
}
static char estadoPrincipal(const Aviso* p, const Sesion* s) {
    char e = p ? p->tipo : !d.conectado ? 'd' : !s ? 'q' : s->estado;      // d: sin conexión
    if (!p && strchr("tf", e)) e = 'q';             // la fiesta (o el susto) dura lo que dure el aviso; después queda como "sin leer"
    if (fingir) e = fingir;
    return strchr("ptfwd", e) ? e : 'q';
}
static void pReposo() {
    static const char* DIA[] = {"Domingo", "Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado"};
    static const char* DI[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
    static const char* MES[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"};
    char b[160], h[8]; time_t t = time(nullptr); tm x; localtime_r(&t, &x); horaTexto(h, 8, "%H:%M", t);
    int nw, k, i = sesionPrincipal(nw, k); const Aviso* p = cola.empty() ? nullptr : &cola[0]; const Sesion* s = i < 0 ? nullptr : &d.s[i];
    if (p) s = buscar(p->id);
    char e = estadoPrincipal(p, s); bool nuevo = e == 'q' && s && strchr("tf", s->estado); int sl = cuenta("tf");
    uint16_t f = FONDO, c = BLANCO, c2 = TENUE; if (strchr("ptf", e)) { coloresAviso(e, f, c); c2 = c; }
    fondo(f); int cx = e == 'q' ? 233 : e == 't' ? 246 : 242; circulo(cx, 108, 80, halo(e));
    if (e == 'q') { snprintf(b, sizeof b, "%s %d de %s", DIA[x.tm_wday], x.tm_mday, MES[x.tm_mon]); letra(F13, 12, 20, b, c2); letra(F60, 10, 74, h, c); }      // sin nada que contar, manda el reloj
    else { letra(F24, 12, 28, h, c); snprintf(b, sizeof b, "%s %d %.3s", DI[x.tm_wday], x.tm_mday, MES[x.tm_mon]); letra(F13, 20 + ancho(F24, h), 28, b, c2); }
    const Sprite& g = e == 'd' ? S_CONECTA_G : cuerpo(e, true); float vai = sinf(tc / 260.f);
    if (e == 'd') { cable(cx + 52, 144, cx + 70, 146, 330, 140); cable(168 + 4 * vai, 144, 178, 146, cx - 52, 144); enchufe(148 + 4 * vai, 144, -1); }      // desenchufado, buscando dónde va
    sprite(g, e == 'd' ? (int)(1.5f + 1.4f * vai) : cuadro(g), cx - g.w / 2, 190 - g.h);
    // lo que cuenta Tsuki
    const char* a = hace(p ? p->hora : s ? s->desde : 0); bool ya = !strcmp(a, "ahora"); String pie, q;
    if (s && s->pedido[0]) { pie = "Le pediste: "; pie += s->pedido; }
    const char* m = p ? p->texto.c_str() : !s ? "" : strchr("wp", e) ? s->accion : s->ultimo;
    if (e == 'd') globo(10, 40, 150, 40, "Sin conexión", ROJO, F18, d.wifi ? "No encuentro la PC" : "No encuentro el WiFi", "Sigo intentando");
    else if (e == 'q') { if (sl) { q = "Te falta leer "; q += sl; } else q = "Aquí sigo por si algo pasa"; globo(10, 88, 138, 14, "Todo tranquilo", mezcla(TINTA, BLANCO, 9), F16, q, ""); }
    else {
        if (e == 'w') snprintf(b, sizeof b, ya ? "Empezó ahora" : "Trabajando, %s", a);
        else if (e == 'p') { strcpy(b, "Necesita tu permiso"); pie = ya ? "Está detenida. " : String("Detenida hace ") + a + ". "; pie += "Toca para verla"; }
        else if (e == 'f') snprintf(b, sizeof b, ya ? "Acaba de fallar" : "Falló hace %s", a);
        else if (ya && p && p->turno >= 60) snprintf(b, sizeof b, "Terminó en %u min", (unsigned)p->turno / 60); else snprintf(b, sizeof b, ya ? "Acaba de terminar" : "Terminó hace %s", a);
        globo(10, 40, 150, 62, b, e == 'w' ? AZUL : e == 'p' ? col(0xA84A0A) : e == 'f' ? ROJO : col(0x12756A), F18, m[0] ? m : e == 'w' ? "Pensando" : e == 'p' ? "Quiere seguir" : e == 'f' ? "Se cortó el turno" : "Ya está listo", pie);
    }
    // abajo: de qué sesión habla y cuántas más hay
    Contador ks[2]; int n = contadores(ks, e), lim = 320 - n * 54; uint16_t pf = e == 'w' ? AZUL : e == 'q' ? GRISO : TINTA; const int AP0 = 240 - YP0;
    rect(0, YP0, 320, AP0, TINTA); rect(0, YP0, lim, AP0, toca(0, 36, lim, 204) ? mezcla(pf, BLANCO, 6) : pf);
    for (int j = 0; j < n; j++) {
        int X = lim + 2 + j * 54; snprintf(b, sizeof b, "%d", ks[j].n); rect(X, YP0, 52, AP0, toca(X, YP0, 52, AP0) ? mezcla(ks[j].f, ks[j].c, 8) : ks[j].f);
        letraC(F24, X + 26, YP0 + 26, b, ks[j].c); letraC(F13, X + 26, YP0 + 43, ks[j].t, ks[j].c);
    }
    if (e == 'd') { letra(F18, 12, YP0 + 23, d.wifi ? "¿Está encendida la PC?" : "¿Está encendido el router?", BLANCO, 296); letra(F13, 12, YP0 + 41, "Me conecto sola en cuanto aparezca", TENUE, 296); return; }
    if (!p && !s) { letra(F18, 12, YP0 + 31, "No hay sesiones recientes", BLANCO, lim - 20); return; }
    letra(F18, 12, YP0 + 23, p ? p->titulo : s->titulo, BLANCO, lim - 20); b[0] = 0;
    if (nuevo) snprintf(b, sizeof b, ya ? "%s ahora" : "%s hace %s", palabra(s->estado), a); else if (e == 'q') snprintf(b, sizeof b, ya ? "La última, ahora" : "La última, hace %s", a);
    else if (s && s->pct >= 75) snprintf(b, sizeof b, "Contexto casi lleno: %d%%", s->pct); else if (d.h5 >= 0) snprintf(b, sizeof b, "Cuota %d%%", d.h5); else if (s) strlcpy(b, s->proyecto, sizeof b);
    letra(F13, 12, YP0 + 41, b, e == 'w' ? BLANCO : nuevo ? s->estado == 'f' ? NARANJA : ACENTO : TENUE, lim - 20);
}
static const int FILA = 42;                         // caben 4 justas
static void pLista() {
    char b[110]; fondo(FONDO);
    if (!d.n) { tsuki('q', 160, 104, 50, FONDO); letraC(F16, 160, 180, "No hay sesiones recientes", TENUE); }
    int y0 = HD - (int)lroundf(rLista.y);
    for (int i = 0; i < d.n; i++) {
        const Sesion& s = d.s[i]; int y = y0 + i * FILA;
        if (y >= fy + FH || y + FILA <= fy) continue;
        bool lleno = strchr("ptf", s.estado);
        uint16_t f = FONDO, c = BLANCO; if (lleno) coloresAviso(s.estado, f, c);
        if (toca(0, y, 320, FILA) && dedo.y0 >= HD && dedo.y0 < YT) f = mezcla(f, lleno ? c : BLANCO, 5);
        rect(0, y, 320, FILA, f); rect(0, y + FILA - 1, 320, 1, lleno ? mezcla(f, c, 8) : GRISO);
        icono(s.estado, 7, y + 12, lleno ? c : s.estado == 'w' ? CELESTE : TENUE);
        if (s.fija) estrella(30, y + 7, lleno ? c : NARANJA);
        letra(F16, s.fija ? 45 : 30, y + 17, s.titulo, c, s.fija ? 269 : 284); subtitulo(s, b, sizeof b); letra(F13, 30, y + 33, b, lleno ? c : s.estado == 'w' ? CELESTE : TENUE, 220);
        if (s.ctx) { snprintf(b, sizeof b, "%uk", (unsigned)s.ctx / 1000); letraD(F13, 314, y + 32, b, lleno ? c : TENUE); barra(260, y + 36, 54, 3, s.pct, lleno ? c : s.pct >= 70 ? NARANJA : CELESTE, lleno ? mezcla(f, c, 9) : GRISO); }
    }
    rLista.barra(HD);
    int e = cuenta("p"), l = cuenta("tf"); if (e) snprintf(b, sizeof b, e == 1 ? "%d te espera" : "%d te esperan", e); else if (l) snprintf(b, sizeof b, "%d sin leer", l); else strcpy(b, "Sesiones");
    encabezado(b); pestanas(0);
}

// ── conversación: mensajes en RAM, con sus renglones ya partidos
struct Burbuja { Mensaje m; std::vector<Renglon> l; bool rotulo; int alto; };
static std::vector<Burbuja> chat;
static char chatId[37] = "", cDesde[32] = "", cHasta[32] = "";
static bool chatMas = false, chatListo = false; static uint32_t chatPide = 0, chatFin = 0; static size_t chatLetras = 0;
static const Pregunta* preguntaDe(const char* id) { for (int i = 0; i < d.npreg; i++) if (!strcmp(d.preg[i].id, id)) return &d.preg[i]; return nullptr; }
static uint32_t tRap = 0, tResponder = 0;           // cuándo se mandó una consulta; y si se espera que Claude pregunte con opciones
static int altoBarra() { const Sesion* s = buscar(sel); return s && (preguntaDe(sel) || s->responde || (tRap && millis() - tRap < 6000)) ? 36 : 0; }
static const int YC = HD;                           // inicio de la conversación
static const struct { const Fuente* f; int ar; const char* n; } TAM[4] = {{&F13, 15, "Chica"}, {&F16, 18, "Normal"}, {&F20, 23, "Grande"}, {&F24, 27, "Enorme"}};
static int AR = 18; static const Fuente* FC = &F16; // letra del chat y alto de su renglón
static void ponerLetra() { letraChat &= 3; FC = TAM[letraChat].f; AR = TAM[letraChat].ar; }
static void pedirChat(char modo) {
    if (chatPide && millis() - chatPide < 7000) return;
    char k[34]; snprintf(k, sizeof k, "%c%s", modo, modo == '<' ? cDesde : cHasta); if (modo == 'i') k[0] = 0;
    chatPide = millis(); enviar("chat", sel, k);
}
// La RAM que sirve para datos: ESP.getFreeHeap() cuenta también la de instrucciones y engaña
static size_t ramLibre() { return heap_caps_get_free_size(MALLOC_CAP_8BIT); }
static int altoIm(const Mensaje& m) { int h = 0; for (auto& i : m.im) h = max<int>(h, i.h); return h; }
static void medirChat() {
    int y = chatMas ? 24 : 4;
    for (size_t i = 0; i < chat.size(); i++) {
        Burbuja& b = chat[i]; b.rotulo = !i || chat[i - 1].m.mio != b.m.mio || b.m.hora - chat[i - 1].m.hora > 600;
        int p = 0; for (auto& r : b.l) p += r.p;
        b.alto = (b.rotulo ? 18 : 3) + b.l.size() * AR + p * 4 + (b.m.im.empty() ? 0 : altoIm(b.m) + 6) + (b.m.mio ? 11 : 7); y += b.alto;
    }
    rChat.alto = y + 3; rChat.ver = 240 - YC - altoBarra();
}
static void llegaChat(Tanda& t) {
    chatPide = 0;
    if (strcmp(t.id, sel)) return;
    bool abajo = rChat.y >= rChat.tope() - 30; int antes = rChat.alto;
    if (t.modo == 'i' || strcmp(chatId, t.id)) { chat.clear(); chatLetras = 0; strlcpy(chatId, t.id, 37); strlcpy(cHasta, t.hasta, 32); chatMas = false; t.modo = 'i'; }
    std::vector<Burbuja> n;
    for (auto& m : t.m) { Burbuja b; b.m = std::move(m); partir(*FC, b.m.x, 307, b.l); chatLetras += b.m.x.length(); n.push_back(std::move(b)); }
    if (t.modo != 'n') { if (t.desde[0]) strlcpy(cDesde, t.desde, 32); chatMas = t.mas && chatLetras < 16000 && ramLibre() > 34000; }
    else if (t.hasta[0]) strlcpy(cHasta, t.hasta, 32);
    chat.insert(t.modo == 'a' ? chat.begin() : chat.end(), std::make_move_iterator(n.begin()), std::make_move_iterator(n.end()));
    medirChat(); chatListo = true;
    if (t.modo == 'a') rChat.y += rChat.alto - antes; else if (t.modo == 'i' || abajo) { rChat.y = rChat.tope(); rChat.v = 0; }
    while (chat.size() > 2 && chatLetras > 20000) { int h = chat[0].alto; chatLetras -= chat[0].m.x.length(); chat.erase(chat.begin()); medirChat(); rChat.y = max(0.f, rChat.y - h); chatMas = false; }
}
// ── miniaturas: las últimas vistas quedan en RAM; el resto se vuelve a pedir a la PC (tarda décimas)
struct Mini { uint8_t* p; int n; uint32_t uso; };
static std::vector<Mini> minis;
static char miniPide[32] = ""; static uint32_t tMini = 0;
static const int MINIS = 27000;                     // bytes de miniaturas en RAM
static int yIm(const struct Burbuja& b, int y) { return y + b.alto - (b.m.mio ? 11 : 7) - altoIm(b.m); }
static struct Mini* buscarMini(const char* k) { for (auto& m : minis) if (m.p[3] == strlen(k) && !memcmp(m.p + 4, k, m.p[3])) return &m; return nullptr; }
static bool esVideo(const Img& i) { int n = strlen(i.k); return n && i.k[n - 1] == 'v'; }
static void flechaVer(int x, int y, int r) {        // botón de reproducir
    circulo(x, y, r, FONDO); int h = r * .55f;
    for (int j = -h; j <= h; j++) if (y + j >= fy && y + j < fy + FH) tramo(x - r * .3f, x - r * .3f + r * .9f * (1 - fabsf(j) / (h + .5f)), y + j, BLANCO);
}
static void miniatura(const Img& i, int x, int y) {
    if (y >= fy + FH || y + i.h <= fy) return;
    Mini* m = buscarMini(i.k);
    if (!m) {
        rect(x, y, i.w, i.h, mezcla(GRISO, BLANCO, 3)); puntos(x + i.w / 2 - 6, y + i.h / 2 + 2, TENUE);
        if (d.conectado && (!miniPide[0] || tc - tMini > 6000)) { strlcpy(miniPide, i.k, 32); tMini = tc; char b[48]; snprintf(b, sizeof b, "m|%s|%d|%d", i.k, i.w, i.h); enviar("img", sel, b); }
        return;
    }
    m->uso = tc; const uint8_t* q = m->p + 4 + m->p[3]; uint16_t pal[256]; memcpy(pal, q, 512); q += 512;
    for (int j = max(fy, y), e = min(fy + FH, y + i.h); j < e; j++) { const uint8_t* o = q + (j - y) * i.w; uint16_t* f = fb + (j - fy) * W + x; for (int k = 0; k < i.w && x + k < W; k++) f[k] = pal[o[k]]; }
    if (esVideo(i)) flechaVer(x + i.w / 2, y + i.h / 2, 13);
}
static uint16_t ajusta(uint16_t c) { return col((uint32_t)(c >> 11) * 255 / 31 << 16 | (uint32_t)(c >> 5 & 63) * 255 / 63 << 8 | (c & 31) * 255 / 31); }
static void llegaMini(uint8_t* p) {
    miniPide[0] = 0; sucio = true;
    int n = 4 + p[3] + 512 + p[1] * p[2], t = n; for (auto& m : minis) t += m.n;
    while (!minis.empty() && t > MINIS) { size_t v = 0; for (size_t i = 1; i < minis.size(); i++) if (minis[i].uso < minis[v].uso) v = i; t -= minis[v].n; free(minis[v].p); minis.erase(minis.begin() + v); }
    if (aj.sat != 100 || aj.con != 100) { uint16_t pal[256]; memcpy(pal, p + 4 + p[3], 512); for (auto& c : pal) c = ajusta(c); memcpy(p + 4 + p[3], pal, 512); }
    if (ramLibre() < 20000) while (minis.size() > 0) { free(minis.back().p); minis.pop_back(); }      // que no falte para la red
    minis.push_back({p, n, tc});
}
static void soltarMinis() { for (auto& m : minis) free(m.p); minis.clear(); miniPide[0] = 0; }

// ── imagen a pantalla completa: la PC recorta la original según el acercamiento y manda 320x240 listos
static Img foto; static int fz = 1; static float fx = .5f, fy0 = .5f; static uint8_t fn = 0; static bool fLista = false; static uint32_t tFoto = 0;
static void limitar() {
    float k = min(320.f / foto.w, 240.f / foto.h) * fz, a = 160 / (foto.w * k), b = 120 / (foto.h * k);
    fx = a >= .5f ? .5f : constrain(fx, a, 1 - a); fy0 = b >= .5f ? .5f : constrain(fy0, b, 1 - b);
}
static uint16_t vT = 0, vDur = 0; static uint8_t vQuieto = 0;    // video: décimas de segundo; vQuieto 1 = acabó, 2 = en pausa
static void pedirFoto() {
    char b[72]; if (esVideo(foto)) { snprintf(b, sizeof b, "v|%s|%d|%d|%d|%d|%d", foto.k, ++fn, vT, aj.sat, aj.con, vQuieto == 2); tFoto = millis(); enviar("img", sel, b); return; }
    limitar(); snprintf(b, sizeof b, "g|%s|%d|%d|%d|%d", foto.k, fz, (int)(fx * 1000), (int)(fy0 * 1000), ++fn); tFoto = millis(); enviar("img", sel, b); }
static void mandos();
static bool tocarFoto(int x, int y) {               // ¿hay una miniatura bajo el dedo?
    int t = YC - (int)rChat.y + (chatMas ? 24 : 4);
    for (auto& q : chat) {
        int a = yIm(q, t), b = 6;
        for (auto& i : q.m.im) { if (x >= b && x < b + i.w && y >= a && y < a + i.h) { foto = i; fz = 1; fx = fy0 = .5f; fLista = false; vT = vDur = vQuieto = 0; pedirFoto(); ir(IMAGEN); return true; } b += i.w + 6; }
        t += q.alto;
    }
    return false;
}
static void mandos() {                              // encima de la foto
    if (fy >= 48 && fy < 192) return;
    char b[8]; circulo(20, 20, 15, FONDO); trazo(15, 15, 25, 25, 3, BLANCO); trazo(25, 15, 15, 25, 3, BLANCO);
    if (fz > 1) { snprintf(b, 8, "%dx", fz); rect(284, 212, 36, 28, FONDO); letraC(F16, 302, 231, b, BLANCO); }
}
// ── un cuadro de video: se decodifica de a 8 renglones y cada 24 sale una franja
struct Jpeg { const uint8_t* p; size_t n; };
static void franjaVideo() {
    mandos(); if (vDur) rect(0, 236, 320, 4, GRISO), rect(0, 236, 320.f * vT / vDur, 4, ACENTO);
    if (vQuieto) flechaVer(160, 120, 30);
    if (lienzoCopia) lienzoCopia(fb);
    uint32_t h = 2166136261u, *p = (uint32_t*)fb; for (int k = 0; k < W * FH / 2; k++) h = (h ^ p[k]) * 16777619u;
    int i = fy / FH; if (h == firma[i]) { xQueueSend(libres, &fb, 0); return; }
    firma[i] = h; Envio e = {fb, (int16_t)fy}; xQueueSend(listas, &e, portMAX_DELAY);
}
static UINT leeJpeg(JDEC* j, BYTE* b, UINT n) { Jpeg* s = (Jpeg*)j->device; n = min<size_t>(n, s->n); if (b) memcpy(b, s->p, n); s->p += n; s->n -= n; return n; }
static UINT bloqueJpeg(JDEC*, void* m, JRECT* r) {
    if (r->top >= fy + FH) { int y = fy + FH; franjaVideo(); xQueueReceive(libres, &fb, portMAX_DELAY); fy = y; }
    const uint8_t* s = (const uint8_t*)m;
    for (int y = r->top; y <= r->bottom; y++) { uint16_t* f = fb + (y - fy) * W + r->left; for (int x = r->left; x <= r->right; x++, s += 3) *f++ = (s[0] & 0xF8) << 8 | (s[1] & 0xFC) << 3 | s[2] >> 3; }
    return 1;
}
static bool cuadroVideo(const uint8_t* p, size_t n) {
    static uint8_t trabajo[3800] __attribute__((aligned(4))); JDEC j; Jpeg s = {p + 8, n - 8};
    vQuieto = p[2]; vT = p[4] | p[5] << 8; vDur = p[6] | p[7] << 8;
    if (jd_prepare(&j, leeJpeg, trabajo, sizeof trabajo, &s) != JDR_OK || j.width != 320 || j.height != 240 || j.msy != 1) return false;
    xQueueReceive(libres, &fb, portMAX_DELAY); fy = 0;
    bool ok = jd_decomp(&j, bloqueJpeg, 0) == JDR_OK; franjaVideo();
    while (uxQueueMessagesWaiting(libres) < NBUF) delay(1);
    return ok;
}
static uint32_t vCuadros = 0;
static uint16_t* franjaFoto = nullptr;              // franja a medio llenar; mientras exista no se puede llamar a lienzoCuadro
static bool atenderTira() {                         // dos tiras de 12 renglones llenan una franja; true si terminó la foto
    uint16_t*& buf = franjaFoto; static uint32_t tb = 0;
    const uint8_t* p = redTira;
    if (buf && (vista != IMAGEN || (!p && millis() - tb > 2000))) { xQueueSend(libres, &buf, 0); buf = nullptr; }   // se cortó
    if (!p) return false;
    tb = millis();
    if (p[0] == 'V') { bool ok = vista == IMAGEN && p[1] == fn && cuadroVideo(p, redLargo); redTira = nullptr; if (ok) { fLista = true; vCuadros++; } return ok; }
    bool fin = false;
    if (vista == IMAGEN && p[1] == fn) {
        if (!buf) xQueueReceive(libres, &buf, portMAX_DELAY);
        uint16_t* f = buf + p[2] % FH * W; memcpy(f, p + 4, W * 12 * 2);
        if (aj.sat != 100 || aj.con != 100) for (int i = 0; i < W * 12; i++) f[i] = ajusta(f[i]);
        if (p[2] % FH) {
            fb = buf; fy = p[2] - 12; buf = nullptr; mandos(); if (lienzoCopia) lienzoCopia(fb);
            Envio e = {fb, (int16_t)fy}; xQueueSend(listas, &e, portMAX_DELAY); fin = p[2] == 228;
            while (uxQueueMessagesWaiting(libres) < NBUF) delay(1);      // el táctil usa el mismo bus
        }
    }
    redTira = nullptr;
    if (fin) fLista = true;
    return fin;
}
static void pImagen() {
    fondo(FONDO);                                   // mientras llega, la miniatura estirada
    if (Mini* m = buscarMini(foto.k)) {
        int mw = m->p[1], mh = m->p[2]; float k = min(320.f / mw, 240.f / mh); int w = mw * k, h = mh * k, x0 = (320 - w) / 2, y0 = (240 - h) / 2;
        const uint8_t* q = m->p + 4 + m->p[3]; uint16_t pal[256]; memcpy(pal, q, 512); q += 512;
        for (int j = max(fy, y0); j < min(fy + FH, y0 + h); j++) { const uint8_t* o = q + min(mh - 1, (int)((j - y0) / k)) * mw; for (int i = 0; i < w; i++) fb[(j - fy) * W + x0 + i] = pal[o[min(mw - 1, (int)(i / k))]]; }
    }
    if (tc - tFoto > 12000) { rect(60, 104, 200, 32, FONDO); letraC(F16, 160, 126, esVideo(foto) ? "No llegó el video" : "No llegó la imagen", BLANCO); }
    else { rect(130, 104, 60, 32, FONDO); puntos(149, 124, BLANCO, 4); }
    mandos();
}
static void cabeceraSesion(const Sesion& s, bool datos, int a = 0) {      // a: píxeles que está subida
    char b[24]; uint16_t f = s.estado == 'w' ? AZUL : GRISO, c = BLANCO; if (strchr("ptf", s.estado)) coloresAviso(s.estado, f, c);
    if (a) rect(0, 0, 320, 3, f);                   // escondida, queda una línea con el color del estado
    if (a >= HD) return;
    rect(0, -a, 320, HD, f); if (!a && toca(0, 0, 250, HD)) rect(0, 0, 36, HD, mezcla(f, c, 6));
    for (int j = 0; j < 16; j++) if (10 + j - a >= fy && 10 + j - a < fy + FH) tramo(24 - 12 * (1 - fabsf(j - 7.5f) / 8), 24, 10 + j - a, c);
    letra(F16, 38, 16 - a, s.titulo, c, 214);
    if (!d.conectado) letra(F13, 38, 30 - a, "Reconectando", c);
    else if (s.estado == 'w') { puntos(41, 28 - a, c, 1.8f); letra(F13, 60, 30 - a, s.accion[0] ? s.accion : "Trabajando", c, 192); }
    else { snprintf(b, sizeof b, "%s, %s", nombreEstado(s.estado), hace(s.desde)); letra(F13, 38, 30 - a, b, c, 214); }
    rect(260, 3 - a, 57, 30, !a && toca(250, 0, 70, HD) ? mezcla(FONDO, BLANCO, 8) : FONDO);       // botón: datos o chat
    if (datos) letraC(F16, 288, 24 - a, "Chat", BLANCO);
    else { snprintf(b, sizeof b, "%d%%", s.pct); letraC(F16, 288, 19 - a, b, BLANCO); barra(265, 25 - a, 47, 4, s.pct, s.pct >= 70 ? NARANJA : CELESTE, GRISO); }
}
// Barra de abajo: las dos acciones más útiles ahora y una flecha con el resto.
// Devuelve 0..5 una consulta (d.rap), 6 Responder, 100+j la opción j de la tarjeta
static const int YM = 78;                           // donde empieza el menú de más opciones
static int accionBarra(const Sesion& s, const Pregunta* q, int i, const char*& t) {
    if (q && q->nop <= 2 && i < q->nop) { t = q->op[i]; return 100 + i; }
    if ((q || s.responde == 2) && !i) { t = "Responder"; return 6; }
    int k = q || s.responde == 2 ? 0 : i; t = d.rap[k]; return k;
}
static void tecla(int x, int y, int w, int h, const char* t, uint16_t f, uint16_t c) {
    rect(x, y, w, h, toca(x, y, w, h) ? mezcla(f, c, 9) : f);
    if (ancho(F16, t) <= w - 10) letraC(F16, x + w / 2, y + h / 2 + 5, t, c); else letra(F16, x + 6, y + h / 2 + 5, t, c, w - 10);
}
static void pSesion(const Sesion& s) {
    char b[24], h[8]; fondo(FONDO);
    if (!chatListo) { tsuki('w', 160, 118, 52, FONDO); letraC(F16, 160, 204, d.conectado ? "Abriendo el chat" : "Sin conexión con la PC", BLANCO); corre(100, 216, 120, 4, CELESTE, GRISO); }
    else if (chat.empty()) { tsuki('q', 160, 118, 52, FONDO); letraC(F16, 160, 204, "Todavía no hay mensajes", TENUE); }
    else {
        int y = YC - (int)lroundf(rChat.y);
        if (chatMas) { letraC(F13, 160, y + 16, "Trayendo lo anterior", TENUE); y += 24; } else y += 4;
        for (auto& q : chat) {
            if (y < fy + FH && y + q.alto > fy) {
                int k = y;
                if (q.m.mio) rect(0, k + (q.rotulo ? 0 : 2), 320, q.alto - 5, GRISO);
                if (q.rotulo) { horaTexto(h, 8, "%H:%M", q.m.hora); letra(F13, 6, k + 14, q.m.mio ? "Tú" : "Claude", q.m.mio ? CELESTE : ACENTO); letraD(F13, 314, k + 14, h, TENUE); k += 18; } else k += 3;
                k += AR - 4;
                for (auto& r : q.l) { if (r.p) k += 4; if (k - AR > fy + FH) break; letraR(*FC, 6, k, q.m.x, r, BLANCO); k += AR; }
                int x = 6; for (auto& i : q.m.im) { miniatura(i, x, yIm(q, y)); x += i.w + 6; }
            }
            y += q.alto;
        }
        rChat.barra(YC);
        if (rChat.y < rChat.tope() - 120) { int a = 212 - altoBarra(); bool t = toca(264, a - 28, 56, 56); circulo(292, a, 18, t ? BLANCO : ACENTO); for (int j = 0; j < 9; j++) if (a - 4 + j >= fy && a - 4 + j < fy + FH) tramo(284 + j * .9f, 300 - j * .9f, a - 4 + j, TINTA); }
    }
    if (altoBarra()) {                              // responder la pregunta, o consultas rápidas si está en reposo
        rect(0, 204, 320, 36, FONDO);
        const Pregunta* q = preguntaDe(sel); const char* t; int a;
        if (q && !q->tj) boton(0, 206, 320, 34, "Responder la pregunta", NARANJA, TINTA);
        else if (tRap && tc - tRap < 6000) { rect(0, 206, 320, 34, GRISO); puntos(110, 226, BLANCO); letra(F16, 132, 228, "Enviado", BLANCO); }
        else {
            for (int i = 0; i < 2; i++) { a = accionBarra(s, q, i, t); tecla(i * 136, 206, 135, 34, t, a >= 6 && !i ? NARANJA : GRISO, a >= 6 && !i ? TINTA : BLANCO); }
            uint16_t f = masOp ? BLANCO : GRISO, c = masOp ? TINTA : BLANCO; tecla(272, 206, 48, 34, "", f, c);       // flecha: más opciones
            for (int j = 0; j < 9; j++) { int y = 218 + j; float h = masOp ? 8 - j * .9f : j * .9f; if (y >= fy && y < fy + FH) tramo(296 - h, 296 + h, y, c); }
            if (masOp) { rect(0, YM - 2, 320, 206 - YM, FONDO); for (int i = 0; i < 6; i++) tecla(i % 2 * 160, YM + i / 2 * 42, 159, 41, d.rap[i], GRISO, BLANCO); }
        }
    }
    cabeceraSesion(s, false, (int)lroundf(cabY));
}
// ── pregunta de opciones: se marca y se confirma con Responder, para que un roce no conteste nada
static uint8_t marcas = 0; static int pregVista = -1; static bool pregEnviada = false; static std::vector<Renglon> pLin; static String pTxt;
static void geoPregunta(const Pregunta& p, int& y0, int& alto) {
    int v = p.n * 8 + p.i;
    if (v != pregVista) { pregVista = v; marcas = 0; pregEnviada = false; pTxt = p.q; partir(F16, pTxt, 306, pLin); }
    int n = min<int>(pLin.size(), p.nop > 3 ? 2 : 3); y0 = HD + 8 + n * 18; alto = min(48, (202 - y0) / max<int>(p.nop, 1));
}
static void pPregunta(const Sesion& s, const Pregunta& p) {
    char b[40]; int y0, a; geoPregunta(p, y0, a); fondo(FONDO);
    rect(0, 0, 320, HD, NARANJA); if (toca(0, 0, 250, HD)) rect(0, 0, 36, HD, mezcla(NARANJA, TINTA, 6));
    for (int j = 0; j < 16; j++) if (10 + j >= fy && 10 + j < fy + FH) tramo(24 - 12 * (1 - fabsf(j - 7.5f) / 8), 24, 10 + j, TINTA);
    letra(F16, 38, 16, s.titulo, TINTA, 236); snprintf(b, sizeof b, p.tot > 1 ? "Pregunta %d de %d%s" : "Pregunta%.0d%.0d%s", p.i + 1, p.tot, p.multi ? ", puedes marcar varias" : "");
    letra(F13, 38, 30, p.tot > 1 ? b : p.multi ? "Puedes marcar varias" : "Te hizo una pregunta", TINTA); cara('p', 279, 5);
    int n = min<int>(pLin.size(), p.nop > 3 ? 2 : 3);
    for (int i = 0; i < n; i++) letraR(F16, 6, HD + 17 + i * 18, pTxt, pLin[i], BLANCO);
    if ((int)pLin.size() > n) letraD(F16, 314, HD + 17 + (n - 1) * 18, "...", BLANCO);
    for (int i = 0; i < p.nop; i++) {
        int y = y0 + i * a; bool m = marcas >> i & 1; uint16_t f = m ? BLANCO : toca(0, y, 320, a) ? mezcla(GRISO, BLANCO, 9) : GRISO, c = m ? TINTA : BLANCO;
        rect(0, y, 320, a - 2, f); bool dos = a >= 40 && p.de[i][0];
        if (m) icono('t', 8, y + a / 2 - 9, TINTA); else { circulo(16, y + a / 2 - 1, 6, TENUE); circulo(16, y + a / 2 - 1, 4, f); }
        letra(F16, 32, y + (dos ? 18 : a / 2 + 4), p.op[i], c, 282); if (dos) letra(F13, 32, y + 34, p.de[i], m ? TINTA : TENUE, 282);
    }
    if (pregEnviada) { rect(0, 204, 320, 36, ACENTO); letraC(F18, 160, 228, "Enviada", TINTA); }
    else boton(0, 204, 320, 36, "Responder", marcas ? NARANJA : GRISO, marcas ? TINTA : mezcla(GRISO, BLANCO, 14));
}
static void pDatos(const Sesion& s) {
    char b[72]; fondo(FONDO); cabeceraSesion(s, true);
    snprintf(b, sizeof b, "%d%%", s.pct); letra(F36, 8, 80, b, BLANCO);
    letraD(F16, 312, 63, "Contexto usado", BLANCO); snprintf(b, sizeof b, "%uk tokens", (unsigned)s.ctx / 1000); letraD(F13, 312, 80, b, TENUE);
    barra(8, 90, 304, 10, s.pct, s.pct >= 70 ? NARANJA : CELESTE, GRISO);
    static const char* N[6] = {"Proyecto", "Modelo", "Equipo", "Último turno", "Tamaño del chat", "Actividad"};
    for (int i = 0; i < 6; i++) {
        int x = (const int[]){8, 130, 228}[i % 3], y = 120 + i / 3 * 38; const char* v = b;
        if (i == 0) v = s.proyecto; else if (i == 1) v = s.modelo; else if (i == 2) v = s.equipo;
        else if (i == 3) v = s.turno ? duracion(s.turno) : "-"; else if (i == 4) snprintf(b, sizeof b, s.mb < 10 ? "%.1f MB" : "%.0f MB", s.mb); else v = hace(s.desde);
        letra(F13, x, y, N[i], TENUE); letra(F16, x, y + 17, v, BLANCO, i % 3 == 0 ? 116 : 90);
    }
    boton(0, 192, 159, 48, "Leer chat", BLANCO, TINTA); boton(161, 192, 159, 48, s.muda ? "Activar avisos" : "Silenciar", GRISO, BLANCO);
}
static void pCuota() {
    char b[40], h[24]; fondo(FONDO); encabezado("Cuota");
    if (d.h5 < 0 && d.d7 < 0) { tsuki('q', 160, 100, 48, FONDO); letraC(F16, 160, 172, "Aún no llega la cuota", BLANCO); letraC(F13, 160, 189, "Aparece cuando Claude responde en una terminal", TENUE); }
    for (int i = 0; i < 2; i++) {
        int p = i ? d.d7 : d.h5, y = 46 + i * 78; if (p < 0 && d.h5 < 0 && d.d7 < 0) continue;
        if (p < 0) { letra(F36, 8, y + 32, "-", TENUE); letraD(F16, 312, y + 15, i ? "Semana" : "Ventana de 5 horas", BLANCO); letraD(F13, 312, y + 32, "sin dato desde el último reinicio", TENUE); rect(8, y + 42, 304, 14, GRISO); continue; }
        snprintf(b, sizeof b, "%d%%", p); letra(F36, 8, y + 32, b, BLANCO); letraD(F16, 312, y + 15, i ? "Semana" : "Ventana de 5 horas", BLANCO);
        horaTexto(h, sizeof h, i ? "%d/%m a las %H:%M" : "%H:%M", i ? d.r7 : d.r5); snprintf(b, sizeof b, i ? "se reinicia el %s" : "se reinicia a las %s", h); letraD(F13, 312, y + 32, b, TENUE);
        barra(8, y + 42, 304, 14, p, p >= 90 ? ROJO : p >= 70 ? NARANJA : i ? CELESTE : ACENTO, GRISO);
    }
    pestanas(1);
}
static const int YP = 93, AP = 37;                  // ajustes: 3 x 3
static void pPlaca() {
    char b[40]; fondo(FONDO); encabezado("Placa");
    for (int i = 0; i < min(d.neq, 2); i++) {
        int y = HD + i * 27, n = 0; for (int k = 0; k < d.n; k++) n += !strcmp(d.s[k].equipo, d.eq[i].n);
        circulo(16, y + 13, 4, d.eq[i].ok && d.conectado ? ACENTO : NARANJA); letra(F16, 30, y + 19, d.eq[i].n, BLANCO);
        if (!d.eq[i].ok || !d.conectado) strcpy(b, "sin conexión"); else snprintf(b, sizeof b, n == 1 ? "%d sesión reciente" : "%d sesiones recientes", n);
        letraD(F16, 312, y + 19, b, d.eq[i].ok && d.conectado ? TENUE : NARANJA);
    }
    static const char* BRI[3] = {"Auto", "Alto", "Bajo"};
    static const char *VOL[4] = {"No", "Bajo", "Medio", "Alto"}, *LUZ[3] = {"No", "Avisos", "Todo"};
    const char* N[9] = {"Volumen", "Sonidos", "Toques", "Luces", "Letra del chat", "Brillo", "Color", "Animaciones", "Aviso"};
    const char* V[9] = {VOL[volumen], PAQUETES[timbre].n, toques ? "Sí" : "No", LUZ[luces], TAM[letraChat].n, BRI[brillo], "Ajustar", "Ver", "Probar"};
    for (int i = 0; i < 9; i++) {
        int x = i % 3 * 107, y = YP + i / 3 * AP; rect(x, y, 106, AP - 1, toca(x, y, 106, AP - 1) ? mezcla(GRISO, BLANCO, 7) : GRISO);
        letra(F13, x + 8, y + 14, N[i], TENUE); letra(F16, x + 8, y + 31, V[i], BLANCO);
    }
    pestanas(2);
}
// ── galería: las animaciones de Tsuki con su sonido y su luz
static const struct { char e; const char *n, *d; } GAL[5] = {{'w', "Trabaja", "Claude está trabajando"}, {'t', "Terminó", "Acabó una sesión"}, {'p', "Te llama", "Necesita tu respuesta"}, {'f', "Falló", "Algo salió mal"}, {'q', "Descansa", "No hay nada activo"}};
static void pAnima() {
    char e = GAL[gal].e; uint16_t f = FONDO, c = BLANCO; if (e == 'w') f = AZUL; else if (e != 'q') coloresAviso(e, f, c);
    fondo(f); const Sprite& s = cuerpo(e, true); int cx = min(222, 316 - s.w / 2);
    sombra(cx, 108, 84, f, f == FONDO ? halo(e) : TINTA); circulo(cx, 108, 84, halo(e)); sprite(s, cuadro(s), cx - s.w / 2, 194 - s.h);
    letra(F24, 12, 27, GAL[gal].n, c); letra(F13, 12, 45, GAL[gal].d, c); rect(0, 200, 320, 40, FONDO);
    boton(0, 204, 106, 36, "Volver", GRISO, BLANCO); boton(107, 204, 106, 36, "Repetir", GRISO, BLANCO); boton(214, 204, 106, 36, "Siguiente", BLANCO, TINTA);
}
static void pColor() {
    static const uint32_t M[8] = {0xFF0000, 0xFF8000, 0xFFE000, 0x00C040, 0x35C9B6, 0x2060FF, 0x8B5CF6, 0xFF60A0};
    char b[20]; fondo(H_ACE);
    for (int i = 0; i < 8; i++) rect(i * 40, 0, 40, 38, col(M[i]));
    for (int i = 0; i < 16; i++) { uint32_t v = i * 17; rect(i * 20, 38, 20, 30, col(v << 16 | v << 8 | v)); }
    const Sprite& s = S_PERMISO; sprite(s, 0, 8, 78);
    rect(108, 78, 204, 26, FONDO); letra(F16, 114, 97, "Blanco sobre negro, ÁÉÍ 123", BLANCO);
    for (int i = 0; i < 64; i++) rect(108 + i * 3.1875f, 110, 4, 22, col((uint32_t)(255 - i * 4) << 16 | (uint32_t)(i * 2) << 8 | (i * 4)));
    boton(212, 140, 100, 32, "Guardar", FONDO, BLANCO); boton(108, 140, 98, 32, "Cancelar", GRISO, BLANCO);
    const char* N[3] = {"Panel", "Saturación", "Contraste"}; int V[3] = {panelAj + 1, aj.sat, aj.con};
    for (int i = 0; i < 3; i++) { int x = i * 107; rect(x, 184, 106, 56, GRISO); letra(F13, x + 10, 203, N[i], TENUE); snprintf(b, 20, i ? "%d%%" : "%d de 4", V[i]); letra(F18, x + 10, 226, b, BLANCO); }
}
static void pDestello() {
    float t = (tc - tVista) / 1000.f; uint16_t f, c; coloresAviso(cola[0].tipo, f, c);
    fondo(FONDO); circulo(160, 100, 220 * sal(tr(t, 0, .45f)), f); circulo(160, 96, 92 * reb(tr(t, .15f, .45f)), halo(cola[0].tipo));
    if (cola[0].tipo == 't') {
        const uint16_t K[4] = {BLANCO, AZUL, NARANJA, ATINTA};
        for (int i = 0; i < 26; i++) { float cy = fmodf(i * 47 + t * (60 + i % 5 * 18), 250) - 8, cx = (i * 83) % 320 + 8 * sinf(t * 2 + i); if (t < .4f) break; if (i & 1) circulo(cx, cy, 4, K[i & 3]); else rect(cx, cy, 9 * fabsf(cosf(t * 4 + i)) + 1, 7, K[i & 3]); }
    }
    if (t > .3f) { const Sprite& s = cuerpo(cola[0].tipo, true); sprite(s, cuadro(s), 160 - s.w / 2, 98 - s.h / 2 + (int)(200 * (1 - sal(tr(t, .3f, .35f))))); }
    letraC(F36, 160, (int)(270 - 42 * reb(tr(t, .5f, .4f))), palabra(cola[0].tipo), c);
}
static void pAviso() {
    char b[64]; const Aviso& av = cola[0]; uint16_t f, c; coloresAviso(av.tipo, f, c); fondo(f);
    letra(F36, 12, 42, palabra(av.tipo), c); for (int i = 0; i < 2 && i < (int)avTit.size(); i++) letraR(F18, 12, 66 + i * 19, avTitulo, avTit[i], c);
    int ym = avTit.size() > 1 ? 104 : 86;
    const char* h = hace(av.hora); bool ya = !strcmp(h, "ahora");
    if (av.turno && av.tipo == 't') snprintf(b, sizeof b, "Trabajó %s en %s", duracion(av.turno), av.equipo); else snprintf(b, sizeof b, ya ? "Ahora, en %s%s" : "Hace %s, en %s", ya ? av.equipo : h, ya ? "" : av.equipo);
    letra(F13, 12, ym, b, c); tsuki(av.tipo, 262, 62, 48, f);
    for (int i = 0; i < 3 && i < (int)avLin.size(); i++) letraR(F16, 12, 130 + i * 19, av.texto, avLin[i], c);
    if (avLin.size() > 3) letraD(F16, 312, 168, "...", c);
    char m[20] = "Después"; if (cola.size() > 1) snprintf(m, sizeof m, "Siguiente (%d)", (int)cola.size() - 1);
    boton(12, 184, 144, 46, av.tipo == 't' ? "Leer" : preguntaDe(av.id) ? "Responder" : "Ver sesión", c, f); boton(164, 184, 144, 46, m, c, c, true, f);
}
static void pFranja() {
    int y = (int)(-58 * (1 - sal(tr((tc - tFranja) / 1000.f, 0, .3f)))); const Aviso& av = cola[0];
    uint16_t f, c; coloresAviso(av.tipo, f, c); rect(0, y, 320, 56, f); rect(0, y + 56, 320, 2, FONDO); cara(av.tipo, 9, y + 15);
    letra(F18, 58, y + 24, palabra(av.tipo), c); letra(F16, 58, y + 45, av.titulo, c, 206);
    trazo(288, y + 20, 304, y + 36, 3, c); trazo(304, y + 20, 288, y + 36, 3, c);
}

// ───────────── sonido, luz y avisos ─────────────
static void led(float r, float g, float b) {        // 0..1 como lo ve el ojo: gamma 2,2 y 12 bits; se enciende en bajo
    auto pwm = [](int pin, float v) { ledcWrite(pin, 4095 - (int)lroundf(4095 * powf(constrain(v, 0.f, 1.f), 2.2f))); };
    pwm(CYD_LED_R, r); pwm(CYD_LED_G, g); pwm(CYD_LED_B, b);
}
static bool oscuro() { return luz > 2600; }                       // LDR: más alto = menos luz
static void sonar(char k) {
    if (!oscuro() && (k != 'k' || toques)) tocarSon(k, timbre, volumen);      // a oscuras no suena
}
// El LED cuenta el estado sin mirar la pantalla. luces: 0 nada, 1 solo avisos, 2 todo.
// Cada estado mezcla dos colores con su propio ritmo; entre estados se funde, y mientras suena un aviso late con el sonido.
struct Tinte { float r, g, b; };
static void alumbrar(uint32_t t) {
    static Tinte v = {0, 0, 0}; static uint32_t ta = 0; float dt = min<uint32_t>(t - ta, 100); ta = t;
    auto fase = [&](uint32_t ms) { return t % ms / (float)ms; };
    auto aire = [&](uint32_t ms) { return (expf(-cosf(fase(ms) * 6.2831853f)) - .3679f) / 2.3504f; };       // respiración: sube rápido, descansa abajo
    auto golpe = [](float f, float ini, float dur) { f = (f - ini) / dur; return f < 0 || f > 1 ? 0.f : f < .18f ? f / .18f : powf(1 - (f - .18f) / .82f, 1.6f); };
    Tinte a = {0, 0, 0}, b = a; float mez = 0, n = 0, lento = 90; char k = 0;
    bool galeria = vista == ANIMA, atento = vista == DESTELLO || vista == AVISO || galeria;
    if (galeria) k = GAL[gal].e; else if (!cola.empty()) k = cola[0].tipo;
    else if (luces == 2) k = !d.conectado ? 'd' : cuenta("p") ? 'p' : cuenta("w") ? 'w' : d.h5 >= 90 ? 'h' : 0;
    if (!luces && !galeria) k = 0;
    if (luces && tVerde && t - tVerde < 900) { float f = (t - tVerde) / 900.f; a = {.1f, 1, .3f}; b = {0, .7f, 1}; mez = f; n = golpe(f, 0, 1); lento = 20; }      // respuesta enviada
    else switch (k) {
        case 'p': { float f = fase(atento ? 1300 : 3200), s = atento ? 1 : .4f; a = {1, .42f, 0}; b = {1, .7f, .1f}; n = max(golpe(f, 0, .4f * s), .65f * golpe(f, .24f * s, .5f * s)); mez = n; lento = 25; break; }   // latido naranja
        case 'f': { float f = fase(atento ? 1500 : 3500); a = {1, 0, 0}; b = {1, .3f, 0}; n = max(golpe(f, 0, .16f), golpe(f, .18f, .5f)); mez = f * 2; lento = 15; break; }                                        // rojo, dos destellos
        case 't': a = {0, 1, .75f}; b = {.45f, .25f, 1}; mez = .5f - .5f * cosf(fase(7000) * 6.2831853f); n = .25f + .75f * aire(atento ? 2200 : 4500); break;                                                  // turquesa que pasa a morado
        case 'w': a = {0, .25f, 1}; b = {0, .8f, 1}; mez = .5f - .5f * cosf(fase(9000) * 6.2831853f); n = .3f + .35f * aire(5200); break;                                                                      // azul y celeste, como agua
        case 'd': a = {1, .45f, 0}; n = .6f * golpe(fase(3000), 0, .15f); break;                                                                                                                               // sin la PC
        case 'h': a = {.75f, .1f, 1}; n = .7f * golpe(fase(5000), 0, .2f); break;                                                                                                                              // cuota de 5 h casi agotada
        case 'q': a = {.5f, .2f, .8f}; b = {1, .45f, .25f}; mez = .5f - .5f * cosf(fase(12000) * 6.2831853f); n = .15f + .25f * aire(7000); break;                                                             // atardecer
    }
    if (nivelSon && n > 0 && k && k != 'w') { n = .12f + .88f * nivelSon / 255.f; lento = 15; }       // late con el sonido
    mez = constrain(mez, 0.f, 1.f); n *= oscuro() ? .4f : .9f; float q = 1 - expf(-dt / lento);
    auto va = [&](float& x, float p, float s) { x += ((p + (s - p) * mez) * n - x) * q; };
    va(v.r, a.r, b.r); va(v.g, a.g, b.g); va(v.b, a.b, b.b); led(v.r, v.g, v.b);
}
static void guardarAjustes() {
    Preferences p; p.begin("monitor", false); p.putUChar("vol", volumen); p.putUChar("paq", timbre); p.putBool("toq", toques); p.putUChar("luz", luces); p.putUChar("let", letraChat); p.putUChar("bri", brillo); p.putShort("sat", aj.sat); p.putShort("con", aj.con); p.end();
}
static void cargarAjustes() {
    Preferences p; p.begin("monitor", false); volumen = p.getUChar("vol", p.getBool("son", true) ? 2 : 0) & 3; timbre = p.getUChar("paq", 3); if (timbre >= CUANTOS) timbre = 3; toques = p.getBool("toq", true); luces = p.getUChar("luz", 2) % 3; letraChat = p.getUChar("let", 1); brillo = p.getUChar("bri", 0); aj.sat = p.getShort("sat", 100); aj.con = p.getShort("con", 100); p.end(); ponerLetra();
}
static void atendido(const char* id) { for (size_t i = 0; i < cola.size();) if (!strcmp(cola[i].id, id)) cola.erase(cola.begin() + i); else i++; }
static void prepararAviso() { if (!cola.empty()) { partir(F16, cola[0].texto, 284, avLin); avTitulo = cola[0].titulo; partir(F18, avTitulo, 192, avTit); } }
static void siguienteAviso() { if (!cola.empty()) cola.erase(cola.begin()); prepararAviso(); ir(cola.empty() ? LISTA : AVISO); }
static void abrir(const char* id, bool leer = true) {
    if (id != sel) strlcpy(sel, id, 37);
    atendido(sel); prepararAviso(); franja = false;
    soltarMinis(); chat.clear(); chatId[0] = 0; chatListo = chatMas = false; chatPide = 0; chatFin = millis(); rChat = Rollo();
    pedirChat('i'); if (leer) enviar("visto", sel); ir(SESION);
}
static void verAnima(int i) { gal = (i + 5) % 5; ir(ANIMA); sonar(GAL[gal].e); }
static void probar(const char* k) { tToque = millis() - 60000; enviar("probar", "", k); }
static void sincronizar() {
    static uint32_t vd = 0, vc = 0; Tanda t; std::vector<Aviso> nuevos; bool llego = false;
    xSemaphoreTake(candado, portMAX_DELAY);
    static bool habia = false; bool ahora = red.conectado; char cambio = ahora != habia ? ahora ? 'c' : 'd' : 0; habia = ahora;
    if (red.version != vd) { d = red; vd = red.version; sucio = true; }
    if (redChat.version != vc) { t = std::move(redChat); redChat.version = vc = t.version; redChat.m.clear(); llego = true; }
    nuevos.swap(redAvisos); std::vector<uint8_t*> ms; ms.swap(redMinis);
    xSemaphoreGive(candado);
    if (cambio) sonar(cambio);
    for (auto p : ms) llegaMini(p);
    if (llego) { llegaChat(t); sucio = true; }
    rLista.alto = d.n * FILA; rLista.ver = YT - HD;
    if (vista == CARGA && d.datos && cargaLista()) ir(LISTA);
    // terminó dura 5 min, falló 1 h y permiso hasta que respondas; además,
    // un aviso deja de esperar si la sesión siguió o ya se leyó en otro lado (3 s de margen: el aviso llega antes que el estado)
    bool primero = false;
    for (size_t i = 0; i < cola.size();) {
        const Sesion* s = buscar(cola[i].id);
        if (!cola[i].prueba && millis() - cola[i].llego > 3000 && (!s || !strchr("ptf", s->estado))
            || (vista != AVISO && vista != DESTELLO && millis() - cola[i].llego > (cola[i].tipo == 't' ? 300000u : cola[i].tipo == 'f' ? 3600000u : 0xFFFFFFFFu))) { primero |= !i; cola.erase(cola.begin() + i); } else i++;
    }
    if (primero) { prepararAviso(); franja = false; if (vista == AVISO || vista == DESTELLO) ir(cola.empty() ? LISTA : AVISO); sucio = true; }
    for (auto& a : nuevos) {
        if (vista == SESION && !strcmp(a.id, sel) && !a.prueba && millis() - tToque < 60000) { enviar("visto", sel); continue; }   // ya la está leyendo
        atendido(a.id); cola.insert(cola.begin(), a); if (cola.size() > 6) cola.pop_back();
        prepararAviso(); sonar(a.tipo); traza("[aviso] %c\n", a.tipo);
        if (millis() - tToque < 15000 && vista != REPOSO && vista != AVISO && vista != DESTELLO) { franja = true; tFranja = millis(); } else { franja = false; ir(DESTELLO); }
    }
}

static void consultar(int a) {
    char k[4]; snprintf(k, 4, "%d", a); enviar("rap", sel, k); tRap = tVerde = millis(); masOp = false; sonar('e');
    if (a != 6 && raiz == REPOSO) tCasa = millis();
    if (a == 6 || !a) tResponder = millis();        // la pregunta que llegue se abre sola
}
static void tocar(int x, int y) {
    if (vista != PLACA && vista != ANIMA && vista != IMAGEN) sonar('k');
    if (franja && y < 58) { franja = false; if (x > 268) { cola.erase(cola.begin()); prepararAviso(); sucio = true; } else ir(AVISO); return; }
    if (vista == LISTA || vista == CUOTA || vista == PLACA) {
        if (y >= YT) { ir((const Vista[]){LISTA, CUOTA, PLACA}[min(2, x / 107)]); return; }
        if (y < HD) { ir(REPOSO); return; }
    }
    switch (vista) {
        case REPOSO: {                              // la hora y los contadores llevan a la lista; lo demás, a la sesión de la que habla
            int nw, k, i = sesionPrincipal(nw, k), l = sinLeer(); Contador ks[2]; const Aviso* p = cola.empty() ? nullptr : &cola[0]; int n = contadores(ks, estadoPrincipal(p, i < 0 ? nullptr : &d.s[i]));
            if (!d.datos) ir(CARGA); else if (y >= YP0 && x >= 320 - n * 54) { if (x >= 266 && l >= 0) abrir(d.s[l].id); else ir(LISTA); }
            else if (y < 36 || (i < 0 && !p)) ir(LISTA); else if (p) ir(AVISO); else abrir(d.s[i].id);
            break; }
        case LISTA: { int i = (y - HD + (int)rLista.y) / FILA; if (i < d.n) abrir(d.s[i].id); break; }
        case SESION:
            if (y < HD && cabY > 0) sinCab = false;
            else if (y < HD) ir(x < 250 ? LISTA : DATOS);
            else if (masOp && y < 206) { if (y >= YM) consultar(min(2, (y - YM) / 42) * 2 + x / 160); masOp = false; sucio = true; }
            else if (altoBarra() && y >= 202) {
                const Sesion* w = buscar(sel); const Pregunta* q = preguntaDe(sel); const char* t;
                if (q && !q->tj) ir(PREGUNTA);
                else if (w && (!tRap || millis() - tRap > 6000)) {
                    if (x >= 272) { masOp = !masOp; sucio = true; break; }
                    int a = accionBarra(*w, q, min(1, x / 136), t);
                    if (q && a >= 6) { int y0, h; ir(PREGUNTA); geoPregunta(*q, y0, h); marcas = a >= 100 ? 1 << (a - 100) : 0; }      // queda marcada: falta confirmar
                    else consultar(a);
                }
            }
            else if (x >= 264 && y >= 184 - altoBarra() && rChat.y < rChat.tope() - 120) { rChat.y = rChat.tope(); rChat.v = 0; }
            else if (!tocarFoto(x, y)) sinCab = false;      // un toque en el texto la trae de vuelta
            break;
        case PREGUNTA: {
            const Pregunta* p = preguntaDe(sel); if (y < HD) { ir(x < 250 ? LISTA : SESION); break; } if (!p || pregEnviada) break;
            int y0, a; geoPregunta(*p, y0, a); int i = (y - y0) / a;
            if (y >= 202) { if (marcas) { char k[24]; snprintf(k, sizeof k, "%d|%d|%d", p->n, p->i, marcas); enviar("resp", sel, k); pregEnviada = true; tVerde = millis(); if (raiz == REPOSO) tCasa = millis(); if (p->tj) tRap = tResponder = millis(); sonar('e'); } }
            else if (y >= y0 && i < p->nop) marcas = p->multi ? marcas ^ (1 << i) : 1 << i;
            break; }
        case IMAGEN:
            if (x < 52 && y < 52) { lienzoTodo(); ir(SESION); break; }
            if (!fLista) break;
            if (esVideo(foto)) { if (vQuieto) { if (vQuieto == 1) vT = 0; vQuieto = 0; } else vQuieto = 2; pedirFoto(); break; }
            { float k = min(320.f / foto.w, 240.f / foto.h) * fz; fx += (x - 160) / (foto.w * k); fy0 += (y - 120) / (foto.h * k); }
            fz = fz >= 4 ? 1 : fz * 2; pedirFoto(); break;
        case DATOS:
            if (y < HD) ir(x < 250 ? LISTA : SESION); else if (y >= 188) { if (x < 160) ir(SESION); else enviar("silenciar", sel); }
            break;
        case PLACA:
            if (y < YP) break;
            switch (min(2, (y - YP) / AP) * 3 + min(2, x / 107)) {
                case 0: volumen = (volumen + 1) & 3; sonar('t'); break;
                case 1: timbre = (timbre + 1) % CUANTOS; sonar('t'); break;
                case 2: toques = !toques; sonar('k'); break;
                case 3: luces = (luces + 1) % 3; if (luces) tVerde = millis(); break;
                case 4: letraChat = (letraChat + 1) & 3; ponerLetra(); break;
                case 5: brillo = (brillo + 1) % 3; break;
                case 6: panelAj = tftPanelActual(); ir(COLOR); return;
                case 7: verAnima(0); return;
                case 8: { static int k = 0; probar((const char*[]){"termino", "permiso", "fallo"}[k++ % 3]); return; }
            }
            guardarAjustes(); sucio = true; break;
        case ANIMA: if (y >= 200 && x < 107) ir(PLACA); else verAnima(gal + (y >= 200 && x < 214 ? 0 : 1)); break;
        case COLOR:
            if (y >= 180) {
                if (x < 107) { panelAj = (panelAj + 1) % TFT_PANELES; tftPanel(panelAj); lienzoTodo(); }
                else if (x < 214) aj.sat = aj.sat >= 180 ? 80 : aj.sat + 20;
                else aj.con = aj.con >= 150 ? 90 : aj.con + 10;
                tema();
            } else if (y >= 136 && x > 96) {
                if (x > 208) { tftSavePanel(panelAj); guardarAjustes(); traza("[color] panel %d sat %d con %d\n", panelAj + 1, aj.sat, aj.con); }
                else { Preferences p; p.begin("esptft", true); tftPanel(p.getUChar("panel", TFT_PANEL_DEFECTO)); p.end(); cargarAjustes(); tema(); }
                lienzoTodo(); ir(PLACA);
            }
            break;
        case DESTELLO: if (millis() - tVista > 500) ir(AVISO); break;
        case AVISO: if (y >= 180) { if (x < 160) { char id[37]; strlcpy(id, cola[0].id, 37); abrir(id); if (preguntaDe(id)) ir(PREGUNTA); } else siguienteAviso(); } break;
        default: break;
    }
    sucio = true;
}
static struct { int x0, y0, x1, y1; uint32_t t, dur = 0; } sim;      // dedo simulado por serie
static bool leerDedo(int& x, int& y) {
    if (sim.dur) {
        float p = (millis() - sim.t) / (float)sim.dur; if (p >= 1) { sim.dur = 0; return false; }
        x = sim.x0 + (sim.x1 - sim.x0) * p; y = sim.y0 + (sim.y1 - sim.y0) * p; return true;
    }
    uint16_t a, b; if (!tftTouchRapido(a, b, dedo.abajo)) return false;
    x = a; y = b; return true;
}
static struct Rollo* rollo() { return vista == LISTA ? &rLista : vista == SESION ? &rChat : nullptr; }
static void atenderDedo() {
    static uint32_t tm = 0, falta = 0; static int rumbo = 0; static bool mueveChat = false; int x, y; uint32_t t = millis(); Rollo* r = rollo();
    if (leerDedo(x, y)) {
        falta = 0;
        if (!dedo.abajo) { dedo = {true, false, x, y, x, y, t}; rumbo = 0; mueveChat = y >= HD || (vista == SESION && cabY > 0); if (r) { if (fabsf(r->v) > .05f) dedo.arrastra = true; r->v = 0; } sucio = true; }   // tocar frena
        else {
            if (!dedo.arrastra && (abs(y - dedo.y0) > 7 || abs(x - dedo.x0) > 14)) { dedo.arrastra = true; sucio = true; }
            if (dedo.arrastra && r && mueveChat && !(vista == LISTA && dedo.y0 >= YT) && y != dedo.y) { r->mover(dedo.y - y, t - tm); 
                int m = dedo.y - y; rumbo = (m > 0) == (rumbo > 0) ? rumbo + m : m;       // hacia lo nuevo se esconde la cabecera; hacia lo anterior vuelve
                if (vista == SESION && abs(rumbo) > 14) sinCab = rumbo > 0;
            }
            else if (r && t - tm > 60) r->v = 0;
            if (y == dedo.y && x == dedo.x) return;
            dedo.x = x; dedo.y = y;
        }
        tm = t; tToque = t;
    } else if (dedo.abajo) {
        if (!falta) { falta = t; return; }
        if (t - falta < 25) return;                 // un hueco corto no es soltar
        dedo.abajo = false; falta = 0; tToque = t; sucio = true;
        if (r && t - tm > 110) r->v = 0;            // se detuvo antes de soltar
        if (!dedo.arrastra) tocar(dedo.x0, dedo.y0);
        else if (vista == IMAGEN && fLista && fz > 1 && !esVideo(foto)) { float k = min(320.f / foto.w, 240.f / foto.h) * fz; fx -= (dedo.x - dedo.x0) / (foto.w * k); fy0 -= (dedo.y - dedo.y0) / (foto.h * k); pedirFoto(); }
    }
}
static void dibujar() {
    if (!fy) tc = millis();
    const Sesion* s = buscar(sel);
    switch (vista) {
        case CARGA: pCarga(); break; case REPOSO: pReposo(); break; case LISTA: pLista(); break; case CUOTA: pCuota(); break; case PLACA: pPlaca(); break;
        case COLOR: pColor(); break; case DESTELLO: pDestello(); break; case AVISO: pAviso(); break; case ANIMA: pAnima(); break; case IMAGEN: pImagen(); break;
        case SESION: if (s) pSesion(*s); else pLista(); break; case PREGUNTA: if (s && preguntaDe(sel)) pPregunta(*s, *preguntaDe(sel)); else pLista(); break; case DATOS: if (s) pDatos(*s); else pLista(); break;
    }
    if (franja) pFranja();
}

// ───────────── serie: órdenes y capturas ─────────────
#if DEPURAR
static bool capturar = false;
static void orden(char* l) {
    int a = 0, b = 0, c = 0, e = 0, m = 0; sscanf(l + 1, "%d %d %d %d %d", &a, &b, &c, &e, &m);
    switch (l[0]) {
        case 'I': traza("[info] vista %d, %d sesiones, wifi %d, servidor %d, cuota %d, avisos %d, chat %d msj %d px y=%d, lista y=%d, RAM %u, bloque %u\n", vista, d.n, d.wifi, d.conectado, d.h5, (int)cola.size(), (int)chat.size(), rChat.alto, (int)rChat.y, (int)rLista.y, (unsigned)ramLibre(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)); break;
        case 'C': capturar = true; break;
        case 'O': for (int i = 0; i < d.n; i++) if (strlen(l) > 9 && !strncmp(d.s[i].id, l + 2, strlen(l + 2))) { abrir(d.s[i].id, false); tToque = millis(); break; } break;
        case 'K': etapa = constrain(a, 0, 3); tEtapa = millis(); ir(CARGA); break;
        case 'E': fingir = l[1] == ' ' ? l[2] : 0; variaFija = fingir && l[3] == ' ' && l[4] >= '0' && l[4] < '5' ? l[4] - '0' : -1; break;
        case 'V': if ((a == DESTELLO || a == AVISO) && cola.empty()) break; if ((a == SESION || a == DATOS || a == PREGUNTA) && d.n) { abrir(d.s[min(b, d.n - 1)].id, false); }   /* una prueba no la marca como leída */ ir((Vista)constrain(a, 0, ANIMA)); tToque = millis(); break;
        case 'P': { int y = chatMas ? 24 : 4, n = 0; rChat.y = 0; for (auto& q : chat) { if (!q.m.im.empty() && n++ == a) { rChat.y = constrain(yIm(q, y) - 60.f, 0.f, rChat.tope()); traza("[imagen] %d,%d de %dx%d, %d en RAM\n", 6, YC + yIm(q, y) - (int)rChat.y, q.m.im[0].w, q.m.im[0].h, (int)minis.size()); } y += q.alto; } sucio = true; break; }
        case 'S': tocarSon(l[2], timbre, volumen ? volumen : 1); break;
        case 'T': sim = {a, b, a, b, millis(), 90}; break;
        case 'D': sim = {a, b, c, e, millis(), (uint32_t)max(m, 60)}; break;
        case 'A': probar(strchr(l, 'p') ? "permiso" : strchr(l, 'f') ? "fallo" : "termino"); if (strchr(l, '+')) tToque = millis(); break;
    }
}
static void serie() {
    static char l[48]; static int n = 0;
    while (Serial.available()) { char c = Serial.read(); if (c == '\n') { l[n] = 0; if (n) orden(l); n = 0; } else if (n < 47 && c != '\r') l[n++] = c; }
}
static void mandarCaptura() {                       // 153600 bytes RGB565 a 921600 baudios
    capturar = false; Serial.println("[captura]"); Serial.flush(); mudo = true; Serial.updateBaudRate(921600); delay(120);
    lienzoCopia = [](const uint16_t* f) { Serial.write((const uint8_t*)f, W * FH * 2); };
    if (vista == IMAGEN && fLista) { if (esVideo(foto) && vQuieto == 1) vQuieto = 2; if (!esVideo(foto) || vQuieto) pedirFoto(); for (uint32_t t = millis(); millis() - t < 5000 && !atenderTira();) delay(1); }
    else lienzoCuadro(dibujar);
    lienzoCopia = nullptr; Serial.flush(); delay(120); Serial.updateBaudRate(115200); mudo = false;
}
#endif

void setup() {
#if DEPURAR
    Serial.begin(115200);
#endif
    cargarAjustes();
    tftBegin(TFT_LANDSCAPE); tema(); panelAj = tftPanelActual();
    for (int p : {CYD_LED_R, CYD_LED_G, CYD_LED_B}) ledcAttach(p, 5000, 12);
    sonidoBegin();
    led(0, 0, 0); analogReadResolution(12); luz = analogRead(CYD_LDR);
    ledcAttach(TFT_BL, 5000, 8); ledcWrite(TFT_BL, 255);
    setenv("TZ", "CST6", 1); tzset();
    if (!lienzoBegin()) { traza("sin memoria\n"); while (true) delay(1000); }
    redBegin(); tToque = millis(); ir(CARGA);
}
void loop() {
    static uint32_t cuadros = 0, t1 = 0, tl = 0, td = 0, ta = 0, us = 0; static int nivel = 255;
    uint32_t t0 = millis();
#if DEPURAR
    serie();
#endif
    sincronizar(); atenderDedo(); t0 = millis();
    atenderTira();
    { static Vista antes = CARGA; if (antes == IMAGEN && vista != IMAGEN) { lienzoTodo(); if (esVideo(foto)) enviar("alto"); } antes = vista; }
    if (tResponder && vista == SESION && preguntaDe(sel) && !preguntaDe(sel)->tj) { tResponder = 0; ir(PREGUNTA); }      // llegó con opciones: se abre sola
    if (tResponder && millis() - tResponder > 90000) tResponder = 0;
    if (vista == PREGUNTA && !preguntaDe(sel)) ir(buscar(sel) ? SESION : LISTA);      // ya se contestó, aquí o en la PC
    if (vista == SESION) { int v = 240 - YC - altoBarra(); if (v != rChat.ver) { bool ab = rChat.y >= rChat.tope() - 4; rChat.ver = v; if (ab) rChat.y = rChat.tope(); sucio = true; } }
    if (tCasa && millis() - tCasa > 1600) {         // ya se vio "Enviado"; si tocó algo más o queda otra pregunta, se queda
        bool otra = vista == PREGUNTA && preguntaDe(sel) && !pregEnviada;
        if ((vista == SESION || vista == PREGUNTA) && !otra && !dedo.abajo && (int32_t)(tToque - tCasa) < 400) ir(REPOSO);
        tCasa = 0;
    }
    if (tRap && buscar(sel) && buscar(sel)->estado == 'w' && millis() - tRap > 1500) tRap = 0;
    if (vista == IMAGEN && esVideo(foto) && fLista && !vQuieto) tToque = millis();      // viendo un video no se duerme
    Rollo* r = rollo(); bool mueve = r && r->paso(t0 - ta, !dedo.abajo); ta = t0;
    if (vista == SESION) {                          // al principio del chat vuelve sola: ahí no taparía nada
        float meta = sinCab && chatListo ? constrain(rChat.y, 0.f, (float)HD) : 0, falta = meta - cabY; static uint32_t tc0 = 0; float dt = min<uint32_t>(t0 - tc0, 50); tc0 = t0;
        if (falta) { cabY = fabsf(falta) < 1 ? meta : cabY + falta * min(1.f, dt / 60); mueve = true; sucio = true; }
        if (chatListo && chatMas && rChat.y < 200) pedirChat('<');
        else if (chatListo && d.conectado && millis() - chatFin > 4000) { chatFin = millis(); pedirChat(cHasta[0] ? '>' : 'i'); }
        else if (!chatListo && d.conectado) pedirChat('i');
    }
    if ((vista == SESION || vista == DATOS || vista == IMAGEN) && !buscar(sel)) ir(LISTA);      // la sesión ya no está
    if (vista == DESTELLO && t0 - tVista > 3200) ir(AVISO);
    if (vista == AVISO && t0 - tVista > 45000) ir(REPOSO);
    if (franja && t0 - tFranja > 12000) { franja = false; sucio = true; }
    if (strchr("\x02\x03\x04\x05\x06\x0a\x0b\x0c", vista) && vista && millis() - max(tToque, tVista) > (vista == SESION || vista == IMAGEN || vista == PREGUNTA ? 180000u : vista == LISTA || vista == CUOTA || vista == PLACA ? 30000u : 60000u)) ir(REPOSO);
    // solo se dibuja si algo cambió; las animaciones marcan su propio ritmo
    bool trabaja = (vista == LISTA && cuenta("w")) || ((vista == SESION || vista == DATOS) && buscar(sel) && buscar(sel)->estado == 'w');
    uint32_t cada = mueve || vista == DESTELLO || vista == CARGA || (franja && t0 - tFranja < 400) ? 0 : vista == REPOSO || vista == AVISO || vista == ANIMA || !d.conectado || (vista == SESION && !chatListo) || (vista == IMAGEN && !fLista) ? 33 : miniPide[0] && vista == SESION ? 80 : trabaja ? 66 : 500;
#if DEPURAR
    if (capturar) mandarCaptura(); else
#endif
    if (vista == IMAGEN && (fLista || redTira || franjaFoto)) delay(1);      // la foto ya está en la pantalla
    else if (sucio || t0 - td >= cada) { sucio = false; td = t0; uint32_t u = micros(); lienzoCuadro(dibujar); us += micros() - u; cuadros++; }
    else delay(4);
    if (t0 - tl > 200) {
        tl = t0; luz += (analogRead(CYD_LDR) - luz) / 8;
        int meta = brillo == 1 ? 255 : brillo == 2 ? 50 : oscuro() ? 35 : 255;
        nivel += (meta - nivel) / 4 + (meta > nivel) - (meta < nivel); ledcWrite(TFT_BL, constrain(nivel, 5, 255));
    }
    { static uint32_t te = 0; if (t0 - te > 15) { te = t0; alumbrar(t0); } }
#if DEPURAR
    if (t0 - t1 > 10000) { traza("[ui] vista %d, %.1f cuadros/s, %.1f ms por cuadro, RAM %u (mín %u), video %u, luz %d\n", vista, cuadros * 1000.f / (t0 - t1), cuadros ? us / 1000.f / cuadros : 0, (unsigned)ramLibre(), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT), (unsigned)vCuadros, luz); vCuadros = 0; t1 = t0; cuadros = us = 0; }
#endif
}
