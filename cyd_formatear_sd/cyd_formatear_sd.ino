// cyd_formatear_sd: diagnostica la microSD de la CYD y, si se confirma en pantalla,
// la formatea en FAT32 desde el propio ESP32 (ESP-IDF: esp_vfs_fat_sdcard_format).
//
//   1. Inicializa la tarjeta y dice qué pasa:
//        - "NO RESPONDE": problema de contacto/pines/tarjeta, formatear no sirve.
//        - "SIN FORMATO LEGIBLE": responde, pero está en exFAT/NTFS/otro -> formatear.
//        - "FAT OK": ya se puede usar; igual se puede formatear si quieres.
//   2. Botón táctil FORMATEAR (o mantener BOOT 3 s). BORRA TODO lo de la tarjeta.
//   3. Después escribe y lee /sd/prueba.txt para comprobar que funciona.
//   También por Serial (115200): diag | formatear SI | probar
//
// Compilar y subir: ./placa.sh cyd024 cyd_formatear_sd --upload
#include <EspTftDisplay.h>
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"

#ifndef TFT_BOARD_CYD024
#error "compila con ./placa.sh cyd024 cyd_formatear_sd"
#endif

// TFT_eSPI usa el periférico SPI3 para la pantalla: la SD va en el SPI2 (pines 18/19/23, CS 5)
#define SD_HOST  SPI2_HOST
#define SD_SCK   18
#define SD_MISO  19
#define SD_MOSI  23
static const char *MONTAJE = "/sd";

static sdmmc_card_t *tarjeta = nullptr;
static sdmmc_host_t host = SDSPI_HOST_DEFAULT();
static sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
static bool busListo = false;
static int linea = 0;
static bool hecho = false;

enum Estado { NO_RESPONDE, SIN_FORMATO, FAT_OK };
static Estado estado;

// ── Pantalla ──
static void log(uint16_t color, const char *fmt, ...) {
    char buf[96];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    Serial.println(buf);
    tft.setTextSize(1);
    tft.setTextColor(color, ST77XX_BLACK);
    tft.setCursor(6, 36 + linea * 11);
    tft.print(buf);
    linea++;
}

static const int BX = 30, BY = 250, BW = 180, BH = 48;   // botón (vertical 240x320)

static void boton(const char *txt, uint16_t fondo) {
    tft.fillRoundRect(BX, BY, BW, BH, 8, fondo);
    tft.drawRoundRect(BX, BY, BW, BH, 8, ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE, fondo);
    int16_t tw = strlen(txt) * 12;
    tft.setCursor(BX + (BW - tw) / 2, BY + 16);
    tft.print(txt);
}

// ── SD ──
static bool iniciarBus() {
    if (busListo) return true;
    spi_bus_config_t bus = {};
    bus.mosi_io_num = SD_MOSI;
    bus.miso_io_num = SD_MISO;
    bus.sclk_io_num = SD_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = 4096;
    esp_err_t r = spi_bus_initialize(SD_HOST, &bus, SDSPI_DEFAULT_DMA);
    if (r != ESP_OK) { log(ST77XX_RED, "spi_bus_initialize: %s", esp_err_to_name(r)); return false; }
    host.slot = SD_HOST;
    host.max_freq_khz = 4000;               // lento = más tolerante en la prueba
    slot.gpio_cs = (gpio_num_t)CYD_SD_CS;
    slot.host_id = SD_HOST;
    busListo = true;
    return true;
}

static esp_err_t montar(bool formatearSiFalla) {
    esp_vfs_fat_mount_config_t cfg = VFS_FAT_MOUNT_DEFAULT_CONFIG();
    cfg.format_if_mount_failed = formatearSiFalla;
    cfg.max_files = 4;
    cfg.allocation_unit_size = 32 * 1024;   // clúster de 32 KB: lo normal para FAT32
    return esp_vfs_fat_sdspi_mount(MONTAJE, &host, &slot, &cfg, &tarjeta);
}

static void infoTarjeta() {
    uint64_t mb = (uint64_t)tarjeta->csd.capacity * tarjeta->csd.sector_size / (1024 * 1024);
    log(ST77XX_WHITE, "Tarjeta: %s  %llu MB", tarjeta->cid.name, mb);
    log(ST77XX_WHITE, "Tipo: %s", (tarjeta->ocr & (1 << 30)) ? "SDHC/SDXC" : "SDSC");
    sdmmc_card_print_info(stdout, tarjeta);
    uint64_t total = 0, libre = 0;
    if (esp_vfs_fat_info(MONTAJE, &total, &libre) == ESP_OK)
        log(ST77XX_WHITE, "FAT: %llu MB total, %llu MB libres", total >> 20, libre >> 20);
}

