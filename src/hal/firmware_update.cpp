#include "hal/firmware_update.h"

#include <esp_crt_bundle.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp32-hal.h>

#include <cstdlib>
#include <cstring>
#include <type_traits>

#include "hal/diagnostics.h"

namespace hal {

namespace {

constexpr uint32_t kStackBytes     = 8 * 1024;
constexpr int      kTimeoutMs      = 15 * 1000;
constexpr int      kMaxRedirects   = 5;
constexpr int      kUrlBuffer      = 2048;
constexpr size_t   kFreeHeapNeeded = 100 * 1024; // Am 2,8"-Display gemessen: belegt rund 70 KB. Der Rest bleibt für Anzeige, Gateway und Web.
constexpr size_t   kFreeHeapAlone  = 60 * 1024;  // im Update-Modus läuft sonst nichts, dort lieber versuchen als aufgeben
constexpr size_t   kBlockNeeded    = 17 * 1024;
constexpr uint32_t kNoticeMs       = 3000; // die Weboberfläche soll den Neustart noch ankündigen
constexpr uint32_t kNoWifiMs       = 2 * 60 * 1000;
constexpr uint32_t kGiveUpMs       = 15 * 60 * 1000;
constexpr uint32_t kMagic          = 0x45525532; // ändern, sobald sich Handover ändert

/// Überdauert im RTC-Speicher einen Neustart, aber keinen Stromausfall.
struct Handover {
    app::UpdateJob   job = app::UpdateJob::None;
    app::UpdateState state;
};
static_assert(std::is_trivially_copyable_v<Handover>);

RTC_NOINIT_ATTR uint32_t handoverMagic;
RTC_NOINIT_ATTR uint32_t handoverCrc;
RTC_NOINIT_ATTR uint8_t  handoverBytes[sizeof(Handover)];

bool updateMode = false; // dann ist schon alles abgeschaltet, ein weiterer Neustart brächte nichts

void store(const Handover & handover) {
    memcpy(handoverBytes, &handover, sizeof(handover));
    handoverCrc   = esp_rom_crc32_le(0, handoverBytes, sizeof(handoverBytes));
    handoverMagic = kMagic;
}

void restartWith(app::UpdateJob job, const app::UpdateState & state) {
    store({job, state});
    confirmFirmware(); // sonst brächte der Neustart die vorige Fassung zurück
    esp_restart();
}

} // namespace

// --- Firmware-Bereich ---

size_t OtaTarget::capacity() {
    const esp_partition_t * next = esp_ota_get_next_update_partition(nullptr);
    return next ? next->size : 0;
}

bool OtaTarget::begin() {
    confirmFirmware(); // vorher nimmt der ESP32 kein weiteres Update an
    partition_ = esp_ota_get_next_update_partition(nullptr);
    esp_rom_md5_init(&md5_);
    return partition_ && esp_ota_begin(partition_, OTA_WITH_SEQUENTIAL_WRITES, &handle_) == ESP_OK;
}

bool OtaTarget::write(const uint8_t * data, size_t size) {
    esp_rom_md5_update(&md5_, data, size);
    return esp_ota_write(handle_, data, size) == ESP_OK;
}

void OtaTarget::md5(uint8_t (&out)[16]) {
    esp_rom_md5_final(out, &md5_);
}

bool OtaTarget::activate() {
    // esp_ota_end liest das Abbild noch einmal aus dem Flash und prüft dessen SHA-256.
    return esp_ota_end(handle_) == ESP_OK && esp_ota_set_boot_partition(partition_) == ESP_OK;
}

void OtaTarget::abort() {
    esp_ota_abort(handle_);
}

// --- Download ---

esp_err_t HttpsDownloader::onEvent(esp_http_client_event_t * event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Location") == 0) {
        auto * self = static_cast<HttpsDownloader *>(event->user_data);
        free(self->location_);
        self->location_ = strdup(event->header_value);
    }
    return ESP_OK;
}

