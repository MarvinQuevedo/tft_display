// Conexión segura con el servidor y copia de los datos para dibujar. Corre en el núcleo 0.
#pragma once
#include <vector>
#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include "secrets.h"

struct Sesion {
    char id[37], titulo[100], proyecto[50], accion[96], ultimo[120], pedido[150], modelo[20], equipo[16];
    char estado;            // p=permiso f=fallo t=terminó w=trabaja l=leída q=quieta
    uint32_t desde, ctx, turno; uint8_t pct; float mb; bool muda, fija; uint8_t responde;       // 1 en reposo, 2 además terminó con una pregunta
};
struct Contador { int n; const char* t; uint16_t f, c; };      // casilla de abajo en la principal
struct Aviso { char id[37], titulo[100], equipo[16]; String texto; char tipo; uint32_t turno, hora, llego; bool prueba; };
struct Pregunta { char id[37], q[470], op[4][122], de[4][122]; int n; uint8_t i, tot, nop; bool multi, tj; };      // tj: tarjeta con botones de la app
struct Datos {
    Pregunta preg[3]; int npreg = 0; char rap[6][28] = {};
    Sesion s[16]; int n = 0;
    struct { char n[16]; bool ok; } eq[4]; int neq = 0;
    int h5 = -1, d7 = -1; uint32_t r5 = 0, r7 = 0;
    bool wifi = false, conectado = false, datos = false;
    uint8_t paso = 0;       // al arrancar: 0 WiFi, 1 PC, 2 sesiones
    uint32_t version = 1;
};
struct Img { char k[32]; uint8_t w, h; };
struct Mensaje { bool mio; uint32_t hora; String x; std::vector<Img> im; };
struct Tanda { char id[37] = "", desde[32] = "", hasta[32] = "", modo = 'i'; bool mas = false; std::vector<Mensaje> m; uint32_t version = 0; };

static Datos red; static Tanda redChat; static std::vector<Aviso> redAvisos;
static std::vector<uint8_t*> redMinis;       // miniaturas recién llegadas (malloc): 'M', w, h, n, clave, paleta, pixeles
static volatile size_t redLargo = 0;
static const uint8_t* volatile redTira = nullptr;   // tira de la imagen grande: la dibuja la UI y la suelta poniendo nullptr
static volatile bool mudo = false;           // durante una captura no se escribe en el puerto serie
static SemaphoreHandle_t candado;
static QueueHandle_t salida;                 // char* reservados con malloc
static WebSocketsClient ws;

