/**
 * @file firmware_update.h
 * Update auf dem ESP32: freier Firmware-Bereich, HTTPS-Download und der Task dafür.
 */
#pragma once

#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_rom_md5.h>

#include "app/updater.h"

namespace hal {

class OtaTarget : public app::FirmwareTarget {
  public:
    size_t capacity() override;
    bool   begin() override;
    bool   write(const uint8_t * data, size_t size) override;
    void   md5(uint8_t (&out)[16]) override;
    bool   activate() override;
    void   abort() override;

  private:
    const esp_partition_t * partition_ = nullptr;
    esp_ota_handle_t        handle_    = 0;
    md5_context_t           md5_{};
};

class HttpsDownloader : public app::Downloader {
  public:
    int                open(const char * url) override;
    size_t             size() override;
    core::BodyReader & body() override {
        return body_;
    }
    void close() override;

  private:
    struct Body : core::BodyReader {
        esp_http_client_handle_t client = nullptr;

        int    read() override;
        size_t readBytes(char * buffer, size_t count) override;
    };

    static esp_err_t onEvent(esp_http_client_event_t * event);

    esp_http_client_handle_t client_ = nullptr;
    Body                     body_;
    char *                   location_ = nullptr; ///< Ziel der Weiterleitung, signierte Adressen sind über 1000 Zeichen lang
    int64_t                  size_     = 0;
};

/// Der Task läuft nur, solange er etwas zu tun hat, und braucht sonst keinen Speicher.
class FirmwareUpdater : public app::Updater {
  public:
    using app::Updater::Updater;

  protected:
    bool launch() override;
};

/// Auftrag, für den das Gerät neu gestartet hat. Er wird dabei gelöscht, ein Absturz führt also zum normalen Start.
/// Das Ergebnis eines früheren Auftrags übernimmt der Updater ebenfalls. Einmal in setup() aufrufen.
app::UpdateJob takeUpdateJob(app::Updater & updater);

/// Arbeitet den Auftrag ohne Bedienung, Gateway und Weboberfläche ab. In loop() aufrufen, startet am Ende neu.
void updateModeLoop(app::Updater & updater, app::UpdateJob job, bool connected);

} // namespace hal