int HttpsDownloader::open(const char * url) {
    esp_http_client_config_t config{};
    config.url                   = url;
    config.event_handler         = onEvent;
    config.user_data             = this;
    config.timeout_ms            = kTimeoutMs;
    config.crt_bundle_attach     = esp_crt_bundle_attach; // prüft das Zertifikat gegen die üblichen Stammzertifikate
    config.disable_auto_redirect = true;                  // jedes Ziel wird erst mit isUpdateUrl() geprüft
    config.buffer_size           = 1024;
    config.buffer_size_tx        = kUrlBuffer;
    config.user_agent            = "EMS-RCxx";
    if (!app::isUpdateUrl(url)) {
        return -1;
    }
    client_ = esp_http_client_init(&config);
    if (!client_) {
        return -1;
    }
    for (int i = 0; i <= kMaxRedirects; i++) {
        if (esp_http_client_open(client_, 0) != ESP_OK) {
            return -1;
        }
        size_           = esp_http_client_fetch_headers(client_);
        const int status = esp_http_client_get_status_code(client_);
        if (status < 300 || status >= 400) {
            body_.client = client_;
            return status;
        }
        if (!location_ || strlen(location_) >= static_cast<size_t>(kUrlBuffer) - 256 || !app::isUpdateUrl(location_)) {
            return -1;
        }
        esp_http_client_close(client_);
        esp_http_client_clear_response_buffer(client_); // sonst stünde der Inhalt der Weiterleitung vor der Firmware
        if (esp_http_client_set_url(client_, location_) != ESP_OK) {
            return -1;
        }
    }
    return -1;
}

size_t HttpsDownloader::size() {
    return size_ > 0 ? static_cast<size_t>(size_) : 0;
}

void HttpsDownloader::close() {
    if (client_) {
        esp_http_client_cleanup(client_);
        client_ = nullptr;
    }
    free(location_);
    location_ = nullptr;
}

int HttpsDownloader::Body::read() {
    char c;
    return readBytes(&c, 1) == 1 ? static_cast<unsigned char>(c) : -1;
}

size_t HttpsDownloader::Body::readBytes(char * buffer, size_t count) {
    const int received = esp_http_client_read(client, buffer, static_cast<int>(count));
    return received > 0 ? static_cast<size_t>(received) : 0;
}

// --- Task ---

bool FirmwareUpdater::launch() {
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < (updateMode ? kFreeHeapAlone : kFreeHeapNeeded)
        || heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < kBlockNeeded) {
        if (updateMode || !mayRestart()) {
            return false;
        }
        postpone();
        const auto restart = [](void * self) {
            auto * updater = static_cast<FirmwareUpdater *>(self);
            vTaskDelay(pdMS_TO_TICKS(kNoticeMs));
            restartWith(updater->job(), updater->state());
        };
        return xTaskCreatePinnedToCore(restart, "update", 4 * 1024, this, 1, nullptr, 0) == pdPASS;
    }
    const auto task = [](void * self) {
        if (static_cast<FirmwareUpdater *>(self)->run()) {
            vTaskDelay(pdMS_TO_TICKS(3000)); // die Weboberfläche soll das Ende noch mitbekommen
            esp_restart();
        }
        vTaskDelete(nullptr);
    };
    return xTaskCreatePinnedToCore(task, "update", kStackBytes, this, 1, nullptr, 0) == pdPASS;
}

app::UpdateJob takeUpdateJob(app::Updater & updater) {
    Handover handover;
    const bool valid = handoverMagic == kMagic && handoverCrc == esp_rom_crc32_le(0, handoverBytes, sizeof(handoverBytes));
    handoverMagic    = 0;
    if (!valid) { // nach dem Einschalten steht dort Zufall
        return app::UpdateJob::None;
    }
    memcpy(static_cast<void *>(&handover), handoverBytes, sizeof(handover));
    updater.restore(handover.state);
    updateMode = handover.job != app::UpdateJob::None;
    return handover.job;
}

void updateModeLoop(app::Updater & updater, app::UpdateJob job, bool connected) {
    static bool      requested = false;
    const uint32_t   now       = millis();
    app::UpdateState state     = updater.state();
    if (!requested) {
        if (connected) {
            requested = true;
            if (updater.repeat(job)) {
                return;
            }
        } else if (now < kNoWifiMs) {
            return;
        }
        state.error = app::UpdateError::Offline;
    } else if (state.phase != app::UpdatePhase::Idle && now < kGiveUpMs) {
        return; // läuft noch, nach Erfolg startet der Task selbst neu
    }
    restartWith(app::UpdateJob::None, state);
}

} // namespace hal