static void enviar(const char* t, const char* id = "", const char* k = "") {
    char* b = (char*)malloc(128);
    if (!b) return;
    snprintf(b, 128, "{\"t\":\"%s\",\"id\":\"%s\",\"k\":\"%s\"}", t, id, k);
    if (xQueueSend(salida, &b, 0) != pdTRUE) free(b);
}
static char letraEstado(const char* e) {
    return !strcmp(e, "permiso") ? 'p' : !strcmp(e, "fallo") ? 'f' : !strcmp(e, "termino") ? 't' : !strcmp(e, "trabaja") ? 'w' : !strcmp(e, "leida") ? 'l' : 'q';
}
static void recibir(uint8_t* p, size_t len) {
    JsonDocument d;
    if (deserializeJson(d, p, len)) { if (!mudo) traza("[ws] json inválido\n"); return; }
    const char* t = d["t"] | "";
    xSemaphoreTake(candado, portMAX_DELAY);
    if (!strcmp(t, "estado")) {
        timeval tv = {(time_t)d["ahora"].as<uint32_t>(), 0};
        if (labs((long)(time(nullptr) - tv.tv_sec)) > 2) settimeofday(&tv, nullptr);
        red.n = 0;
        for (JsonObject o : d["ses"].as<JsonArray>()) {
            if (red.n >= 16) break;
            Sesion& s = red.s[red.n++];
            strlcpy(s.id, o["id"] | "", sizeof s.id); strlcpy(s.titulo, o["ti"] | "", sizeof s.titulo);
            strlcpy(s.proyecto, o["pr"] | "", sizeof s.proyecto); strlcpy(s.accion, o["ac"] | "", sizeof s.accion); strlcpy(s.ultimo, o["ul"] | "", sizeof s.ultimo); strlcpy(s.pedido, o["pd"] | "", sizeof s.pedido);
            strlcpy(s.modelo, o["mo"] | "", sizeof s.modelo); strlcpy(s.equipo, o["eq"] | "", sizeof s.equipo);
            s.estado = letraEstado(o["es"] | ""); s.desde = o["de"]; s.ctx = o["ct"]; s.pct = o["pc"]; s.mb = o["mb"]; s.turno = o["tu"]; s.muda = o["mu"]; s.fija = o["fi"]; s.responde = o["re"];
        }
        red.npreg = 0;
        for (JsonObject o : d["preg"].as<JsonArray>()) {
            if (red.npreg >= 3) break;
            Pregunta& p = red.preg[red.npreg++];
            strlcpy(p.id, o["id"] | "", 37); strlcpy(p.q, o["q"] | "", sizeof p.q); p.n = o["n"]; p.i = o["i"]; p.tot = o["tot"]; p.multi = o["m"]; p.tj = o["tj"]; p.nop = 0;
            for (JsonObject x : o["o"].as<JsonArray>()) if (p.nop < 4) { strlcpy(p.op[p.nop], x["l"] | "", 122); strlcpy(p.de[p.nop++], x["d"] | "", 122); }
        }
        for (int i = 0; i < 6; i++) strlcpy(red.rap[i], d["rap"][i] | "", 28);
        red.neq = 0;
        for (JsonObject o : d["eq"].as<JsonArray>()) {
            if (red.neq >= 4) break;
            strlcpy(red.eq[red.neq].n, o["n"] | "", 16); red.eq[red.neq++].ok = o["ok"];
        }
        JsonObject c = d["cuota"];
        red.h5 = c["h5"]["p"] | -1; red.r5 = c["h5"]["r"] | 0; red.d7 = c["d7"]["p"] | -1; red.r7 = c["d7"]["r"] | 0;
        red.datos = true; red.version++;
    } else if (!strcmp(t, "chat")) {
        strlcpy(redChat.id, d["id"] | "", 37); strlcpy(redChat.desde, d["a"] | "", 32); strlcpy(redChat.hasta, d["z"] | "", 32);
        redChat.modo = (d["k"] | "i")[0]; redChat.mas = d["mas"]; redChat.m.clear();
        for (JsonObject o : d["ms"].as<JsonArray>()) {
            Mensaje m = {o["y"] == 1, o["h"].as<uint32_t>(), String(o["x"] | ""), {}};
            for (JsonObject i : o["im"].as<JsonArray>()) { Img g; strlcpy(g.k, i["k"] | "", sizeof g.k); g.w = i["w"]; g.h = i["h"]; m.im.push_back(g); }
            redChat.m.push_back(std::move(m));
        }
        redChat.version++;
    } else if (!strcmp(t, "aviso")) {
        Aviso a;
        strlcpy(a.id, d["id"] | "", 37); strlcpy(a.titulo, d["ti"] | "", 100); strlcpy(a.equipo, d["eq"] | "", 16);
        a.texto = d["x"] | ""; a.tipo = letraEstado(d["k"] | ""); a.turno = d["tu"]; a.hora = time(nullptr); a.llego = millis(); a.prueba = d["pr"] == 1;
        if (redAvisos.size() < 6) redAvisos.push_back(a);
    }
    xSemaphoreGive(candado);
}
static void conexion(bool wifi, bool ok) {
    if (red.wifi == wifi && red.conectado == ok) return;
    xSemaphoreTake(candado, portMAX_DELAY); red.wifi = wifi; red.conectado = ok; red.version++; xSemaphoreGive(candado);
}
static void recibirImagen(uint8_t* p, size_t len) {
    if (len < 8) return;
    if (p[0] == 'M' && len == 4 + p[3] + 512 + (size_t)p[1] * p[2]) {
        uint8_t* c = (uint8_t*)malloc(len); if (!c) return;
        memcpy(c, p, len); xSemaphoreTake(candado, portMAX_DELAY); redMinis.push_back(c); xSemaphoreGive(candado);
    } else if ((p[0] == 'G' && len == 4 + 320 * 12 * 2) || p[0] == 'V') {    // sin copiar: se espera a que la UI la use
        redLargo = len; redTira = p; for (int i = 0; i < 2000 && redTira; i++) delay(2);      // una captura por serie tarda 2 s
        redTira = nullptr;
    }
}
static void paso(uint8_t p) { xSemaphoreTake(candado, portMAX_DELAY); red.paso = p; red.version++; xSemaphoreGive(candado); }
static void eventoWs(WStype_t t, uint8_t* p, size_t len) {
    if (t == WStype_CONNECTED) { if (!mudo) traza("[ws] conectado a los %lu ms, heap %u\n", millis(), (unsigned)ESP.getFreeHeap()); conexion(true, true); paso(2); }
    else if (t == WStype_DISCONNECTED) { if (red.conectado) if (!mudo) traza("[ws] desconectado\n"); conexion(WiFi.status() == WL_CONNECTED, false); }
    else if (t == WStype_TEXT) recibir(p, len);
    else if (t == WStype_BIN) recibirImagen(p, len);
    else if (t == WStype_ERROR) if (!mudo) traza("[ws] error\n");
}
static void tareaRed(void*) {
    WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true); 
    // Va directo al último punto de acceso (sin buscar canales); si en 4 s no entra, busca normal
    struct { uint8_t mac[6]; int32_t canal; } ap = {}; Preferences p; p.begin("monitor", true); bool hay = p.getBytes("ap", &ap, sizeof ap) == sizeof ap; p.end();
    if (hay) { WiFi.begin(WIFI_SSID, WIFI_PASS, ap.canal, ap.mac); for (int i = 0; i < 80 && WiFi.status() != WL_CONNECTED; i++) delay(50); }
    if (WiFi.status() != WL_CONNECTED) { if (hay) WiFi.disconnect(); WiFi.begin(WIFI_SSID, WIFI_PASS); while (WiFi.status() != WL_CONNECTED) delay(50); }
    if (!hay || ap.canal != WiFi.channel() || memcmp(ap.mac, WiFi.BSSID(), 6)) { ap.canal = WiFi.channel(); memcpy(ap.mac, WiFi.BSSID(), 6); p.begin("monitor", false); p.putBytes("ap", &ap, sizeof ap); p.end(); }
    WiFi.setSleep(false);
    conexion(true, false); paso(1);
    if (!mudo) traza("[wifi] a los %lu ms, %s\n", millis(), WiFi.localIP().toString().c_str());
    // Para validar el certificado basta una fecha posterior a su creación: se parte de la fecha de compilación y la PC
    // manda la hora exacta al conectar. NTP queda de fondo por si la PC no responde.
    if (time(nullptr) < 1700000000) { tm x = {}; strptime(__DATE__ " " __TIME__, "%b %d %Y %H:%M:%S", &x); x.tm_isdst = 0; timeval tv = {mktime(&x), 0}; settimeofday(&tv, nullptr); }
    configTzTime("CST6", "pool.ntp.org", "time.google.com");
    ws.beginSslWithCA(SERVIDOR_IP, 8443, "/", SERVIDOR_CA, "");
    ws.setExtraHeaders("Authorization: Bearer " SERVIDOR_TOKEN);
    ws.onEvent(eventoWs); ws.setReconnectInterval(4000); ws.enableHeartbeat(15000, 6000, 2);
    for (;;) {
        ws.loop();
        char* b;
        while (xQueueReceive(salida, &b, 0) == pdTRUE) { if (ws.isConnected()) ws.sendTXT(b); free(b); }
        if (WiFi.status() != WL_CONNECTED) conexion(false, false);
        delay(5);
    }
}
static void redBegin() {
    candado = xSemaphoreCreateMutex();
    salida = xQueueCreate(8, sizeof(char*));
    xTaskCreatePinnedToCore(tareaRed, "red", 12288, nullptr, 1, nullptr, 0);
}
