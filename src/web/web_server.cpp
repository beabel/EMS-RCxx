#include "web/web_server.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <Network.h>
#include <PBKDF2_HMACBuilder.h>
#include <SHA2Builder.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <new>

#include "app/firmware_receiver.h"
#include "hal/board.h"
#include "hal/diagnostics.h"
#include "web_page.h" // erzeugt scripts/build_web.py

namespace web {

namespace {

constexpr uint32_t kStackSize        = 8192;
constexpr uint32_t kHashRounds       = 2000;
constexpr uint32_t kRestartDelayMs   = 1000;
constexpr size_t   kBlockNeeded      = 12 * 1024; // für eine Antwort samt JSON, Listen und Kopfzeilen
constexpr size_t   kUploadChunk      = 1024;
constexpr uint8_t  kUploadTimeouts   = 6; // je 5 s ohne Daten

std::atomic<uint32_t> restartAt{0}; // 0 = kein Neustart geplant

class Esp32Platform : public Platform {
  public:
    void random(uint8_t * out, size_t size) override {
        esp_fill_random(out, size);
    }
    bool hash(const char * password, const char * salt, uint8_t (&out)[kHashSize]) override {
        SHA256Builder      sha;
        PBKDF2_HMACBuilder pbkdf2(&sha, password, salt, kHashRounds);
        pbkdf2.calculate();
        if (pbkdf2.getHashSize() != kHashSize) {
            return false;
        }
        pbkdf2.getBytes(out);
        return true;
    }
    uint32_t now() override {
        return millis();
    }
    uint32_t freeHeap() override {
        return ESP.getFreeHeap();
    }
    void restart() override {
        hal::confirmFirmware(); // wer hier neu starten kann, hat eine bedienbare Firmware
        restartAt = (millis() + kRestartDelayMs) | 1;
    }
};

Esp32Platform         platform;
WebApi *              api     = nullptr;
app::NetworkService * network = nullptr;
app::Updater *        updater = nullptr;
app::FirmwareTarget * target  = nullptr;
DNSServer             dns;
bool                  dnsRunning = false;

/// Kopfzeilen einer Anfrage. Was nicht in den Puffer passt, zählt als fehlend.
struct Headers {
    char host[80];
    char origin[88];
    char cookie[160];

