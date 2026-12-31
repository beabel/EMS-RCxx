#include "hal/http_transport.h"

#include <esp32-hal.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace hal {

namespace {

constexpr uint32_t kResponseMs = 20 * 1000; // eine Antwort als Ganzes, sonst hielte ein tröpfelndes Gateway alles auf
constexpr size_t   kYieldBytes = 8 * 1024;

std::atomic<uint32_t> aliveAt{0};

} // namespace

void networkAlive() {
    aliveAt = millis();
}

uint32_t networkSilentMs() {
    const uint32_t at = aliveAt; // zuerst lesen, sonst könnte der Wert neuer sein als millis()
    return millis() - at;
}

bool EspHttpTransport::Body::fill() {
    pos    = 0;
    length = 0;
    if (millis() - startedAt > kResponseMs) {
        return false;
    }
    if (unyielded >= kYieldBytes) { // Bei großen Antworten käme der Leerlauf-Task auf Kern 0 sonst nie dran
        unyielded = 0;
        vTaskDelay(1);
    }
    while (length < sizeof(buffer)) {
        const int n = esp_http_client_read(client, buffer + length, static_cast<int>(sizeof(buffer) - length));
        if (n <= 0) {
            break;
        }
        length += static_cast<size_t>(n);
    }
    unyielded += length;
    return length != 0;
}

int EspHttpTransport::Body::read() {
    if (pos == length && !fill()) {
        return -1;
    }
    return static_cast<unsigned char>(buffer[pos++]);
}

size_t EspHttpTransport::Body::readBytes(char * target, size_t count) {
    size_t done = 0;
    while (done < count) {
        if (pos == length && !fill()) {
            break;
        }
        const size_t part = count - done < length - pos ? count - done : length - pos;
        memcpy(target + done, buffer + pos, part);
        pos += part;
        done += part;
    }
    return done;
}

int EspHttpTransport::open(const core::HttpRequest & request) {
    networkAlive();
    char url[192];
    const int urlLength = snprintf(url, sizeof(url), "http://%s%s", host_, request.path);
    if (host_[0] == '\0' || urlLength < 0 || static_cast<size_t>(urlLength) >= sizeof(url)) {
        return -1;
    }
    if (client_ == nullptr) {
        esp_http_client_config_t config{};
        config.url                   = url;
        config.timeout_ms            = kTimeoutMs;
        config.disable_auto_redirect = true; // eine Weiterleitung liefe an der Prüfung in SafetyGuard vorbei
        config.buffer_size           = 1024;
        config.buffer_size_tx        = 640; // der längste API-Key hat 192 Zeichen
        client_                      = esp_http_client_init(&config);
        if (client_ == nullptr) {
            return -1;
        }
    }
    char authorization[8 + 193];
    const int keyLength = snprintf(authorization, sizeof(authorization), "Bearer %s", request.bearer ? request.bearer : "");
    if (keyLength < 0 || static_cast<size_t>(keyLength) >= sizeof(authorization)) {
        return -1;
    }
    const bool post       = request.method == core::HttpMethod::Post;
    const int  bodyLength = post && request.body ? static_cast<int>(strlen(request.body)) : 0;

    bool ready = esp_http_client_set_url(client_, url) == ESP_OK
                 && esp_http_client_set_method(client_, post ? HTTP_METHOD_POST : HTTP_METHOD_GET) == ESP_OK
                 && esp_http_client_set_header(client_, "Authorization", authorization) == ESP_OK;
    if (post) {
        ready = ready && esp_http_client_set_header(client_, "Content-Type", "application/json") == ESP_OK;
    } else {
        esp_http_client_delete_header(client_, "Content-Type");
    }
    if (!ready || esp_http_client_open(client_, bodyLength) != ESP_OK) {
        close();
        return -1;
    }
    if (bodyLength && esp_http_client_write(client_, request.body, bodyLength) != bodyLength) {
        close();
        return -1;
    }
    const int64_t announced = esp_http_client_fetch_headers(client_);
    const int     status    = announced < 0 ? -1 : esp_http_client_get_status_code(client_);
    if (status <= 0) {
        close();
        return -1;
    }
    body_.client    = client_;
    body_.startedAt = millis();
    body_.fill();
    // Reißt die Verbindung ab, würde aus "21.5" sonst unbemerkt "2". Längere Antworten sind JSON, dort fällt es auf.
    if (announced > 0 && announced <= static_cast<int64_t>(sizeof(body_.buffer)) && static_cast<int64_t>(body_.length) < announced) {
        close();
        return -1;
    }
    return status;
}

void EspHttpTransport::close() {
    if (client_) {
        esp_http_client_close(client_);
        esp_http_client_clear_response_buffer(client_); // ungelesene Reste ließen die nächste Anfrage abstürzen
    }
    body_.pos    = 0;
    body_.length = 0;
}

} // namespace hal