static void diagnosticar() {
    log(ST77XX_CYAN, "Iniciando microSD (SPI2, CS %d)...", CYD_SD_CS);
    if (!iniciarBus()) { estado = NO_RESPONDE; return; }
    esp_err_t r = montar(false);
    if (r == ESP_OK) {
        estado = FAT_OK;
        log(ST77XX_GREEN, "FAT OK: ya se puede usar");
        infoTarjeta();
    } else if (r == ESP_FAIL) {
        // La tarjeta contestó pero FatFs no reconoce el sistema de archivos
        estado = SIN_FORMATO;
        log(ST77XX_YELLOW, "SIN FORMATO LEGIBLE (exFAT/NTFS?)");
        log(ST77XX_YELLOW, "La tarjeta responde: se puede formatear");
    } else {
        estado = NO_RESPONDE;
        log(ST77XX_RED, "NO RESPONDE: %s", esp_err_to_name(r));
        log(ST77XX_RED, "Revisa que entre bien; formatear no sirve");
    }
}

static bool probarEscritura() {
    FILE *f = fopen("/sd/prueba.txt", "w");
    if (!f) { log(ST77XX_RED, "No pude crear /sd/prueba.txt"); return false; }
    fprintf(f, "Hola desde la CYD %lu\n", (unsigned long)millis());
    fclose(f);
    char buf[48] = {};
    f = fopen("/sd/prueba.txt", "r");
    if (!f) { log(ST77XX_RED, "No pude leer /sd/prueba.txt"); return false; }
    fgets(buf, sizeof buf, f);
    fclose(f);
    buf[strcspn(buf, "\n")] = 0;
    log(ST77XX_GREEN, "Leido: \"%s\"", buf);
    return true;
}

static void formatear() {
    boton("FORMATEANDO", tftRGB(120, 60, 0));
    log(ST77XX_YELLOW, "Formateando en FAT32... (puede tardar)");
    uint32_t t0 = millis();
    esp_err_t r;
    if (estado == FAT_OK) {
        r = esp_vfs_fat_sdcard_format(MONTAJE, tarjeta);    // ya montada: formatea y vuelve a montar
    } else {
        r = montar(true);                                   // no montaba: la formatea al montar
    }
    if (r != ESP_OK) {
        log(ST77XX_RED, "Fallo al formatear: %s", esp_err_to_name(r));
        boton("ERROR", ST77XX_RED);
        return;
    }
    log(ST77XX_GREEN, "Formateada en %lu s", (unsigned long)((millis() - t0) / 1000));
    estado = FAT_OK;
    infoTarjeta();
    if (probarEscritura()) boton("LISTO", tftRGB(0, 120, 0));
    else boton("ERROR", ST77XX_RED);
}

void setup() {
    Serial.begin(115200);
    delay(300);
    pinMode(CYD_BOOT_BTN, INPUT_PULLUP);
    tftBegin(TFT_PORTRAIT);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(6, 8);
    tft.print("microSD -> FAT32");

    diagnosticar();
    Serial.println("comandos: diag | formatear SI | probar");
    if (estado == NO_RESPONDE) {
        boton("SIN TARJETA", tftRGB(90, 90, 90));
        return;
    }
    log(tftRGB(255, 140, 140), "");
    log(tftRGB(255, 140, 140), "FORMATEAR BORRA TODO lo de la tarjeta.");
    log(tftRGB(255, 140, 140), "Toca el boton o manten BOOT 3 s.");
    boton("FORMATEAR", tftRGB(160, 0, 0));
}

// ── Comandos por Serial (115200) ──
//   diag          vuelve a detectar la tarjeta
//   formatear SI  formatea en FAT32 (sin "SI" no hace nada)
//   probar        escribe y lee /sd/prueba.txt
static void comandoSerial() {
    static String cmd;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n' && c != '\r') { if (cmd.length() < 40) cmd += c; continue; }
        cmd.trim();
        if (cmd.length() == 0) continue;
        Serial.printf("> %s\n", cmd.c_str());
        if (cmd == "diag") {
            if (tarjeta) { esp_vfs_fat_sdcard_unmount(MONTAJE, tarjeta); tarjeta = nullptr; }
            linea = 0;
            tft.fillRect(0, 30, tft.width(), 215, ST77XX_BLACK);
            diagnosticar();
            hecho = false;
        } else if (cmd == "formatear SI") {
            if (estado == NO_RESPONDE) Serial.println("ERR la tarjeta no responde; no se puede formatear");
            else { hecho = true; formatear(); }
        } else if (cmd == "formatear") {
            Serial.println("Esto BORRA TODO. Para confirmar escribe: formatear SI");
        } else if (cmd == "probar") {
            if (estado == FAT_OK) probarEscritura(); else Serial.println("ERR no hay FAT montada");
        } else {
            Serial.println("comandos: diag | formatear SI | probar");
        }
        Serial.println("OK");
        cmd = "";
    }
}

void loop() {
    comandoSerial();
    if (hecho || estado == NO_RESPONDE) { delay(20); return; }

    uint16_t x, y;
    bool tocado = tftTouch(x, y) && x >= BX && x < BX + BW && y >= BY && y < BY + BH;

    static uint32_t bootDesde = 0;
    bool boot = false;
    if (digitalRead(CYD_BOOT_BTN) == LOW) {
        if (!bootDesde) bootDesde = millis();
        boot = millis() - bootDesde > 3000;
    } else {
        bootDesde = 0;
    }

    if (tocado || boot) {
        hecho = true;
        formatear();
    }
    delay(20);
}