    explicit Headers(httpd_req_t * req) {
        read(req, "Host", host, sizeof(host));
        read(req, "Origin", origin, sizeof(origin));
        read(req, "Cookie", cookie, sizeof(cookie));
    }
    static void read(httpd_req_t * req, const char * name, char * out, size_t size) {
        if (httpd_req_get_hdr_value_str(req, name, out, size) != ESP_OK) {
            out[0] = '\0';
        }
    }
};

const char * statusLine(int status) {
    switch (status) {
    case 200:
        return "200 OK";
    case 400:
        return "400 Bad Request";
    case 401:
        return "401 Unauthorized";
    case 403:
        return "403 Forbidden";
    case 404:
        return "404 Not Found";
    case 409:
        return "409 Conflict";
    case 413:
        return "413 Content Too Large";
    case 429:
        return "429 Too Many Requests";
    case 503:
        return "503 Service Unavailable";
    default:
        return "500 Internal Server Error";
    }
}

esp_err_t sendJson(httpd_req_t * req, int status, const char * body) {
    httpd_resp_set_status(req, statusLine(status));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

/// Nach einem Fehler ist der Rest des Inhalts ungelesen. ESP_FAIL schließt die Verbindung.
esp_err_t refuse(httpd_req_t * req, int status, const char * body) {
    sendJson(req, status, body);
    return ESP_FAIL;
}

/// Meldet jeden neuen Tiefststand. Läuft der Stapel über, startet das Display mitten in der Anfrage neu.
void logStackReserve() {
    static UBaseType_t lowest  = kStackSize;
    const UBaseType_t  reserve = uxTaskGetStackHighWaterMark(nullptr);
    if (reserve < lowest) {
        lowest = reserve;
        Serial.printf("Webserver: Stapelreserve %u\n", static_cast<unsigned>(reserve));
    }
}

esp_err_t handleApi(httpd_req_t * req) {
    if (req->content_len > WebApi::kMaxBody) {
        return refuse(req, 413, R"({"error":"tooLarge"})");
    }
    if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < kBlockNeeded) {
        return refuse(req, 503, R"({"error":"memory"})"); // sonst endet ein fehlgeschlagenes new im Neustart
    }
    char   body[WebApi::kMaxBody + 1];
    size_t length = 0;
    while (length < req->content_len) {
        const int received = httpd_req_recv(req, body + length, req->content_len - length);
        if (received <= 0) {
            return ESP_FAIL;
        }
        length += received;
    }
    body[length] = '\0';

    char path[48];
    snprintf(path, sizeof(path), "%.*s", static_cast<int>(strcspn(req->uri, "?")), req->uri);

    const Headers headers(req);
    Response      response;
    api->handle({req->method == HTTP_POST, path, headers.host, headers.origin, headers.cookie, body}, response);
    memset(body, 0, sizeof(body)); // kann Passwörter enthalten
    logStackReserve();
    if (!response.cookie.empty()) {
        httpd_resp_set_hdr(req, "Set-Cookie", response.cookie.c_str());
    }
    return sendJson(req, response.status, response.body.c_str());
}

/// Empfängt die Firmware und schreibt sie in den freien Bereich.
/// @return false, wenn die Verbindung abgerissen ist. Sonst steht das Ergebnis in "error".
bool receiveFirmware(httpd_req_t * req, app::FirmwareError & error) {
    char md5[34]; // ein Zeichen mehr, damit zu lange Angaben auffallen
    if (httpd_req_get_hdr_value_len(req, "X-MD5") > 32) {
        error = app::FirmwareError::Md5;
        return true;
    }
    Headers::read(req, "X-MD5", md5, sizeof(md5));

    std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[kUploadChunk]);
    if (!buffer) {
        error = app::FirmwareError::Write;
        return true;
    }
    app::FirmwareReceiver receiver(*target, app::firmwareMarker());
    error             = receiver.begin(req->content_len, md5);
    size_t  remaining = req->content_len;
    uint8_t timeouts  = 0;
    while (remaining && error == app::FirmwareError::None) {
        const int received = httpd_req_recv(req, reinterpret_cast<char *>(buffer.get()), std::min(remaining, kUploadChunk));
        if (received == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < kUploadTimeouts) {
            continue;
        }
        if (received <= 0) {
            return false; // receiver verwirft das Angefangene
        }
        timeouts = 0;
        error    = receiver.write(buffer.get(), received);
        remaining -= received;
    }
    if (error == app::FirmwareError::None) {
        error = receiver.finish();
    }
    return true;
}

/// Von Hand hochgeladene Firmware als reiner Inhalt, die MD5-Summe kommt auf Wunsch in der Kopfzeile X-MD5.
esp_err_t handleFirmware(httpd_req_t * req) {
    const Headers headers(req);
    const int     allowed = api->authorizeUpload({true, req->uri, headers.host, headers.origin, headers.cookie, ""});
    if (allowed != 200) {
        return refuse(req, allowed, R"({"error":"login"})");
    }
    app::FirmwareError error = app::FirmwareError::Busy;
    if (updater->reserve()) {
        const bool connected = receiveFirmware(req, error);
        if (!connected || error != app::FirmwareError::None) {
            updater->release();
        }
        if (!connected) {
            return ESP_FAIL;
        }
    }
    if (error != app::FirmwareError::None) {
        char body[48];
        snprintf(body, sizeof(body), R"({"error":"%s"})", firmwareErrorName(error));
        return refuse(req, 400, body);
    }
    platform.restart();
    return sendJson(req, 200, "{}");
}

esp_err_t handlePage(httpd_req_t * req) {
    // Im Einrichtungsmodus fragt das Handy nach fremden Adressen und zeigt die Seite dann von selbst an.
    if (strcmp(req->uri, "/") != 0) {
        char location[32] = "/";
        if (network->state().accessPoint) {
            snprintf(location, sizeof(location), "http://%s/", WiFi.softAPIP().toString().c_str());
        }
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", location);
        return httpd_resp_send(req, nullptr, 0);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(req, "Content-Security-Policy", kPagePolicy);
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    return httpd_resp_send(req, reinterpret_cast<const char *>(kPage), sizeof(kPage));
}

} // namespace

bool begin(app::SettingsStore & settings, app::HeatingService & heating, app::NetworkService & net, app::CurveService & curve, app::Updater & up,
           app::FirmwareTarget & firmware, RoomSource room) {
    network = &net;
    updater = &up;
    target  = &firmware;
    api     = new (std::nothrow) WebApi(settings, heating, net, curve, up, room, platform, hal::BOARD);
    if (!api) {
        return false;
    }
    Network.begin(); // Netzwerkschicht muss stehen, bevor der Server einen Socket öffnet, auch ohne WLAN

    httpd_config_t config   = HTTPD_DEFAULT_CONFIG();
    config.stack_size       = kStackSize;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.uri_match_fn     = httpd_uri_match_wildcard;
    // Unter der Arduino-Schleife (Priorität 1) bliebe die Seite hängen, darüber ruckelt die Anzeige nur kurz.
    config.task_priority = 2;

    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &config) != ESP_OK) {
        return false;
    }
    const httpd_uri_t routes[] = {
        {.uri = "/api/firmware", .method = HTTP_POST, .handler = handleFirmware, .user_ctx = nullptr},
        {.uri = "/api/*", .method = HTTP_GET, .handler = handleApi, .user_ctx = nullptr},
        {.uri = "/api/*", .method = HTTP_POST, .handler = handleApi, .user_ctx = nullptr},
        {.uri = "/*", .method = HTTP_GET, .handler = handlePage, .user_ctx = nullptr},
    };
    for (const httpd_uri_t & route : routes) {
        if (httpd_register_uri_handler(server, &route) != ESP_OK) {
            return false;
        }
    }
    return true;
}

bool loop() {
    if (!api) {
        return false;
    }
    const uint32_t now = millis();

    const bool accessPoint = network->state().accessPoint;
    if (accessPoint != dnsRunning) {
        accessPoint ? static_cast<void>(dns.start()) : dns.stop();
        dnsRunning = accessPoint;
    }

    const uint32_t restart = restartAt;
    if (restart && static_cast<int32_t>(now - restart) >= 0) {
        ESP.restart();
    }
    return api->update();
}

} // namespace web
