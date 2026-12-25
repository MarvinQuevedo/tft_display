// Cliente WebSocket seguro mínimo (RFC 6455) con OpenSSL y la misma interfaz que la librería de la placa.
#pragma once
#include <Arduino.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
enum WStype_t { WStype_ERROR, WStype_DISCONNECTED, WStype_CONNECTED, WStype_TEXT, WStype_BIN };
class WebSocketsClient {
    std::string ip, ruta, extra; int puerto = 0, fd = -1; SSL_CTX* ctx = nullptr; SSL* ssl = nullptr; bool ok = false;
    uint32_t cada = 4000, ultimo = 0; bool probado = false; void (*ev)(WStype_t, uint8_t*, size_t) = nullptr;
    bool lee(void* p, size_t n) { for (uint8_t* b = (uint8_t*)p; n;) { int r = SSL_read(ssl, b, n); if (r <= 0) return false; b += r; n -= r; } return true; }
    void cierra() { if (ssl) SSL_free(ssl); if (fd >= 0) close(fd); ssl = nullptr; fd = -1; if (ok) { ok = false; ev(WStype_DISCONNECTED, nullptr, 0); } }
    bool conecta() {
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(puerto); inet_pton(AF_INET, ip.c_str(), &a.sin_addr);
        fd = socket(AF_INET, SOCK_STREAM, 0); timeval t = {6, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
        if (connect(fd, (sockaddr*)&a, sizeof a)) return false;
        ssl = SSL_new(ctx); SSL_set_fd(ssl, fd); X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), ip.c_str());
        if (SSL_connect(ssl) != 1) return false;     // valida la CA y la IP del certificado
        std::string q = "GET " + ruta + " HTTP/1.1\r\nHost: " + ip + ":" + std::to_string(puerto) + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n" + extra + "\r\n\r\n", r;
        if (SSL_write(ssl, q.data(), q.size()) <= 0) return false;
        char c; while (r.find("\r\n\r\n") == r.npos && r.size() < 8192) { if (!lee(&c, 1)) return false; r += c; }
        return r.compare(0, 12, "HTTP/1.1 101") == 0;
    }
    void trama(uint8_t op, const char* d, size_t n) {
        std::string f; f += char(0x80 | op); if (n < 126) f += char(0x80 | n); else { f += char(0x80 | 126); f += char(n >> 8); f += char(n); }
        uint8_t k[4]; for (auto& b : k) { b = rand(); f += char(b); } for (size_t i = 0; i < n; i++) f += char(d[i] ^ k[i & 3]);
        if (SSL_write(ssl, f.data(), f.size()) <= 0) cierra();
    }
public:
    void beginSslWithCA(const char* h, int p, const char* r, const char* ca, const char*) {
        ip = h; puerto = p; ruta = r; ctx = SSL_CTX_new(TLS_client_method()); SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
        BIO* b = BIO_new_mem_buf(ca, -1); X509* x = PEM_read_bio_X509(b, nullptr, nullptr, nullptr); if (x) X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), x); BIO_free(b);
    }
    void setExtraHeaders(const char* h) { extra = h; } void onEvent(void (*f)(WStype_t, uint8_t*, size_t)) { ev = f; }
    void setReconnectInterval(uint32_t ms) { cada = ms; } void enableHeartbeat(int, int, int) {}
    bool isConnected() { return ok; } void sendTXT(char* s) { trama(1, s, strlen(s)); }
    void loop() {
        if (!ok) { if (probado && millis() - ultimo < cada) return; probado = true; if (conecta()) { ok = true; ev(WStype_CONNECTED, nullptr, 0); } else { cierra(); ultimo = millis(); } return; }
        pollfd p = {fd, POLLIN, 0}; if (!SSL_pending(ssl) && poll(&p, 1, 0) <= 0) return;
        std::string m; int tipo = 1; for (bool fin = false; !fin;) {
            uint8_t h[2], e[8]; if (!lee(h, 2)) return cierra(), void(ultimo = millis());
            uint64_t n = h[1] & 127; int k = n == 126 ? 2 : n == 127 ? 8 : 0; if (k) { if (!lee(e, k)) return cierra(); n = 0; for (int i = 0; i < k; i++) n = n << 8 | e[i]; }
            if (n > 4000000) return cierra();
            std::string d(n, 0); if (n && !lee(&d[0], n)) return cierra();
            int op = h[0] & 15; if (op == 8) return cierra(), void(ultimo = millis()); if (op == 9) { trama(10, d.data(), d.size()); return; } if (op == 10) return;
            if (op) tipo = op; m += d; fin = h[0] & 128;
        }
        ev(tipo == 2 ? WStype_BIN : WStype_TEXT, (uint8_t*)&m[0], m.size());
    }
};
